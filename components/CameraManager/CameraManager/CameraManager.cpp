#include "CameraManager.hpp"

const char* CAMERA_MANAGER_TAG = "[CAMERA_MANAGER]";

#if CONFIG_CAMERA_LOW_XCLK
#include <numeric>
// XCLK is 160 MHz divided by a whole number (ll_cam.c). The configured value has to be what the
// generator really makes, so that every number derived from it is real.
namespace
{
struct LowXclkPlan
{
    long long xclk_hz;
    long long pll_mult;
    constexpr long long divider() const
    {
        return 160000000 / xclk_hz;
    }
    constexpr long long vcoHz() const
    {
        return xclk_hz * pll_mult;
    }
    // PCLK / XCLK = multiplier / 20
    constexpr long long pclkRatioGcd() const
    {
        return std::gcd(pll_mult, 20LL);
    }
};
constexpr LowXclkPlan kWithLines{CONFIG_CAMERA_USB_XCLK_FREQ, CONFIG_CAMERA_OV3660_PLL_MULT};
#if CONFIG_CAMERA_POWER_CONTROL
// Boards whose line probe finds no CE/RESET lines: the ESP never resets the sensor there.
constexpr LowXclkPlan kNoLines{CONFIG_CAMERA_LOW_XCLK_NOLINES_FREQ, CONFIG_CAMERA_LOW_XCLK_NOLINES_PLL_MULT};
#endif
}  // namespace
#define LOW_XCLK_CHECKS(plan, FREQ, MULT)                                                                                                \
    static_assert(160000000 / (plan).divider() == (plan).xclk_hz, FREQ ": use 160000000 / divider, rounded down (see CAMERA_LOW_XCLK)"); \
    static_assert((plan).divider() % 2 == 0, FREQ ": odd divider, no 50 % duty cycle");                                                  \
    static_assert((plan).divider() >= 12 && (plan).divider() <= 24, FREQ ": divider outside 12..24");                                    \
    static_assert((plan).divider() != 16, FREQ ": XCLK must not be 10 MHz");                                                             \
    static_assert((plan).vcoHz() >= 150000000 && (plan).vcoHz() <= 216000000, MULT ": VCO outside 150..216 MHz");                       \
    static_assert(((plan).pll_mult / (plan).pclkRatioGcd()) % 2 == 0 || (20 / (plan).pclkRatioGcd()) % 2 == 0,                         \
                  MULT ": odd harmonics of XCLK and PCLK coincide")
LOW_XCLK_CHECKS(kWithLines, "CAMERA_USB_XCLK_FREQ", "CAMERA_OV3660_PLL_MULT");
#if CONFIG_CAMERA_POWER_CONTROL
LOW_XCLK_CHECKS(kNoLines, "CAMERA_LOW_XCLK_NOLINES_FREQ", "CAMERA_LOW_XCLK_NOLINES_PLL_MULT");
static_assert(kNoLines.divider() <= 22, "CAMERA_LOW_XCLK_NOLINES_FREQ: below 7.27 MHz the sensor failed to start on boards without CE/RESET lines");
// ov3660.c picks the multiplier by the clock.
static_assert(kNoLines.xclk_hz != kWithLines.xclk_hz || kNoLines.pll_mult == kWithLines.pll_mult,
              "CAMERA_LOW_XCLK_NOLINES_PLL_MULT: the same clock as CAMERA_USB_XCLK_FREQ needs the same multiplier");
#endif
#undef LOW_XCLK_CHECKS
static_assert(CONFIG_CAMERA_XCLK_FREQ_OV3660_OVERRIDE == 0, "CAMERA_LOW_XCLK: the OV3660 override must be 0");

bool CameraManager::lowXclkWithLines() const
{
#if CONFIG_CAMERA_POWER_CONTROL
    return camLines.available();
#else
    return true;
#endif
}

uint32_t CameraManager::lowXclkBootHz() const
{
#if CONFIG_CAMERA_POWER_CONTROL
    return static_cast<uint32_t>(this->lowXclkWithLines() ? kWithLines.xclk_hz : kNoLines.xclk_hz);
#else
    return static_cast<uint32_t>(kWithLines.xclk_hz);
#endif
}
#endif

