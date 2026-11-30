// Only built with CONFIG_CAMERA_STATUS (see CMakeLists.txt).
#include "CameraManager.hpp"
#if CONFIG_CAMERA_RECOVERY_ENABLE
#include "CameraGate.hpp"
#endif
#include "soc/soc_caps.h"
#if SOC_LCDCAM_SUPPORTED
#include "soc/gpio_sig_map.h"
#include "soc/gpio_struct.h"
#include "soc/lcd_cam_struct.h"
#endif

static const char* CAMERA_STATUS_TAG = "[CAMERA_STATUS]";

const char* cameraRunStateName(const CameraRunState state)
{
    switch (state)
    {
        case CameraRunState::Starting:
            return "starting";
        case CameraRunState::Running:
            return "running";
        case CameraRunState::Stopping:
            return "stopping";
        case CameraRunState::Off:
            return "off";
        case CameraRunState::Failed:
            return "failed";
        default:
            return "uninitialized";
    }
}

const char* resetReasonName(const esp_reset_reason_t reason)
{
    switch (reason)
    {
        case ESP_RST_POWERON:
            return "power_on";
        case ESP_RST_EXT:
            return "external";
        case ESP_RST_SW:
            return "software";
        case ESP_RST_PANIC:
            return "panic";
        case ESP_RST_INT_WDT:
            return "interrupt_watchdog";
        case ESP_RST_TASK_WDT:
            return "task_watchdog";
        case ESP_RST_WDT:
            return "watchdog";
        case ESP_RST_DEEPSLEEP:
            return "deep_sleep";
        case ESP_RST_BROWNOUT:
            return "brownout";
        case ESP_RST_SDIO:
            return "sdio";
        case ESP_RST_USB:
            return "usb";
        case ESP_RST_JTAG:
            return "jtag";
        case ESP_RST_EFUSE:
            return "efuse";
        case ESP_RST_PWR_GLITCH:
            return "power_glitch";
        case ESP_RST_CPU_LOCKUP:
            return "cpu_lockup";
        default:
            return "unknown";
    }
}

const char* linePresenceName(const LinePresence presence)
{
    switch (presence)
    {
        case LinePresence::Present:
            return "present";
        case LinePresence::Absent:
            return "absent";
        default:
            return "unknown";
    }
}

const char* lineOutcomeName(const LineOutcome outcome)
{
    switch (outcome)
    {
        case LineOutcome::Done:
            return "done";
        case LineOutcome::NotAvailable:
            return "not_available";
        default:
            return "error";
    }
}

const char* railVerdictName(const RailVerdict verdict)
{
    switch (verdict)
    {
        case RailVerdict::Collapsed:
            return "collapsed";
        case RailVerdict::Partial:
            return "partial";
        case RailVerdict::NotCollapsed:
            return "not_collapsed";
        case RailVerdict::Inconclusive:
            return "inconclusive";
        default:
            return "not_checked";
    }
}

const char* recoveryLevelName(const RecoveryLevel level)
{
    switch (level)
    {
        case RecoveryLevel::HwReset:
            return "reset";
        case RecoveryLevel::PowerCycle:
            return "power_cycle";
        default:
            return "reinit";
    }
}

const char* recoveryTriggerName(const RecoveryTrigger trigger)
{
    switch (trigger)
    {
        case RecoveryTrigger::Command:
            return "command";
        case RecoveryTrigger::FrameTimeout:
            return "frame_timeout";
        case RecoveryTrigger::BootFailure:
            return "boot_failure";
        default:
            return "bench";
    }
}

// Power-on, restart_device and a host reset over USB. Anything else may be what an
// ESD test is looking for, so it gets a WARN line and ends up in the persistent log.
static bool isRoutineReset(const esp_reset_reason_t reason)
{
    return reason == ESP_RST_POWERON || reason == ESP_RST_SW || reason == ESP_RST_USB;
}

