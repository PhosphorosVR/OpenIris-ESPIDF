#pragma once
#ifndef CAMERATYPES_HPP
#define CAMERATYPES_HPP

#include "sdkconfig.h"

#if CONFIG_CAMERA_STATUS
#include <cstdint>
#include <vector>
#include "esp_err.h"
#include "esp_system.h"

// Camera lifecycle as reported by get_camera_status (docs/CAM_CE_RESET_Analyse.md, section 10).
enum class CameraRunState : uint8_t
{
    Uninitialized,
    Starting,
    Running,
    Stopping,
    Off,
    Failed,
};

// Whether this board routes CAM_CE and CAM_RESET, decided once at boot.
enum class LinePresence : uint8_t
{
    Unknown,  // probe not run or not conclusive
    Present,  // lines reach the camera
    Absent,   // pads not connected: every operation is a silent no-op
};

enum class LineOutcome : uint8_t
{
    Done,          // pad driven as requested
    NotAvailable,  // board has no such line, pad left released
    Error,         // GPIO driver refused
};

// Result of the rail check (docs/CAM_CE_RESET_Analyse.md, section 5).
enum class RailVerdict : uint8_t
{
    NotChecked,
    Collapsed,     // rail below the end reading at both pads
    Partial,       // fell, but not below the collapse threshold
    NotCollapsed,  // did not fall (expected where the lines are absent)
    Inconclusive,  // no valid control reading, or the pads disagree
};

// Ordered by strength.
enum class RecoveryLevel : uint8_t
{
    Reinit,      // driver down and up again, camera stays powered
    HwReset,     // plus a CAM_RESET pulse
    PowerCycle,  // plus CAM_CE off, rail check
};

enum class RecoveryTrigger : uint8_t
{
    Bench,         // camera_power_cycle
    Command,       // recover_camera
    FrameTimeout,  // a consumer got no frame
    BootFailure,   // first camera init failed
};

struct CameraStatus
{
    CameraRunState state = CameraRunState::Uninitialized;
    esp_err_t init_result = ESP_OK;  // last esp_camera_init()
    uint16_t pid = 0;                // 0 until a sensor was detected
    esp_reset_reason_t reset_reason = ESP_RST_UNKNOWN;
    uint32_t frames_missing = 0;  // consumer requests that got no frame, since boot
};

// The camera clock as the hardware carries it, not as it was asked for. On the ESP32-S3
// XCLK is 160 MHz divided by a whole number, so a request of 23 MHz yields 26.67 MHz.
struct CameraClock
{
    uint32_t boot_hz = 0;           // Kconfig value the driver starts with
    uint32_t requested_hz = 0;      // value the firmware asked for last
    uint32_t actual_hz = 0;         // read back from the clock generator, 0: off or unknown
    const char* source = "unknown";  // clock the generator divides
    uint32_t source_hz = 0;
    uint16_t div_num = 0;  // whole divider
    uint8_t div_a = 0;     // fractional part b/a, 0/0: none
    uint8_t div_b = 0;
    bool pad_driven = false;  // XCLK pad routed to the generator and its output enabled
    int8_t pad_drive = -1;    // drive capability 0..3, -1: unknown
};

// Sensor clock tree derived from the sensor's own registers and the real XCLK.
struct SensorClock
{
    const char* failed = nullptr;  // nullptr: read, otherwise why not
    uint16_t pid = 0;
    uint8_t regs[6] = {};      // OV3660: 0x303a..0x303d, 0x3824, 0x460c; OV2640: CLKRC, R_DVP_SP
    uint8_t reg_count = 0;
    uint32_t vco_hz = 0;       // OV3660 only
    uint32_t sysclk_hz = 0;    // OV3660: SYSCLK; OV2640: internal clock after CLKRC
    uint32_t pclk_hz = 0;      // OV3660 only
    uint16_t hts = 0;          // OV3660 only: total line length and frame height
    uint16_t vts = 0;
    uint32_t frame_period_us = 0;  // OV3660 only: hts * vts / sysclk
};

#if CONFIG_CAMERA_TEST_HOOKS
// A stretch of the XCLK trace in which the measured frequency and the divider held.
struct ClockTraceSegment
{
    uint32_t from_ms;  // since the trace started
    uint32_t to_ms;
    uint16_t khz_first;
    uint16_t khz_min;  // counted on the pad, 10 ms windows
    uint16_t khz_max;
    uint16_t divider;  // clock generator setting at that time
};
#endif

struct CycleRequest
{
    RecoveryLevel level = RecoveryLevel::PowerCycle;
    uint32_t off_ms = 500;      // power cycle: CE low time, the minimum when adaptive
    bool adaptive_off = false;  // then hold CE low until the rail collapsed, up to 3 s
    bool trace = false;         // record the fall and rise of the rail
    bool force = false;         // drive the lines even where the probe found none
};

struct RailPoint
{
    uint32_t t_us;  // since CE low (fall) or CE release (rise)
    int16_t mv[2];
};

