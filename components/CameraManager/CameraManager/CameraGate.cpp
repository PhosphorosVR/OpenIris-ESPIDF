// Only built with CONFIG_CAMERA_RECOVERY_ENABLE (see CMakeLists.txt).
// The frame gate: a recovery may only take the driver down while no consumer holds a
// frame (UVC sends it zero-copy) or waits inside esp_camera_fb_get().
#include "CameraGate.hpp"

#include <atomic>
#include "CameraManager.hpp"
#include "esp_timer.h"
#include "freertos/event_groups.h"

namespace
{
// A closed gate makes a consumer wait this long before it gets no frame, so the UVC video
// task logs a failed capture every few seconds instead of every 30 ms.
constexpr uint32_t kClosedWaitMs = 3000;
constexpr EventBits_t kOpenBit = BIT0;
constexpr uint32_t kDrainPollMs = 5;
// A frame out for this long is not being sent any more (a transfer takes ~30 ms): the
// host stopped reading. Windows does that when an app closes the camera; the transfer
// stays pending until the host reads again.
constexpr uint32_t kStaleMs = 500;
// The driver has fb_count (2) buffers; room to spare.
constexpr int kMaxOut = 4;

portMUX_TYPE s_lock = portMUX_INITIALIZER_UNLOCKED;
EventGroupHandle_t s_events = nullptr;
CameraManager* s_owner = nullptr;
CameraFrameReclaim s_reclaim = nullptr;
bool s_open = false;
int s_in_driver = 0;                // consumers inside esp_camera_fb_get()
camera_fb_t* s_out[kMaxOut] = {};  // frames handed out and not returned
TickType_t s_out_since[kMaxOut] = {};
int64_t s_out_us[kMaxOut] = {};

// Frame statistics since the last reset, under s_lock.
struct FrameAccumulator
{
    int64_t since_us = 0;
    int64_t last_delivery_us = 0;  // 0: no delivery in this window yet
    uint32_t delivered = 0;
    uint32_t returned = 0;
    uint32_t stale = 0;
    uint32_t bytes_min = UINT32_MAX;
    uint32_t bytes_max = 0;
    uint64_t bytes_sum = 0;
    uint32_t held_us_min = UINT32_MAX;
    uint32_t held_us_max = 0;
    uint64_t held_us_sum = 0;
    uint32_t wait_us_max = 0;
    uint64_t wait_us_sum = 0;
    uint32_t interval_us_max = 0;
};
FrameAccumulator s_frames;
ReclaimResult s_last_reclaim = ReclaimResult::None;
uint32_t s_drain_timeouts = 0;
uint32_t s_taken_back = 0;
int s_timeout_in_driver = 0;
int s_timeout_frames_out = 0;

// Under s_lock.
int framesOutLocked()
{
    int out = 0;
    for (const auto* fb : s_out)
    {
        out += fb != nullptr;
    }
    return out;
}
std::atomic<uint32_t> s_missed_in_row{0};

// Under s_lock.
int usersLocked()
{
    return s_in_driver + framesOutLocked();
}

bool enter()
{
    const TickType_t start = xTaskGetTickCount();
    const TickType_t wait = pdMS_TO_TICKS(kClosedWaitMs);
    while (true)
    {
        portENTER_CRITICAL(&s_lock);
        if (s_open)
        {
            ++s_in_driver;
            portEXIT_CRITICAL(&s_lock);
            return true;
        }
        portEXIT_CRITICAL(&s_lock);

        const TickType_t elapsed = xTaskGetTickCount() - start;
        if (!s_events || elapsed >= wait)
        {
            return false;
        }
        xEventGroupWaitBits(s_events, kOpenBit, pdFALSE, pdTRUE, wait - elapsed);
    }
}

// Leaves the driver; a delivered frame is recorded as out.
void leave(camera_fb_t* fb, const int64_t entered_us)
{
    const int64_t now_us = esp_timer_get_time();
    const uint32_t bytes = fb ? fb->len : 0;
    portENTER_CRITICAL(&s_lock);
    if (s_in_driver > 0)
    {
        --s_in_driver;
    }
    if (fb)
    {
        for (int i = 0; i < kMaxOut; ++i)
        {
            if (!s_out[i])
            {
                s_out[i] = fb;
                s_out_since[i] = xTaskGetTickCount();
                s_out_us[i] = now_us;
                break;
            }
        }
        const uint32_t wait_us = static_cast<uint32_t>(now_us - entered_us);
        ++s_frames.delivered;
        s_frames.bytes_min = bytes < s_frames.bytes_min ? bytes : s_frames.bytes_min;
        s_frames.bytes_max = bytes > s_frames.bytes_max ? bytes : s_frames.bytes_max;
        s_frames.bytes_sum += bytes;
        s_frames.wait_us_max = wait_us > s_frames.wait_us_max ? wait_us : s_frames.wait_us_max;
        s_frames.wait_us_sum += wait_us;
        if (s_frames.last_delivery_us)
        {
            const uint32_t interval_us = static_cast<uint32_t>(now_us - s_frames.last_delivery_us);
            s_frames.interval_us_max = interval_us > s_frames.interval_us_max ? interval_us : s_frames.interval_us_max;
        }
        s_frames.last_delivery_us = now_us;
    }
    portEXIT_CRITICAL(&s_lock);
}

// Under s_lock: every frame out has been out for at least kStaleMs.
bool allOutStaleLocked(const TickType_t now)
{
    bool any = false;
    for (int i = 0; i < kMaxOut; ++i)
    {
        if (s_out[i])
        {
            any = true;
            if (now - s_out_since[i] < pdMS_TO_TICKS(kStaleMs))
            {
                return false;
            }
        }
    }
    return any;
}

void notifyMissing()
{
    const uint32_t in_row = s_missed_in_row.fetch_add(1, std::memory_order_relaxed) + 1;
    if (s_owner)
    {
        s_owner->onFrameMissing(in_row);
    }
}
}  // namespace

