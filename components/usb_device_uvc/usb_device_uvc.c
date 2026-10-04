/*
 * SPDX-FileCopyrightText: 2022-2024 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Apache-2.0
 */
#include <string.h>
#include <inttypes.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_check.h"
#if CONFIG_TINYUSB_RHPORT_HS
#include "soc/hp_sys_clkrst_reg.h"
#include "soc/hp_system_reg.h"
#else
#include "esp_private/usb_phy.h"
#endif
#include "tusb.h"
#include "usb_device_uvc.h"
#include "usb_dcd_guard.h"
#include "tusb/uvc_frame_config.h"

static const char *TAG = "usbd_uvc";

#define UVC_CAM_NUM 1

const uvc_frame_info_t UVC_FRAMES_INFO_320[UVC_FRAME_NUM] = {
    {320, 320, 60},
};

const uvc_frame_info_t UVC_FRAMES_INFO_240[UVC_FRAME_NUM] = {
    {240, 240, 60},
};

static const uvc_frame_info_t *s_active_frames = UVC_FRAMES_INFO_320;
static int s_active_frame_num = UVC_FRAME_NUM;
static bool s_use_320 = true;

typedef struct
{
#if !CONFIG_TINYUSB_RHPORT_HS
    usb_phy_handle_t phy_hdl;
#endif
    bool uvc_init[UVC_CAM_NUM];
    uvc_format_t format[UVC_CAM_NUM];
    uvc_device_config_t user_config[UVC_CAM_NUM];
    TaskHandle_t uvc_task_hdl[UVC_CAM_NUM];
    uint32_t interval_ms[UVC_CAM_NUM];
} uvc_device_t;

static uvc_device_t s_uvc_device;

// Written in the TinyUSB task only.
static bool s_stream_stopped_by_suspend;
static uint32_t s_suspend_count;
static uint32_t s_resume_count;
#if CONFIG_CAMERA_TEST_HOOKS
static bool s_skip_sof_watch;
#endif

void uvc_select_frame_profile(bool use_320)
{
    s_use_320 = use_320;
    s_active_frames = use_320 ? UVC_FRAMES_INFO_320 : UVC_FRAMES_INFO_240;
    s_active_frame_num = UVC_FRAME_NUM;
}

bool uvc_is_frame_profile_320(void)
{
    return s_use_320;
}

static esp_err_t usb_phy_init(void)
{
#if !CONFIG_TINYUSB_RHPORT_HS
    // Configure USB PHY
    usb_phy_config_t phy_conf = {
        .controller = USB_PHY_CTRL_OTG,
        .otg_mode = USB_OTG_MODE_DEVICE,
        .target = USB_PHY_TARGET_INT,
    };
    esp_err_t ret = usb_new_phy(&phy_conf, &s_uvc_device.phy_hdl);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "usb_new_phy failed: %s", esp_err_to_name(ret));
        return ret;
    }
#endif
    return ESP_OK;
}

static inline uint32_t get_time_millis(void)
{
    return (uint32_t)(esp_timer_get_time() / 1000);
}

static void tusb_device_task(void *arg)
{
    while (1)
    {
        tud_task();
    }
}

void tud_mount_cb(void)
{
    ESP_LOGI(TAG, "Mount");
}

// Invoked when device is unmounted
void tud_umount_cb(void)
{
    ESP_LOGI(TAG, "UN-Mount");
}

void tud_suspend_cb(bool remote_wakeup_en)
{
    (void)remote_wakeup_en;

    // Only invoke stop_cb when a stream is actually active.
    // USB hosts routinely suspend the bus right after enumeration
    // (before any stream is committed).  Calling stop_cb at that
    // point sets s_stopping=true, which is never cleared because
    // camera_start_cb hasn't run yet — permanently blocking frame
    // acquisition.
    if (tud_video_n_streaming(0, 0) && s_uvc_device.user_config[0].stop_cb)
    {
        s_uvc_device.user_config[0].stop_cb(s_uvc_device.user_config[0].cb_ctx);
        s_stream_stopped_by_suspend = true;
    }
    ++s_suspend_count;
    // The controller reports a suspend after 3 ms without bus activity. If the bus was not
    // suspended, no resume follows: the stack would stay suspended and hold back the serial
    // replies, and the stream would stay stopped. The next start-of-frame resumes instead.
#if CONFIG_CAMERA_TEST_HOOKS
    if (s_skip_sof_watch)
    {
        s_skip_sof_watch = false;
        ESP_LOGW(TAG, "Suspend, not watching for SOF (test)");
        return;
    }
#endif
    uvc_usb_watch_for_sof();
    ESP_LOGW(TAG, "Suspend");
}