struct CameraProfile
{
    framesize_t default_framesize;  // default resolution for this sensor
    int brightness;                 // image brightness offset
    int contrast;                   // image contrast
    int saturation;                 // color saturation (negative reduces chroma noise)
    int whitebal;                   // auto white balance on/off
    int awb_gain;                   // AWB gain on/off
    int wb_mode;                    // preset white balance mode
    int exposure_ctrl;              // auto exposure on/off
    int aec2;                       // advanced auto exposure on/off
    int ae_level;                   // exposure bias
    int aec_value;                  // manual exposure value when auto is off
    int gain_ctrl;                  // auto gain control on/off
    int agc_gain;                   // manual gain value when auto is off
    int gainceiling;                // max gain when auto gain is on
    int bpc;                        // black pixel correction on/off
    int wpc;                        // white pixel correction on/off
    int dcw;                        // downsize/crop window on/off
    int raw_gma;                    // raw gamma on/off
    int lenc;                       // lens correction on/off
    int colorbar;                   // test pattern on/off
    int special_effect;             // special effect (e.g., grayscale)
};

static const CameraProfile PROFILE_OV2640_BW = {
    .default_framesize = FRAMESIZE_240X240,
    .brightness = 2,
    .contrast = 2,
    .saturation = -2,
    .whitebal = 1,
    .awb_gain = 0,
    .wb_mode = 0,
    .exposure_ctrl = 0,
    .aec2 = 0,
    .ae_level = 0,
    .aec_value = 300,
    .gain_ctrl = 0,
    .agc_gain = 2,
    .gainceiling = 6,
    .bpc = 1,
    .wpc = 1,
    .dcw = 0,
    .raw_gma = 1,
    .lenc = 0,
    .colorbar = 0,
    .special_effect = 2,  // grayscale
};

static const CameraProfile PROFILE_OV3660_BW = {
    .default_framesize = FRAMESIZE_320X320,
    .brightness = 0,
    .contrast = 2,
    .saturation = -2,
    .whitebal = 0,
    .awb_gain = 0,
    .wb_mode = 0,
    .exposure_ctrl = 0,
    .aec2 = 0,
    .ae_level = -1,
    .aec_value = 260,
    .gain_ctrl = 0,
    .agc_gain = 2,
    .gainceiling = 4,
    .bpc = 1,
    .wpc = 1,
    .dcw = 0,
    .raw_gma = 1,
    .lenc = 1,
    .colorbar = 0,
    .special_effect = 2,  // grayscale
};

static const CameraProfile* select_profile(sensor_t* sensor)
{
    if (!sensor)
    {
        return &PROFILE_OV2640_BW;
    }
    switch (sensor->id.PID)
    {
        case OV3660_PID:
            return &PROFILE_OV3660_BW;
        default:
            return &PROFILE_OV2640_BW;
    }
}

CameraManager::CameraManager(std::shared_ptr<ProjectConfig> projectConfig, QueueHandle_t eventQueue) : projectConfig(projectConfig), eventQueue(eventQueue)
{
    sensor_mutex = xSemaphoreCreateMutex();
}