void CameraManager::beginSetup()
{
    if (!boot_seen)
    {
        boot_seen = true;
        status.reset_reason = esp_reset_reason();
        if (isRoutineReset(status.reset_reason))
        {
            ESP_LOGI(CAMERA_STATUS_TAG, "Last reset: %s", resetReasonName(status.reset_reason));
        }
        else
        {
            ESP_LOGW(CAMERA_STATUS_TAG, "Last reset: %s (not a routine restart)", resetReasonName(status.reset_reason));
        }
        cameraPanicCountBoot();
        if (PanicInfo panic; cameraLastPanic(panic) && panic.boots_ago == 0)
        {
            ESP_LOGW(CAMERA_STATUS_TAG, "Last panic: %s, task %s, core %u, at 0x%08lx, called from 0x%08lx 0x%08lx 0x%08lx", panic.reason, panic.task,
                     static_cast<unsigned>(panic.core), static_cast<unsigned long>(panic.backtrace[0]),
                     static_cast<unsigned long>(panic.depth > 1 ? panic.backtrace[1] : 0), static_cast<unsigned long>(panic.depth > 2 ? panic.backtrace[2] : 0),
                     static_cast<unsigned long>(panic.depth > 3 ? panic.backtrace[3] : 0));
        }
#if CONFIG_CAMERA_POWER_CONTROL
        // The camera is powered but not yet initialized: the only safe moment.
        camLines.probe();
#if CONFIG_CAMERA_LOW_XCLK
        ESP_LOGI(CAMERA_STATUS_TAG, "Low XCLK %lu Hz (%s)", static_cast<unsigned long>(this->lowXclkBootHz()),
                 this->lowXclkWithLines() ? "board with CE/RESET lines" : "set for boards without CE/RESET lines");
        this->resetSensorAtBoot();
#endif
#endif
        this->startCameraTask();
#if CONFIG_CAMERA_RECOVERY_ENABLE
        this->checkRestartMarker();
#endif
    }
    status.state = CameraRunState::Starting;
}

void CameraManager::endSetup(const esp_err_t result)
{
    status.init_result = result;
    if (result != ESP_OK)
    {
        status.state = CameraRunState::Failed;
        return;
    }
    const sensor_t* sensor = esp_camera_sensor_get();
    status.pid = sensor ? sensor->id.PID : 0;
    status.state = CameraRunState::Running;
    // The generator rounds: what was asked for and what the pad carries can differ.
    const CameraClock xclk = this->clock();
    ESP_LOGI(CAMERA_STATUS_TAG, "XCLK asked %lu Hz, real %lu Hz (%s / %u)", static_cast<unsigned long>(xclk.requested_hz),
             static_cast<unsigned long>(xclk.actual_hz), xclk.source, static_cast<unsigned>(xclk.div_num));
#if CONFIG_CAMERA_RECOVERY_ENABLE
    // Within a cycle the gate opens only after the first frame proved the camera.
    if (!in_cycle)
    {
        this->watchBootRun();
        cameraGateOpen();
    }
#endif
}

CameraClock CameraManager::clock() const
{
    CameraClock clock{};
#if CONFIG_CAMERA_LOW_XCLK
    clock.boot_hz = this->lowXclkBootHz();
#elif CONFIG_GENERAL_INCLUDE_UVC_MODE
    clock.boot_hz = CONFIG_CAMERA_USB_XCLK_FREQ;
#else
    clock.boot_hz = CONFIG_CAMERA_WIFI_XCLK_FREQ;
#endif
    clock.requested_hz = static_cast<uint32_t>(config.xclk_freq_hz);
#if SOC_LCDCAM_SUPPORTED
    // The camera driver generates XCLK in LCD_CAM: source / (div_num + div_b / div_a).
    // cam_clk_sel as in soc/lcd_cam_struct.h; the PLL runs at 480 MHz at every CPU speed.
    static constexpr struct
    {
        const char* name;
        uint32_t hz;
    } kSources[] = {{"off", 0}, {"xtal", CONFIG_XTAL_FREQ * 1000000U}, {"pll_240m", 240000000U}, {"pll_160m", 160000000U}};
    const auto& source = kSources[LCD_CAM.cam_ctrl.cam_clk_sel & 0x3];
    clock.source = source.name;
    clock.source_hz = source.hz;
    const uint32_t div_num = LCD_CAM.cam_ctrl.cam_clkm_div_num;
    clock.div_num = div_num ? div_num : 256;  // 0 stands for 256
    clock.div_a = LCD_CAM.cam_ctrl.cam_clkm_div_a;
    clock.div_b = LCD_CAM.cam_ctrl.cam_clkm_div_b;
    if (clock.div_a)
    {
        const uint64_t divider_times_a = static_cast<uint64_t>(clock.div_num) * clock.div_a + clock.div_b;
        clock.actual_hz = static_cast<uint32_t>(static_cast<uint64_t>(source.hz) * clock.div_a / divider_times_a);
    }
    else
    {
        clock.actual_hz = source.hz / clock.div_num;
    }
#if CONFIG_XCLK_GPIO_NUM >= 0
    constexpr int pin = CONFIG_XCLK_GPIO_NUM;
    const bool output_on = pin < 32 ? (GPIO.enable >> pin) & 1U : (GPIO.enable1.val >> (pin - 32)) & 1U;
    clock.pad_driven = output_on && GPIO.func_out_sel_cfg[pin].func_sel == CAM_CLK_IDX;
    gpio_drive_cap_t drive = GPIO_DRIVE_CAP_DEFAULT;
    if (gpio_get_drive_capability(static_cast<gpio_num_t>(pin), &drive) == ESP_OK)
    {
        clock.pad_drive = static_cast<int8_t>(drive);
    }
#endif
#else
    // LEDC targets: the timer is not read back here.
    clock.source = "ledc";
#endif
    return clock;
}