// Invoked when usb bus is resumed
void tud_resume_cb(void)
{
    ++s_resume_count;
    // The host did not close the stream, so nothing else would start it again.
    if (s_stream_stopped_by_suspend && tud_video_n_streaming(0, 0) && s_uvc_device.user_config[0].resume_cb)
    {
        s_uvc_device.user_config[0].resume_cb(s_uvc_device.user_config[0].cb_ctx);
    }
    s_stream_stopped_by_suspend = false;
    // A serial reply written while suspended was not sent and nothing else would send it.
    tud_cdc_write_flush();
    ESP_LOGW(TAG, "Resume");
}

void uvc_usb_event_counts(uint32_t *suspends, uint32_t *resumes)
{
    *suspends = s_suspend_count;
    *resumes = s_resume_count;
}

#if (CFG_TUD_VIDEO)
//--------------------------------------------------------------------+
// USB Video
//--------------------------------------------------------------------+
static void video_task(void *arg)
{
    uint32_t start_ms = 0;
    uint32_t frame_num = 0;
    uint32_t frame_len = 0;
    uint32_t already_start = 0;
    uint32_t tx_busy = 0;
    uint32_t capture_failing = 0;
    uint8_t *uvc_buffer = s_uvc_device.user_config[0].uvc_buffer;
    uint32_t uvc_buffer_size = s_uvc_device.user_config[0].uvc_buffer_size;
    uvc_fb_t *pic = NULL;

    while (1)
    {
        if (!tud_video_n_streaming(0, 0))
        {
            already_start = 0;
            frame_num = 0;
            tx_busy = 0;
            // Drain any stale transfer-complete notification left over from
            // the previous streaming session so it cannot desynchronize
            // tx_busy and s_frame_inflight on the next session start.
            ulTaskNotifyTake(pdTRUE, 0);
            vTaskDelay(1);
            continue;
        }

        if (!already_start)
        {
            already_start = 1;
            start_ms = get_time_millis();
        }

        uint32_t cur = get_time_millis();
        if (cur - start_ms < s_uvc_device.interval_ms[0])
        {
            vTaskDelay(1);
            continue;
        }

        if (tx_busy)
        {
            uint32_t xfer_done = ulTaskNotifyTake(pdTRUE, 1);
            if (xfer_done == 0)
            {
                continue;
            }
            ++frame_num;
            tx_busy = 0;
        }

        start_ms += s_uvc_device.interval_ms[0];
        // Prevent burst catch-up if we fell far behind (e.g. preemption)
        if (cur - start_ms > 3 * s_uvc_device.interval_ms[0])
        {
            start_ms = cur;
        }
        ESP_LOGD(TAG, "frame %" PRIu32 " taking picture...", frame_num);
        pic = s_uvc_device.user_config[0].fb_get_cb(s_uvc_device.user_config[0].cb_ctx);
        if (pic)
        {
            ESP_LOGD(TAG, "Picture taken! Its size was: %zu bytes", pic->len);
            capture_failing = 0;
        }
        else
        {
            // Once per outage: during a camera restart this fails every 30 ms and would fill the log.
            if (!capture_failing)
            {
                ESP_LOGE(TAG, "Failed to capture picture");
                capture_failing = 1;
            }
            vTaskDelay(pdMS_TO_TICKS(30));
            continue;
        }

        if (pic->len == 0 || pic->len > uvc_buffer_size)
        {
            ESP_LOGW(TAG, "frame size invalid (len=%zu), dropping frame", pic->len);
            s_uvc_device.user_config[0].fb_return_cb(pic, s_uvc_device.user_config[0].cb_ctx);
            continue;
        }
        frame_len = pic->len;
        // Transfer directly from camera frame buffer — avoids a full-frame
        // memcpy and lets the DMA-capable DRAM buffer go straight to USB.
        // fb_return is deferred to xfer_complete callback (see below).
        // Drain any stale notification from a previous transfer that
        // completed after tx_busy was already cleared (e.g. during a
        // stream stop/start cycle).  Without this, the stale notification
        // causes ulTaskNotifyTake to succeed immediately on the NEXT
        // iteration, clearing tx_busy before the current transfer
        // finishes — desynchronizing tx_busy and s_frame_inflight.
        ulTaskNotifyTake(pdTRUE, 0);
        tx_busy = 1;
        tud_video_n_frame_xfer(0, 0, (void *)pic->buf, frame_len);
        ESP_LOGD(TAG, "frame %" PRIu32 " transfer start, size %" PRIu32, frame_num, frame_len);
    }
}