void cameraGateInit(CameraManager* owner)
{
    s_owner = owner;
    if (!s_events)
    {
        s_events = xEventGroupCreate();
    }
}

void cameraGateSetReclaim(const CameraFrameReclaim reclaim)
{
    s_reclaim = reclaim;
}

bool cameraGateClose(const uint32_t drain_timeout_ms)
{
    portENTER_CRITICAL(&s_lock);
    s_open = false;
    portEXIT_CRITICAL(&s_lock);
    if (s_events)
    {
        xEventGroupClearBits(s_events, kOpenBit);
    }

    const TickType_t start = xTaskGetTickCount();
    bool reclaimed = false;
    while (true)
    {
        const TickType_t now = xTaskGetTickCount();
        portENTER_CRITICAL(&s_lock);
        const int users = usersLocked();
        const bool stale = s_in_driver == 0 && allOutStaleLocked(now);
        portEXIT_CRITICAL(&s_lock);
        if (users == 0)
        {
            return true;
        }
        if (stale)
        {
            // First let the consumer give it back properly (UVC: only when not streaming).
            if (!reclaimed && s_reclaim)
            {
                reclaimed = true;
                s_last_reclaim = s_reclaim();
                continue;
            }
            // Still out: take it back. The driver is torn down next and frees the buffer
            // anyway; a late return from the consumer is not tracked any more and ignored.
            portENTER_CRITICAL(&s_lock);
            for (auto*& slot : s_out)
            {
                if (slot)
                {
                    slot = nullptr;
                    ++s_taken_back;
                }
            }
            portEXIT_CRITICAL(&s_lock);
            return true;
        }
        const TickType_t elapsed = now - start;
        if (elapsed >= pdMS_TO_TICKS(drain_timeout_ms))
        {
            portENTER_CRITICAL(&s_lock);
            ++s_drain_timeouts;
            s_timeout_in_driver = s_in_driver;
            s_timeout_frames_out = framesOutLocked();
            portEXIT_CRITICAL(&s_lock);
            cameraGateOpen();
            return false;
        }
        vTaskDelay(pdMS_TO_TICKS(kDrainPollMs));
    }
}