SensorClock CameraManager::sensorClock()
{
    SensorClock out{};
    const uint32_t xclk_hz = this->clock().actual_hz;
    xSemaphoreTake(sensor_mutex, portMAX_DELAY);
    // Checked under the lock: a camera restart clears camera_sensor.
    sensor_t* sensor = camera_sensor;
    if (!sensor || !sensor->get_reg)
    {
        out.failed = "camera_down";
    }
    else
    {
        out.pid = sensor->id.PID;
        // The drivers return whatever byte was on the stack when an SCCB read fails, so
        // these numbers are a readout, not a proof; the chip id read guards the OV3660 case.
        const auto reg = [sensor](const int address) { return static_cast<uint8_t>(sensor->get_reg(sensor, address, 0xff)); };
        if (out.pid == OV3660_PID)
        {
            static constexpr int kRegs[] = {0x303a, 0x303b, 0x303c, 0x303d, 0x3824, 0x460c};
            if (reg(0x300a) != 0x36)
            {
                out.failed = "sccb";
            }
            else
            {
                for (const int address : kRegs)
                {
                    out.regs[out.reg_count++] = reg(address);
                }
                out.hts = static_cast<uint16_t>(reg(0x380c) << 8 | reg(0x380d));
                out.vts = static_cast<uint16_t>(reg(0x380e) << 8 | reg(0x380f));
                // Same tree as calc_sysclk() in ov3660.c, fed with the real XCLK.
                static constexpr uint32_t kPreDiv2x[] = {2, 3, 4, 6};
                static constexpr uint32_t kSeld52x[] = {2, 2, 4, 5};
                const bool bypass = out.regs[0] & 0x80;
                const uint32_t multiplier = out.regs[1] & 0x1f;
                const uint32_t sys_div = (out.regs[2] & 0x0f) ? (out.regs[2] & 0x0f) : 1;
                const uint32_t pre_div2x = kPreDiv2x[(out.regs[3] >> 4) & 0x3];
                const uint32_t root = (out.regs[3] & 0x40) ? 2 : 1;
                const uint32_t seld52x = kSeld52x[out.regs[3] & 0x3];
                const uint32_t pclk_div = (out.regs[5] & 0x02) && (out.regs[4] & 0x1f) ? (out.regs[4] & 0x1f) : 1;
                const uint64_t vco = static_cast<uint64_t>(xclk_hz) * multiplier * root * 2 / pre_div2x;
                const uint64_t pll = bypass ? xclk_hz : vco * 2 / sys_div / seld52x;
                out.vco_hz = static_cast<uint32_t>(vco);
                out.sysclk_hz = static_cast<uint32_t>(pll / 4);
                out.pclk_hz = static_cast<uint32_t>(pll / 2 / pclk_div);
                if (out.sysclk_hz)
                {
                    out.frame_period_us = static_cast<uint32_t>(static_cast<uint64_t>(out.hts) * out.vts * 1000000ULL / out.sysclk_hz);
                }
            }
        }
        else if (out.pid == OV2640_PID)
        {
            // Bit 8 of the address selects the sensor bank: CLKRC there, R_DVP_SP in the DSP bank.
            out.regs[out.reg_count++] = reg(0x111);
            out.regs[out.reg_count++] = reg(0x0d3);
            out.sysclk_hz = static_cast<uint32_t>(static_cast<uint64_t>(xclk_hz) * ((out.regs[0] & 0x80) ? 2 : 1) / ((out.regs[0] & 0x3f) + 1));
        }
        else
        {
            out.failed = "sensor_not_covered";
        }
    }
    xSemaphoreGive(sensor_mutex);
    return out;
}

CameraStatus CameraManager::getStatus() const
{
    CameraStatus copy = status;
#if CONFIG_CAMERA_RECOVERY_ENABLE
    copy.frames_missing = frames_missing.load(std::memory_order_relaxed);
#endif
    return copy;
}