void tud_video_frame_xfer_complete_cb(uint_fast8_t ctl_idx, uint_fast8_t stm_idx)
{
    (void)ctl_idx;
    (void)stm_idx;
    // Return the camera frame buffer now that USB has finished reading it.
    // This was deferred from video_task to avoid the memcpy into a separate
    // transfer buffer — the USB controller reads directly from the camera FB.
    if (s_uvc_device.user_config[ctl_idx].fb_return_cb)
    {
        // fb_get_cb stores the pic pointer internally (s_fb / s_frame_inflight);
        // fb_return_cb will retrieve and release it.
        s_uvc_device.user_config[ctl_idx].fb_return_cb(NULL, s_uvc_device.user_config[ctl_idx].cb_ctx);
    }
    xTaskNotifyGive(s_uvc_device.uvc_task_hdl[ctl_idx]);
}

int tud_video_commit_cb(uint_fast8_t ctl_idx, uint_fast8_t stm_idx,
                        video_probe_and_commit_control_t const *parameters)
{
    (void)ctl_idx;
    (void)stm_idx;
    /* convert unit to ms from 100 ns */
    ESP_LOGI(TAG, "bFrameIndex: %u", parameters->bFrameIndex);
    ESP_LOGI(TAG, "dwFrameInterval: %" PRIu32 "", parameters->dwFrameInterval);
    if (parameters->bFrameIndex == 0 || parameters->bFrameIndex > s_active_frame_num)
    {
        return VIDEO_ERROR_OUT_OF_RANGE;
    }
    s_uvc_device.interval_ms[ctl_idx] = parameters->dwFrameInterval / 10000;
    int frame_index = parameters->bFrameIndex - 1;
    const uvc_frame_info_t *info = &s_active_frames[frame_index];
    esp_err_t ret = s_uvc_device.user_config[ctl_idx].start_cb(s_uvc_device.format[ctl_idx], info->width,
                                                               info->height, info->rate, s_uvc_device.user_config[ctl_idx].cb_ctx);

    if (ret != ESP_OK)
    {
        ESP_LOGE(TAG, "camera init failed");
        return VIDEO_ERROR_OUT_OF_RANGE;
    }
    return VIDEO_ERROR_NONE;
}
#endif

esp_err_t uvc_device_config(int index, uvc_device_config_t *config)
{
    ESP_RETURN_ON_FALSE(index < UVC_CAM_NUM, ESP_ERR_INVALID_ARG, TAG, "index is invalid");
    ESP_RETURN_ON_FALSE(config != NULL, ESP_ERR_INVALID_ARG, TAG, "config is NULL");
    ESP_RETURN_ON_FALSE(config->start_cb != NULL, ESP_ERR_INVALID_ARG, TAG, "start_cb is NULL");
    ESP_RETURN_ON_FALSE(config->fb_get_cb != NULL, ESP_ERR_INVALID_ARG, TAG, "fb_get_cb is NULL");
    ESP_RETURN_ON_FALSE(config->fb_return_cb != NULL, ESP_ERR_INVALID_ARG, TAG, "fb_return_cb is NULL");
    ESP_RETURN_ON_FALSE(config->stop_cb != NULL, ESP_ERR_INVALID_ARG, TAG, "stop_cb is NULL");
    ESP_RETURN_ON_FALSE(config->uvc_buffer != NULL, ESP_ERR_INVALID_ARG, TAG, "uvc_buffer is NULL");
    ESP_RETURN_ON_FALSE(config->uvc_buffer_size > 0, ESP_ERR_INVALID_ARG, TAG, "uvc_buffer_size is 0");

    s_uvc_device.user_config[index] = *config;
    s_uvc_device.interval_ms[index] = 1000 / (index == 0 ? UVC_CAM1_FRAME_RATE : UVC_CAM2_FRAME_RATE);
    s_uvc_device.uvc_init[index] = true;
    return ESP_OK;
}