struct CycleReport
{
    RecoveryLevel level = RecoveryLevel::Reinit;
    LineOutcome power = LineOutcome::NotAvailable;
    LineOutcome reset = LineOutcome::NotAvailable;
    RailVerdict rail = RailVerdict::NotChecked;
    int control_mv[2] = {-1, -1};  // powered and in reset, before CE low
    int end_mv[2] = {-1, -1};      // end of the off time
    uint32_t off_ms = 0;           // measured CE low time
    int32_t rise_us = -1;          // CE release until both pads are back near control; -1 if not traced
    esp_err_t reinit = ESP_FAIL;
    uint16_t pid_before = 0;
    uint16_t pid_after = 0;
    bool first_frame = false;
    uint32_t first_frame_ms = 0;
    uint32_t duration_ms = 0;
    const char* failed_step = nullptr;  // nullptr on success
    uint32_t stack_free_min = 0;        // bytes left on the camera task
    std::vector<RailPoint> fall;
    std::vector<RailPoint> rise;
};

#if CONFIG_CAMERA_RECOVERY_ENABLE
struct RecoveryCounter
{
    uint32_t attempts = 0;
    uint32_t successes = 0;
};

// Compact record of one recovery, kept for get_camera_status.
struct RecoveryEntry
{
    uint32_t uptime_s = 0;
    RecoveryTrigger trigger = RecoveryTrigger::Command;
    RecoveryLevel level = RecoveryLevel::Reinit;
    RailVerdict rail = RailVerdict::NotChecked;
    const char* failed_step = nullptr;  // string literal, nullptr on success
    int8_t held = -1;                   // 1: frames kept coming for 30 s, 0: did not, -1: open
    uint32_t off_ms = 0;
    uint32_t first_frame_ms = 0;
    uint32_t duration_ms = 0;
};

enum class RecoveryRefusal : uint8_t
{
    Cooldown,
    Suspended,
    Busy,
    Count,
};

// Counters are the test result of an ESD run; they live until the next reset.
struct RecoveryStats
{
    static constexpr int kTriggers = 4;
    static constexpr int kLevels = 3;
    static constexpr int kVerdicts = 5;
    static constexpr int kLast = 4;

    RecoveryCounter by_trigger[kTriggers];  // index: RecoveryTrigger
    RecoveryCounter by_level[kLevels];      // index: RecoveryLevel
    uint32_t rail[kVerdicts] = {};          // index: RailVerdict
    uint32_t refused[static_cast<int>(RecoveryRefusal::Count)] = {};
    uint32_t held = 0;           // restarts after which frames kept coming for 30 s
    uint32_t not_held = 0;       // restarts that worked, but the camera was lost again before
    uint32_t unheld_in_row = 0;  // failed or not held, since the last one that held
    uint32_t suspensions = 0;
    uint32_t resumes = 0;                // suspensions lifted by the quiet time
    uint32_t unheld_limit = 0;           // unheld_in_row that suspends
    uint32_t resume_in_s = 0;            // while suspended: quiet time left, lifted at the next trigger after it
    bool suspended = false;              // automatic triggers refused
    bool restarted_by_recovery = false;  // this boot follows a recovery ESP restart
#if CONFIG_CAMERA_RECOVERY_ESP_RESTART
    bool esp_restart_armed = false;  // false after such a restart until a start held
#endif
    RecoveryEntry last[kLast];           // ring, newest at (last_next - 1)
    uint8_t last_count = 0;
    uint8_t last_next = 0;
};

const char* recoveryRefusalName(RecoveryRefusal refusal);

// What passed the frame gate since the last reset of these numbers. Tells a slow USB
// transfer (held long) from a camera that delivers late (wait long).
struct CameraFrameStats
{
    uint32_t window_ms = 0;     // time these numbers cover
    uint32_t delivered = 0;     // frames handed to the consumer
    uint32_t returned = 0;      // frames the consumer gave back in time
    uint32_t stale = 0;         // given back late: the host had stopped reading
    uint32_t bytes_min = 0;     // JPEG size
    uint32_t bytes_avg = 0;
    uint32_t bytes_max = 0;
    uint32_t held_us_min = 0;   // consumer had the frame (UVC: the USB transfer)
    uint32_t held_us_avg = 0;
    uint32_t held_us_max = 0;
    uint32_t wait_us_avg = 0;   // consumer waited in the driver for the frame
    uint32_t wait_us_max = 0;
    uint32_t interval_us_max = 0;  // longest time between two deliveries
};
#endif

// Where the last panic happened. Addresses are resolved with the ELF of the same build:
// xtensa-esp32s3-elf-addr2line -pfiaC -e build/blink.elf <addresses>
constexpr int kPanicBacktraceDepth = 16;
struct PanicInfo
{
    char reason[64];    // as the panic handler names it, or the abort message
    char task[16];      // task that ran on the core
    uint32_t cause;     // EXCCAUSE
    uint32_t vaddr;     // EXCVADDR
    uint32_t backtrace[kPanicBacktraceDepth];  // [0] is the faulting address
    uint8_t depth;
    uint8_t core;
    uint32_t boots_ago;  // 0: the panic ended the run before this one
};

const char* cameraRunStateName(CameraRunState state);
const char* resetReasonName(esp_reset_reason_t reason);
const char* linePresenceName(LinePresence presence);
const char* lineOutcomeName(LineOutcome outcome);
const char* railVerdictName(RailVerdict verdict);
const char* recoveryLevelName(RecoveryLevel level);
const char* recoveryTriggerName(RecoveryTrigger trigger);

#endif  // CONFIG_CAMERA_STATUS
#endif  // CAMERATYPES_HPP