void cameraGateOpen()
{
    portENTER_CRITICAL(&s_lock);
    s_open = true;
    portEXIT_CRITICAL(&s_lock);
    if (s_events)
    {
        xEventGroupSetBits(s_events, kOpenBit);
    }
}

camera_fb_t* cameraAcquireFrame()
{
    if (!enter())
    {
        notifyMissing();
        return nullptr;
    }
    const int64_t entered_us = esp_timer_get_time();
    camera_fb_t* fb = esp_camera_fb_get();
    leave(fb, entered_us);
    if (!fb)
    {
        notifyMissing();
        return nullptr;
    }
    s_missed_in_row.store(0, std::memory_order_relaxed);
    if (s_owner)
    {
        s_owner->onFrameDelivered();
    }
    return fb;
}

void cameraReleaseFrame(camera_fb_t* fb)
{
    bool out = false;
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    for (int i = 0; i < kMaxOut; ++i)
    {
        if (fb && s_out[i] == fb)
        {
            s_out[i] = nullptr;
            out = true;
            const int64_t out_us = now_us - s_out_us[i];
            if (out_us >= kStaleMs * 1000LL)
            {
                // Left behind when the host stopped reading; not a transfer time.
                ++s_frames.stale;
                break;
            }
            const uint32_t held_us = static_cast<uint32_t>(out_us);
            ++s_frames.returned;
            s_frames.held_us_min = held_us < s_frames.held_us_min ? held_us : s_frames.held_us_min;
            s_frames.held_us_max = held_us > s_frames.held_us_max ? held_us : s_frames.held_us_max;
            s_frames.held_us_sum += held_us;
            break;
        }
    }
    portEXIT_CRITICAL(&s_lock);
    // A second return of the same frame (UVC's stop and transfer-complete paths can
    // race) must not reach the driver twice.
    if (out)
    {
        esp_camera_fb_return(fb);
    }
}

CameraGateState cameraGateState()
{
    CameraGateState state{};
    portENTER_CRITICAL(&s_lock);
    state.open = s_open;
    state.in_driver = s_in_driver;
    state.frames_out = framesOutLocked();
    state.last_reclaim = s_last_reclaim;
    state.drain_timeouts = s_drain_timeouts;
    state.taken_back = s_taken_back;
    state.timeout_in_driver = s_timeout_in_driver;
    state.timeout_frames_out = s_timeout_frames_out;
    portEXIT_CRITICAL(&s_lock);
    return state;
}

CameraFrameStats cameraFrameStats(const bool reset)
{
    const int64_t now_us = esp_timer_get_time();
    portENTER_CRITICAL(&s_lock);
    const FrameAccumulator acc = s_frames;
    if (reset)
    {
        s_frames = FrameAccumulator{};
        s_frames.since_us = now_us;
    }
    portEXIT_CRITICAL(&s_lock);

    CameraFrameStats stats{};
    stats.window_ms = static_cast<uint32_t>((now_us - acc.since_us) / 1000);
    stats.delivered = acc.delivered;
    stats.returned = acc.returned;
    stats.stale = acc.stale;
    stats.interval_us_max = acc.interval_us_max;
    if (acc.delivered)
    {
        stats.bytes_min = acc.bytes_min;
        stats.bytes_avg = static_cast<uint32_t>(acc.bytes_sum / acc.delivered);
        stats.bytes_max = acc.bytes_max;
        stats.wait_us_avg = static_cast<uint32_t>(acc.wait_us_sum / acc.delivered);
        stats.wait_us_max = acc.wait_us_max;
    }
    if (acc.returned)
    {
        stats.held_us_min = acc.held_us_min;
        stats.held_us_avg = static_cast<uint32_t>(acc.held_us_sum / acc.returned);
        stats.held_us_max = acc.held_us_max;
    }
    return stats;
}

uint16_t cameraSensorPid()
{
    // Cached at init: the driver's sensor struct disappears during a recovery.
    return s_owner ? s_owner->sensorPid() : 0;
}