void CameraManager::setupCameraPinout()
{
    // Workaround for espM5SStack not having a defined camera
#ifdef CONFIG_CAMERA_MODULE_NAME
    ESP_LOGI(CAMERA_MANAGER_TAG, "[Camera]: Camera module is %s", CONFIG_CAMERA_MODULE_NAME);
#else
    ESP_LOGI(CAMERA_MANAGER_TAG, "[Camera]: Camera module is undefined");
#endif

    // camera external clock signal frequencies
    // 10000000 stable
    // 16500000 optimal freq on ESP32-CAM (default)
    // 20000000 max freq on ESP32-CAM
    // 24000000 optimal freq on ESP32-S3 // 23MHz same fps
    int xclk_freq_hz = CONFIG_CAMERA_WIFI_XCLK_FREQ;

#if CONFIG_CAMERA_MODULE_ESP_EYE
    /* IO13, IO14 is designed for JTAG by default,
     * to use it as generalized input,
     * firstly declare it as pullup input
     **/
    gpio_reset_pin(13);
    gpio_reset_pin(14);
    gpio_set_direction(13, GPIO_MODE_INPUT);
    gpio_set_direction(14, GPIO_MODE_INPUT);
    gpio_set_pull_mode(13, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode(14, GPIO_PULLUP_ONLY);
    ESP_LOGI(CAMERA_MANAGER_TAG, "ESP_EYE");
#elif CONFIG_CAMERA_MODULE_CAM_BOARD
    /* IO13, IO14 is designed for JTAG by default,
     * to use it as generalized input,
     * firstly declare it as pullup input
     **/

    gpio_reset_pin(13);
    gpio_reset_pin(14);
    gpio_set_direction(13, GPIO_MODE_INPUT);
    gpio_set_direction(14, GPIO_MODE_INPUT);
    gpio_set_pull_mode(13, GPIO_PULLUP_ONLY);
    gpio_set_pull_mode(14, GPIO_PULLUP_ONLY);

    ESP_LOGI(CAMERA_MANAGER_TAG, "CAM_BOARD");
#endif
#if CONFIG_GENERAL_INCLUDE_UVC_MODE
    xclk_freq_hz = CONFIG_CAMERA_USB_XCLK_FREQ;
#endif
#if CONFIG_CAMERA_LOW_XCLK
    // The line probe ran in beginSetup(); its result holds for the whole boot.
    xclk_freq_hz = static_cast<int>(this->lowXclkBootHz());
#endif

    config = {
        .pin_pwdn = CONFIG_PWDN_GPIO_NUM,      // CAM_PIN_PWDN,
        .pin_reset = CONFIG_RESET_GPIO_NUM,    // CAM_PIN_RESET,
        .pin_xclk = CONFIG_XCLK_GPIO_NUM,      // CAM_PIN_XCLK,
        .pin_sccb_sda = CONFIG_SIOD_GPIO_NUM,  // CAM_PIN_SIOD,
        .pin_sccb_scl = CONFIG_SIOC_GPIO_NUM,  // CAM_PIN_SIOC,

        .pin_d7 = CONFIG_Y9_GPIO_NUM,        /// CAM_PIN_D7,
        .pin_d6 = CONFIG_Y8_GPIO_NUM,        /// CAM_PIN_D6,
        .pin_d5 = CONFIG_Y7_GPIO_NUM,        // CAM_PIN_D5,
        .pin_d4 = CONFIG_Y6_GPIO_NUM,        // CAM_PIN_D4,
        .pin_d3 = CONFIG_Y5_GPIO_NUM,        // CAM_PIN_D3,
        .pin_d2 = CONFIG_Y4_GPIO_NUM,        // CAM_PIN_D2,
        .pin_d1 = CONFIG_Y3_GPIO_NUM,        // CAM_PIN_D1,
        .pin_d0 = CONFIG_Y2_GPIO_NUM,        // CAM_PIN_D0,
        .pin_vsync = CONFIG_VSYNC_GPIO_NUM,  // CAM_PIN_VSYNC,
        .pin_href = CONFIG_HREF_GPIO_NUM,    // CAM_PIN_HREF,
        .pin_pclk = CONFIG_PCLK_GPIO_NUM,    // CAM_PIN_PCLK,

        .xclk_freq_hz = xclk_freq_hz,  // Set in config
        .ledc_timer = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,

        .pixel_format = PIXFORMAT_JPEG,   // YUV422,GRAYSCALE,RGB565,JPEG
        .frame_size = FRAMESIZE_320X320,  // QQVGA-UXGA, For ESP32, do not use sizes above QVGA when not JPEG. The performance of the ESP32-S series has
                                          // improved a lot, but JPEG mode always gives better frame rates.

        .jpeg_quality = 8,  // 0-63, for OV series camera sensors, lower number means higher quality // Below 6 stability problems
        .fb_count = 2,      // When jpeg mode is used, if fb_count more than one, the driver will work in continuous mode.
        .fb_location = CAMERA_FB_IN_DRAM,
        .grab_mode = CAMERA_GRAB_LATEST,  // was CAMERA_GRAB_LATEST; new mode reduces frame skips at cost of minor latency
    };
}

void CameraManager::setupCameraSensor()
{
    ESP_LOGI(CAMERA_MANAGER_TAG, "Setting up camera sensor");

    camera_sensor = esp_camera_sensor_get();

    // OV2640-only: fixes corrupted jpegs, https://github.com/espressif/esp32-camera/issues/203
    // documentation https://www.uctronics.com/download/cam_module/OV2640DS.pdf
    // These registers (bank 0x00, reg 0xD3) have a different meaning on OV3660
    // and writing them blindly can destabilise the sensor clock.
    if (camera_sensor && camera_sensor->id.PID == OV2640_PID)
    {
        camera_sensor->set_reg(camera_sensor, 0xff, 0xff,
                               0x00);                          // banksel
        camera_sensor->set_reg(camera_sensor, 0xd3, 0xff, 5);  // clock divider
    }

    const CameraProfile* profile = select_profile(camera_sensor);

    auto apply_profile = [](sensor_t* s, const CameraProfile* p) {
        if (!s || !p)
        {
            return;
        }
        s->set_brightness(s, p->brightness);
        s->set_contrast(s, p->contrast);
        s->set_saturation(s, p->saturation);

        s->set_whitebal(s, p->whitebal);
        s->set_awb_gain(s, p->awb_gain);
        s->set_wb_mode(s, p->wb_mode);

        s->set_exposure_ctrl(s, p->exposure_ctrl);
        s->set_aec2(s, p->aec2);
        s->set_ae_level(s, p->ae_level);
        s->set_aec_value(s, p->aec_value);

        s->set_gain_ctrl(s, p->gain_ctrl);
        s->set_agc_gain(s, p->agc_gain);
        s->set_gainceiling(s, static_cast<gainceiling_t>(p->gainceiling));

        s->set_bpc(s, p->bpc);
        s->set_wpc(s, p->wpc);
        s->set_dcw(s, p->dcw);

        s->set_raw_gma(s, p->raw_gma);
        s->set_lenc(s, p->lenc);
        s->set_colorbar(s, p->colorbar);
        s->set_special_effect(s, p->special_effect);
    };

    // Apply H-mirror before apply_profile so all ISP flags are set prior to
    // the profile writes.
    // OV3660 has an inverted horizontal readout direction compared to OV2640.
    if (camera_sensor && camera_sensor->id.PID == OV3660_PID)
    {
        camera_sensor->set_hmirror(camera_sensor, 1);
    }

    apply_profile(camera_sensor, profile);

    // Harden DPC thresholds for thermal operation (Tj > 50 degC).
    // The defaults in sensor_default_regs are calibrated for Tj ~25 degC; on
    // modules with case temperature >60 degC real hot pixels grow past the
    // default thresholds and appear as jumping white pixel clusters in the
    // stream. More aggressive detection (lower MAX threshold) masks them.
    // OV3660 datasheet table 7-28, registers 0x5780-0x578A.
    // These values are a starting point; retune empirically if over/under.
    if (camera_sensor && camera_sensor->id.PID == OV3660_PID)
    {
        camera_sensor->set_reg(camera_sensor, 0x5780, 0xff, 0xfc);  // DPC_CTRL_00 enable
        camera_sensor->set_reg(camera_sensor, 0x5781, 0xff, 0x06);  // white max auto (def 0x0a)
        camera_sensor->set_reg(camera_sensor, 0x5782, 0xff, 0x06);  // black max auto (def 0x0a)
        camera_sensor->set_reg(camera_sensor, 0x5786, 0xff, 0x10);  // line thresh (def 0x08)
        camera_sensor->set_reg(camera_sensor, 0x5787, 0xff, 0x10);  // line MAD i/0 (def 0x08)
        camera_sensor->set_reg(camera_sensor, 0x5788, 0xff, 0x04);  // line MAD i/1 (def 0x02)
    }

    framesize_t sensor_default = profile ? profile->default_framesize : FRAMESIZE_240X240;
    if (camera_sensor)
    {
        ESP_LOGI(CAMERA_MANAGER_TAG, "Applying sensor default framesize %d for PID 0x%02x", sensor_default, camera_sensor->id.PID);
        camera_sensor->set_framesize(camera_sensor, sensor_default);
#if CONFIG_CAMERA_OV3660_FRAME_TIMING
        this->applyOv3660Timing(sensor_default);
#endif
    }
    ESP_LOGI(CAMERA_MANAGER_TAG, "Setting up camera sensor done");
}

#if CONFIG_CAMERA_OV3660_FRAME_TIMING
void CameraManager::applyOv3660Timing(const framesize_t frameSize)
{
    constexpr int kDriverHts = 2044;  // ratio_table 1x1 in ov3660_settings.h
    constexpr int kHts = CONFIG_CAMERA_OV3660_HTS;
    constexpr int kVts = CONFIG_CAMERA_OV3660_VTS;
#if CONFIG_CAMERA_LOW_XCLK && CONFIG_CAMERA_POWER_CONTROL
    constexpr int kVtsNoLines = CONFIG_CAMERA_LOW_XCLK_NOLINES_VTS;
#endif
    // The pause after the last line read, in sensor clock periods, against the shortest one
    // that lost no frame on the bench (docs/OV3660_BILDRATE.md).
#if CONFIG_CAMERA_OV3660_SKIP_LINES
    static_assert((kVts - 387) * kHts >= 17 * 2044, "pause between frames too short");
#if CONFIG_CAMERA_LOW_XCLK && CONFIG_CAMERA_POWER_CONTROL
    static_assert((kVtsNoLines - 387) * kHts >= 17 * 2044, "CAMERA_LOW_XCLK_NOLINES_VTS: pause between frames too short");
#endif
#else
    static_assert((kVts - 774) * kHts >= 9 * 2044, "pause between frames too short");
#if CONFIG_CAMERA_LOW_XCLK && CONFIG_CAMERA_POWER_CONTROL
    static_assert((kVtsNoLines - 774) * kHts >= 9 * 2044, "CAMERA_LOW_XCLK_NOLINES_VTS: pause between frames too short");
#endif
#endif
#if CONFIG_CAMERA_LOW_XCLK
    // Frame period in 80 MHz cycles = 2 x divider x HTS x VTS / multiplier; its phase to the
    // driver's capture restart has to walk through at least five positions (OV3660_BILDRATE.md).
    static_assert(kWithLines.pll_mult / std::gcd(kWithLines.pll_mult, 2 * kWithLines.divider() * kHts * kVts) >= 5,
                  "CAMERA_OV3660_VTS: frame start phase walks through fewer than five positions");
#if CONFIG_CAMERA_POWER_CONTROL
    static_assert(kNoLines.pll_mult / std::gcd(kNoLines.pll_mult, 2 * kNoLines.divider() * kHts * kVtsNoLines) >= 5,
                  "CAMERA_LOW_XCLK_NOLINES_VTS: frame start phase walks through fewer than five positions");
    const bool withLines = this->lowXclkWithLines();
    const int vts = withLines ? kVts : kVtsNoLines;
    const long long vcoHz = withLines ? kWithLines.vcoHz() : kNoLines.vcoHz();
#else
    constexpr int vts = kVts;
    constexpr long long vcoHz = kWithLines.vcoHz();
#endif
#else
    constexpr int vts = kVts;
#endif
    sensor_t* s = camera_sensor;
    if (!s || s->id.PID != OV3660_PID || frameSize != FRAMESIZE_320X320)
    {
        return;
    }
    int failed = 0;
#if CONFIG_CAMERA_OV3660_SKIP_LINES
    failed = s->set_reg(s, 0x3815, 0xff, 0x71);  // vertical increment: two lines out of eight
#endif
    failed = failed || s->set_reg(s, 0x380c, 0xffff, kHts) || s->set_reg(s, 0x380e, 0xffff, vts);
    // The exposure counts lines: same time at the new line length. The driver cuts it to
    // the line count.
#if CONFIG_CAMERA_LOW_XCLK
    // The profile's lines are meant at SYSCLK 50 MHz; SYSCLK here is VCO / 4.
    constexpr long long kDivisor = kHts * 200000000LL;
    const int lines = static_cast<int>((PROFILE_OV3660_BW.aec_value * kDriverHts * vcoHz + kDivisor / 2) / kDivisor);
#else
    const int lines = (PROFILE_OV3660_BW.aec_value * kDriverHts + kHts / 2) / kHts;
#endif
    failed = failed || s->set_aec_value(s, lines);
    if (failed || s->status.aec_value != lines)
    {
        ESP_LOGE(CAMERA_MANAGER_TAG, "OV3660: timing not set as configured (line length %d, %d lines per frame, exposure %d of %d lines)", kHts, vts,
                 s->status.aec_value, lines);
        return;
    }
    ESP_LOGI(CAMERA_MANAGER_TAG, "OV3660: line length %d, %d lines per frame, exposure %d lines", kHts, vts, lines);
}
#endif

#if CONFIG_CAMERA_XCLK_OV2640_REINIT || CONFIG_CAMERA_TEST_HOOKS
esp_err_t CameraManager::initDriver()
{
#if CONFIG_CAMERA_TEST_HOOKS
    // Bench: one start fails the way a missing sensor does.
    if (fail_next_init.exchange(false))
    {
        return ESP_ERR_NOT_FOUND;
    }
#endif
    esp_err_t result = esp_camera_init(&config);
#if CONFIG_CAMERA_XCLK_OV2640_REINIT
    // The boot value suits another sensor. An OV2640 gets a second init at its own frequency
    // instead of a switch on the running sensor: it then starts exactly as it does with that
    // frequency as the boot value.
    constexpr int kOv2640Hz = CONFIG_CAMERA_XCLK_FREQ_OV2640_OVERRIDE / 1000000 * 1000000;
    const sensor_t* sensor = result == ESP_OK ? esp_camera_sensor_get() : nullptr;
    if (sensor && sensor->id.PID == OV2640_PID && kOv2640Hz > 0 && kOv2640Hz != config.xclk_freq_hz)
    {
        ESP_LOGI(CAMERA_MANAGER_TAG, "OV2640: second init at %d Hz", kOv2640Hz);
        config.xclk_freq_hz = kOv2640Hz;
        esp_camera_deinit();
        result = esp_camera_init(&config);
    }
#endif
    return result;
}
#endif

bool CameraManager::setupCamera()
{
#if CONFIG_CAMERA_STATUS
    this->beginSetup();
#endif
    ESP_LOGI(CAMERA_MANAGER_TAG, "Setting up camera pinout");
    this->setupCameraPinout();
    ESP_LOGI(CAMERA_MANAGER_TAG, "Initializing camera...");

#if CONFIG_CAMERA_XCLK_OV2640_REINIT || CONFIG_CAMERA_TEST_HOOKS
    if (auto const hasCameraBeenInitialized = this->initDriver(); hasCameraBeenInitialized == ESP_OK)
#else
    if (auto const hasCameraBeenInitialized = esp_camera_init(&config); hasCameraBeenInitialized == ESP_OK)
#endif
    {
        ESP_LOGI(CAMERA_MANAGER_TAG, "Camera initialized: %s \r\n", esp_err_to_name(hasCameraBeenInitialized));

        constexpr auto event = SystemEvent{EventSource::CAMERA, CameraState_e::Camera_Success};
        xQueueSend(this->eventQueue, &event, 10);
    }
    else
    {
        ESP_LOGE(CAMERA_MANAGER_TAG, "Camera initialization failed with error: %s \r\n", esp_err_to_name(hasCameraBeenInitialized));
        ESP_LOGE(CAMERA_MANAGER_TAG,
                 "Camera most likely not seated properly in the socket. "
                 "Please "
                 "fix the "
                 "camera and reboot the device.\r\n");
        constexpr auto event = SystemEvent{EventSource::CAMERA, CameraState_e::Camera_Error};
        xQueueSend(this->eventQueue, &event, 10);
#if CONFIG_CAMERA_STATUS
        this->endSetup(hasCameraBeenInitialized);
#endif
#if CONFIG_CAMERA_AUTO_RECOVERY
        return this->recoverBootFailure();
#else
        return false;
#endif
    }

    // Per-sensor XCLK override applied after detection so SCCB probe stays stable.
    if (auto* detected_sensor = esp_camera_sensor_get())
    {
        auto* info = esp_camera_sensor_get_info(&detected_sensor->id);
        const uint32_t requested_xclk = [detected_sensor]() {
            switch (detected_sensor->id.PID)
            {
                case OV2640_PID:
                    return static_cast<uint32_t>(CONFIG_CAMERA_XCLK_FREQ_OV2640_OVERRIDE);
                case OV3660_PID:
                    return static_cast<uint32_t>(CONFIG_CAMERA_XCLK_FREQ_OV3660_OVERRIDE);
                default:
                    return static_cast<uint32_t>(0);
            }
        }();

        if (requested_xclk > 0)
        {
            uint32_t mhz = requested_xclk / 1000000U;
            if (mhz == 0)
            {
                ESP_LOGW(CAMERA_MANAGER_TAG, "XCLK override %lu Hz too low; keeping %lu Hz",
                         static_cast<unsigned long>(requested_xclk), static_cast<unsigned long>(config.xclk_freq_hz));
            }
            else
            {
                if ((requested_xclk % 1000000U) != 0)
                {
                    ESP_LOGW(CAMERA_MANAGER_TAG,
                             "XCLK override %lu Hz not multiple of 1MHz; rounding to %lu MHz (driver granularity)",
                             static_cast<unsigned long>(requested_xclk), static_cast<unsigned long>(mhz));
                }

                const uint32_t target_xclk = mhz * 1000000U;

                // Unified live-XCLK switch path for all sensors.
                // An earlier OV3660-specific deinit/reinit sequence is no
                // longer required because the OV3660 PLL coefficients now
                // adapt to the XCLK inside set_framesize, so the following
                // setupCameraSensor call reconfigures the PLL cleanly.
                if (target_xclk == config.xclk_freq_hz)
                {
                    ESP_LOGI(CAMERA_MANAGER_TAG,
                             "Camera %s (PID 0x%02x): XCLK already at %lu Hz, no switch needed",
                             info ? info->name : "unknown", detected_sensor->id.PID,
                             static_cast<unsigned long>(config.xclk_freq_hz));
                }
                else if (detected_sensor->set_xclk(detected_sensor, config.ledc_timer, static_cast<int>(mhz)) == 0)
                {
                    config.xclk_freq_hz = target_xclk;
                    ESP_LOGI(CAMERA_MANAGER_TAG,
                             "Camera %s (PID 0x%02x): applied XCLK override %lu Hz, waiting for PLL relock...",
                             info ? info->name : "unknown", detected_sensor->id.PID,
                             static_cast<unsigned long>(config.xclk_freq_hz));
                    // The sensor PLL has to re-lock after a REFIN change; 100 ms
                    // is conservative (typically 10-50 ms). setupCameraSensor then
                    // calls set_framesize, which runs set_pll with XCLK-correct
                    // coefficients.
                    vTaskDelay(pdMS_TO_TICKS(100));
                }
                else
                {
                    ESP_LOGW(CAMERA_MANAGER_TAG,
                             "Camera %s (PID 0x%02x): failed to apply XCLK override %lu Hz, keeping %lu Hz",
                             info ? info->name : "unknown", detected_sensor->id.PID,
                             static_cast<unsigned long>(requested_xclk), static_cast<unsigned long>(config.xclk_freq_hz));
                }
            }
        }
        else
        {
            ESP_LOGI(CAMERA_MANAGER_TAG,
                     "Camera %s (PID 0x%02x): using default XCLK %lu Hz",
                     info ? info->name : "unknown", detected_sensor->id.PID,
                     static_cast<unsigned long>(config.xclk_freq_hz));
        }
    }
    else
    {
        ESP_LOGW(CAMERA_MANAGER_TAG, "Camera sensor handle unavailable for XCLK override");
    }

#if CONFIG_GENERAL_INCLUDE_UVC_MODE
    const auto temp_sensor = esp_camera_sensor_get();

    // Thanks to lick_it, we discovered that OV5640 likes to overheat when
    // running at higher than usual xclk frequencies.
    // Hence, why we're limiting the faster ones for OV2640
    if (const auto camera_id = temp_sensor->id.PID; camera_id == OV5640_PID)
    {
        config.xclk_freq_hz = OV5640_XCLK_FREQ_HZ;
        esp_camera_deinit();
        esp_camera_init(&config);
    }

#endif

    this->setupCameraSensor();

    // EMC: minimum drive strength on XCLK (single short FPC load) slows the
    // edges and lowers harmonic emissions. The camera driver's pin setup does
    // not touch FUN_DRV, so this survives re-inits.
#if CONFIG_XCLK_GPIO_NUM >= 0
    gpio_set_drive_capability(static_cast<gpio_num_t>(CONFIG_XCLK_GPIO_NUM), GPIO_DRIVE_CAP_0);
#endif
#if CONFIG_CAMERA_STATUS
    this->endSetup(ESP_OK);
#endif
    return true;
}

void CameraManager::loadConfigData()
{
    if (!camera_sensor) return;
    ESP_LOGD(CAMERA_MANAGER_TAG, "Loading camera config data");
    CameraConfig_t cameraConfig = projectConfig->getCameraConfig();
    this->setHFlip(cameraConfig.href);
    this->setVFlip(cameraConfig.vflip);
    framesize_t requested_frame = static_cast<framesize_t>(cameraConfig.framesize);
    const CameraProfile* profile = select_profile(camera_sensor);
    if (camera_sensor && profile)
    {
        requested_frame = profile->default_framesize;
    }
    this->setCameraResolution(requested_frame);
    xSemaphoreTake(sensor_mutex, portMAX_DELAY);
    if (camera_sensor)  // checked again under the lock, see setVFlip()
    {
        camera_sensor->set_quality(camera_sensor, cameraConfig.quality);
        camera_sensor->set_agc_gain(camera_sensor, cameraConfig.brightness);
    }
    xSemaphoreGive(sensor_mutex);
    ESP_LOGD(CAMERA_MANAGER_TAG, "Loading camera config data done");
}

int CameraManager::setCameraResolution(const framesize_t frameSize)
{
#if CONFIG_CAMERA_RECOVERY_ENABLE
    return this->applyFrameSize(frameSize);
#else
    if (!camera_sensor) return -1;
    xSemaphoreTake(sensor_mutex, portMAX_DELAY);
    int ret = -1;
    if (camera_sensor->pixformat == PIXFORMAT_JPEG)
    {
        ret = camera_sensor->set_framesize(camera_sensor, frameSize);
#if CONFIG_CAMERA_OV3660_FRAME_TIMING
        this->applyOv3660Timing(frameSize);
#endif
    }
    xSemaphoreGive(sensor_mutex);
    return ret;
#endif
}

int CameraManager::setVFlip(const int direction)
{
    xSemaphoreTake(sensor_mutex, portMAX_DELAY);
    // Checked under the lock: a camera restart clears camera_sensor.
    int ret = camera_sensor ? camera_sensor->set_vflip(camera_sensor, direction) : -1;
    xSemaphoreGive(sensor_mutex);
    return ret;
}

int CameraManager::setHFlip(const int direction)
{
    xSemaphoreTake(sensor_mutex, portMAX_DELAY);
    // Checked under the lock: a camera restart clears camera_sensor.
    int ret = camera_sensor ? camera_sensor->set_hmirror(camera_sensor, direction) : -1;
    xSemaphoreGive(sensor_mutex);
    return ret;
}

int CameraManager::setVieWindow(int offsetX, int offsetY, int outputX, int outputY)
{
    // todo safariMonkey made a PoC, implement it here
    return 0;
}