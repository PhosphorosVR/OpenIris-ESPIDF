// Only built with CONFIG_CAMERA_TEST_HOOKS (see CMakeLists.txt).
// Stands in for an oscilloscope on XCLK: a pulse counter counts the edges on the pad in
// 10 ms windows, so a camera start shows which frequency the pad carried and for how long.
// A second counter counts the frame starts on the VSYNC pad, independent of the camera
// driver: against the driver's own count it tells frames the sensor did not send from
// frames the driver missed.
#include "CameraManager.hpp"

#include "driver/pulse_cnt.h"
#include "esp_rom_gpio.h"
#include "esp_timer.h"
#include "soc/gpio_periph.h"
#include "soc/io_mux_reg.h"
#include "soc/pcnt_periph.h"
#include "soc/soc_caps.h"
#if SOC_LCDCAM_SUPPORTED
#include "soc/lcd_cam_struct.h"
#endif

static const char* CLOCK_TRACE_TAG = "[CLOCK_TRACE]";

namespace
{
constexpr int kPin = CONFIG_XCLK_GPIO_NUM;
constexpr int kVsyncPin = CONFIG_VSYNC_GPIO_NUM;
constexpr uint64_t kWindowUs = 10000;
constexpr int kMaxSamples = 250;   // 2.5 s
constexpr int kHighLimit = 30000;  // the counter has 16 bits; the driver adds up the overflows
constexpr int kSameKhzPercent = 2;  // samples this close form one segment

struct Sample
{
    uint16_t khz;
    uint16_t divider;
};

pcnt_unit_handle_t s_unit = nullptr;
pcnt_unit_handle_t s_vsync_unit = nullptr;
esp_timer_handle_t s_timer = nullptr;
Sample s_samples[kMaxSamples];
volatile int s_count = 0;
int s_last_pulses = 0;
int64_t s_last_us = 0;

uint16_t dividerNow()
{
#if SOC_LCDCAM_SUPPORTED
    return LCD_CAM.cam_ctrl.cam_clkm_div_num;
#else
    return 0;
#endif
}

void takeSample(void*)
{
    // A camera start sets the pad to output only and thereby switches its input path off;
    // the window in which that happens counts too few edges.
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[kPin]);
    int pulses = 0;
    pcnt_unit_get_count(s_unit, &pulses);
    const int64_t now_us = esp_timer_get_time();
    const int taken = s_count;
    if (taken >= kMaxSamples)
    {
        esp_timer_stop(s_timer);
        return;
    }
    const int64_t span_us = now_us - s_last_us;
    const uint64_t hz = span_us > 0 ? static_cast<uint64_t>(pulses - s_last_pulses) * 1000000ULL / span_us : 0;
    s_samples[taken] = {static_cast<uint16_t>(hz / 1000), dividerNow()};
    s_last_pulses = pulses;
    s_last_us = now_us;
    s_count = taken + 1;
}

// A counter that counts rising edges and adds up its overflows. No GPIO is given to the
// driver: it would reconfigure a pad the camera uses.
pcnt_unit_handle_t newEdgeCounter()
{
    pcnt_unit_config_t unit_config = {};
    unit_config.low_limit = -1;
    unit_config.high_limit = kHighLimit;
    unit_config.flags.accum_count = 1;
    pcnt_chan_config_t channel_config = {};
    channel_config.edge_gpio_num = -1;
    channel_config.level_gpio_num = -1;
    pcnt_unit_handle_t unit = nullptr;
    pcnt_channel_handle_t channel = nullptr;
    if (pcnt_new_unit(&unit_config, &unit) != ESP_OK || pcnt_new_channel(unit, &channel_config, &channel) != ESP_OK ||
        pcnt_channel_set_edge_action(channel, PCNT_CHANNEL_EDGE_ACTION_INCREASE, PCNT_CHANNEL_EDGE_ACTION_HOLD) != ESP_OK ||
        pcnt_unit_add_watch_point(unit, kHighLimit) != ESP_OK || pcnt_unit_enable(unit) != ESP_OK || pcnt_unit_start(unit) != ESP_OK)
    {
        return nullptr;
    }
    return unit;
}

bool prepare()
{
    if (s_unit)
    {
        return true;
    }
    const esp_timer_create_args_t timer_args = {
        .callback = takeSample, .arg = nullptr, .dispatch_method = ESP_TIMER_TASK, .name = "xclk_trace", .skip_unhandled_events = true};
    s_unit = newEdgeCounter();
    s_vsync_unit = newEdgeCounter();
    if (!s_unit || !s_vsync_unit || esp_timer_create(&timer_args, &s_timer) != ESP_OK)
    {
        ESP_LOGE(CLOCK_TRACE_TAG, "Pulse counter setup failed");
        s_unit = nullptr;
        return false;
    }
    // Nothing else in this firmware uses the pulse counter, so the driver handed out units 0 and 1.
    PIN_INPUT_ENABLE(GPIO_PIN_MUX_REG[kPin]);
    esp_rom_gpio_connect_in_signal(kPin, pcnt_periph_signals.groups[0].units[0].channels[0].pulse_sig, false);
    esp_rom_gpio_connect_in_signal(kVsyncPin, pcnt_periph_signals.groups[0].units[1].channels[0].pulse_sig, false);
    return true;
}
}  // namespace

uint32_t cameraVsyncPadCount()
{
    int pulses = 0;
    if (kPin < 0 || kVsyncPin < 0 || !prepare() || pcnt_unit_get_count(s_vsync_unit, &pulses) != ESP_OK)
    {
        return 0;
    }
    return static_cast<uint32_t>(pulses);
}

bool cameraClockTraceStart()
{
    if (kPin < 0 || !prepare())
    {
        return false;
    }
    esp_timer_stop(s_timer);  // an error when it is not running, which is fine
    s_count = 0;
    pcnt_unit_clear_count(s_unit);
    s_last_pulses = 0;
    s_last_us = esp_timer_get_time();
    return esp_timer_start_periodic(s_timer, kWindowUs) == ESP_OK;
}

std::vector<ClockTraceSegment> cameraClockTrace()
{
    std::vector<ClockTraceSegment> segments;
    const int taken = s_count;
    for (int i = 0; i < taken; ++i)
    {
        const Sample& sample = s_samples[i];
        const uint32_t to_ms = static_cast<uint32_t>((i + 1) * kWindowUs / 1000);
        if (!segments.empty())
        {
            ClockTraceSegment& last = segments.back();
            const uint32_t tolerance = last.khz_first * kSameKhzPercent / 100;
            if (sample.divider == last.divider && sample.khz + tolerance >= last.khz_first && sample.khz <= last.khz_first + tolerance)
            {
                last.to_ms = to_ms;
                last.khz_min = sample.khz < last.khz_min ? sample.khz : last.khz_min;
                last.khz_max = sample.khz > last.khz_max ? sample.khz : last.khz_max;
                continue;
            }
        }
        segments.push_back({static_cast<uint32_t>(i * kWindowUs / 1000), to_ms, sample.khz, sample.khz, sample.khz, sample.divider});
    }
    return segments;
}