esp_err_t uvc_device_init(void)
{
    ESP_RETURN_ON_FALSE(s_uvc_device.uvc_init[0], ESP_ERR_INVALID_STATE, TAG, "uvc device 0 not init");

#ifdef CONFIG_FORMAT_MJPEG_CAM1
    s_uvc_device.format[0] = UVC_FORMAT_JPEG;
#endif

    // init device stack on configured roothub port
    esp_err_t phy_ret = usb_phy_init();
    if (phy_ret != ESP_OK) {
        return phy_ret;
    }
    bool usb_init = tusb_init();
    if (!usb_init)
    {
        ESP_LOGE(TAG, "USB Device Stack Init Fail");
        return ESP_FAIL;
    }

    BaseType_t core_id = (CONFIG_UVC_TINYUSB_TASK_CORE < 0) ? tskNO_AFFINITY : CONFIG_UVC_TINYUSB_TASK_CORE;
    // The stream start runs in this task, down to the sensor setup: 4096 left 680 bytes.
    xTaskCreatePinnedToCore(tusb_device_task, "TinyUSB", 6144, NULL, CONFIG_UVC_TINYUSB_TASK_PRIORITY, NULL, core_id);
#if (CFG_TUD_VIDEO)
    core_id = (CONFIG_UVC_CAM1_TASK_CORE < 0) ? tskNO_AFFINITY : CONFIG_UVC_CAM1_TASK_CORE;
    xTaskCreatePinnedToCore(video_task, "UVC", 4096, NULL, CONFIG_UVC_CAM1_TASK_PRIORITY, &s_uvc_device.uvc_task_hdl[0], core_id);
#endif
    ESP_LOGI(TAG, "UVC Device Start, Version: %d.%d.%d", USB_DEVICE_UVC_VER_MAJOR, USB_DEVICE_UVC_VER_MINOR, USB_DEVICE_UVC_VER_PATCH);
    return ESP_OK;
}

#if CONFIG_CAMERA_TEST_HOOKS
#include "device/dcd.h"
#include "device/usbd_pvt.h"
#include "soc/soc.h"

#define UVC_USB_OTG_BASE 0x60080000UL  // the DWC2 core, as in tinyusb's dwc2_esp32.h

// Test builds: the state of the device stack (part 0) and of the IN endpoints (parts 1 to 3),
// read straight from the controller. Returns false when there is no such part.
bool uvc_usb_state(int part, char *out, size_t size)
{
    const volatile uint32_t *reg = (const volatile uint32_t *)UVC_USB_OTG_BASE;
    if (part == 0)
    {
        snprintf(out, size,
                 "mounted=%d suspended=%d suspends=%" PRIu32 " resumes=%" PRIu32 " cdc_tx=%u gintmsk=%08" PRIx32 " gintsts=%08" PRIx32 " empmsk=%" PRIx32
                 " daintmsk=%08" PRIx32 " dsts=%08" PRIx32,
                 tud_mounted(), tud_suspended(), s_suspend_count, s_resume_count, (unsigned)(CFG_TUD_CDC_TX_BUFSIZE - tud_cdc_write_available()),
                 reg[0x018 / 4], reg[0x014 / 4], reg[0x834 / 4], reg[0x81c / 4], reg[0x808 / 4]);
        return true;
    }
    if (part > 3)
    {
        return false;
    }
    const volatile uint32_t *ep = reg + (0x900 + 0x20 * part) / 4;
    snprintf(out, size, "ep%d in: ctl=%08" PRIx32 " int=%08" PRIx32 " tsiz=%08" PRIx32 " txfsts=%08" PRIx32 " busy=%d", part, ep[0], ep[2], ep[4], ep[6],
             usbd_edpt_busy(0, 0x80 | part));
    return true;
}

void uvc_usb_fake_suspend(bool watch_sof)
{
    s_skip_sof_watch = !watch_sof;
    dcd_event_bus_signal(0, DCD_EVENT_SUSPEND, false);
}
#endif
