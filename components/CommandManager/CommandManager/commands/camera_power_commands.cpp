#include "camera_power_commands.hpp"
#include <cstdio>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#if CONFIG_GENERAL_INCLUDE_UVC_MODE
#include "usb_device_uvc.h"
#endif

namespace
{
// json.value() aborts on a value of the wrong type (no exceptions), so look first.
bool flag(const nlohmann::json& json, const char* key, const bool fallback)
{
    return json.is_object() && json.contains(key) && json[key].is_boolean() ? json[key].get<bool>() : fallback;
}

nlohmann::json toJson(const RailPoint& point)
{
    return nlohmann::json::array({point.t_us, point.mv[0], point.mv[1]});
}

#if CONFIG_CAMERA_RECOVERY_ENABLE
nlohmann::json counterJson(const RecoveryCounter& counter)
{
    return {{"attempts", counter.attempts}, {"successes", counter.successes}};
}
#endif
}  // namespace

nlohmann::json cycleReportJson(const CycleReport& report)
{
    auto result = nlohmann::json{
        {"level", recoveryLevelName(report.level)},
        {"steps",
         {
             {"power", lineOutcomeName(report.power)},
             {"reset", lineOutcomeName(report.reset)},
             {"reinit", esp_err_to_name(report.reinit)},
             {"first_frame", report.first_frame},
         }},
        {"rail",
         {
             {"verdict", railVerdictName(report.rail)},
             {"control_mv", {report.control_mv[0], report.control_mv[1]}},
             {"end_mv", {report.end_mv[0], report.end_mv[1]}},
             {"off_ms", report.off_ms},
             {"rise_us", report.rise_us},
         }},
        {"pid_before", report.pid_before},
        {"pid_after", report.pid_after},
        {"first_frame_ms", report.first_frame_ms},
        {"duration_ms", report.duration_ms},
        // bytes left on the camera task
        {"stack_free_min", report.stack_free_min},
    };
    if (report.failed_step)
    {
        result["failed_step"] = report.failed_step;
    }
    if (!report.fall.empty() || !report.rise.empty())
    {
        // [t_us, pad A mV, pad B mV]; t from CE low (fall) and from CE release (rise)
        auto fall = nlohmann::json::array();
        for (const auto& point : report.fall)
        {
            fall.push_back(toJson(point));
        }
        auto rise = nlohmann::json::array();
        for (const auto& point : report.rise)
        {
            rise.push_back(toJson(point));
        }
        result["trace"] = {{"fall", fall}, {"rise", rise}};
    }
    return result;
}

CommandResult getCameraStatusCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    const auto cameraManager = registry->resolve<CameraManager>(DependencyType::camera_manager);
    if (!cameraManager)
    {
        return CommandResult::getErrorResult("Camera manager unavailable");
    }

    const CameraStatus status = cameraManager->getStatus();
    auto result = nlohmann::json{
        {"state", cameraRunStateName(status.state)},
        {"init", esp_err_to_name(status.init_result)},
        {"pid", status.pid},
        {"reset_reason", resetReasonName(status.reset_reason)},
        {"uptime_s", esp_timer_get_time() / 1000000},
        {"heap_internal",
         {
             {"free", heap_caps_get_free_size(MALLOC_CAP_INTERNAL)},
             {"largest_block", heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)},
         }},
    };

#if CONFIG_CAMERA_POWER_CONTROL
    const CamLines& lines = cameraManager->lines();
    const LineProbe& probe = lines.lastProbe();
    result["lines"] = {
        {"presence", linePresenceName(probe.presence)},
        {"probe_mv",
         {
             {"reset_pullup", probe.reset_pullup_mv},
             {"reset_pulldown", probe.reset_pulldown_mv},
             {"ce", probe.ce_mv},
         }},
        {"power", lines.powerHeldOff() ? "held_off" : "released"},
        {"reset", lines.resetHeld() ? "held" : "released"},
    };
#endif

#if CONFIG_CAMERA_RECOVERY_ENABLE
    const RecoveryStats stats = cameraManager->recoveryStats();
    nlohmann::json by_trigger = nlohmann::json::object();
    for (int i = 0; i < RecoveryStats::kTriggers; ++i)
    {
        by_trigger[recoveryTriggerName(static_cast<RecoveryTrigger>(i))] = counterJson(stats.by_trigger[i]);
    }
    by_trigger.erase("bench");
    nlohmann::json by_level = nlohmann::json::object();
    for (int i = 0; i < RecoveryStats::kLevels; ++i)
    {
        by_level[recoveryLevelName(static_cast<RecoveryLevel>(i))] = counterJson(stats.by_level[i]);
    }
    nlohmann::json rail = nlohmann::json::object();
    for (int i = 0; i < RecoveryStats::kVerdicts; ++i)
    {
        rail[railVerdictName(static_cast<RailVerdict>(i))] = stats.rail[i];
    }
    nlohmann::json refused = nlohmann::json::object();
    for (int i = 0; i < static_cast<int>(RecoveryRefusal::Count); ++i)
    {
        refused[recoveryRefusalName(static_cast<RecoveryRefusal>(i))] = stats.refused[i];
    }
    // newest first
    nlohmann::json last = nlohmann::json::array();
    for (int n = 0; n < stats.last_count; ++n)
    {
        const RecoveryEntry& e = stats.last[(stats.last_next + RecoveryStats::kLast - 1 - n) % RecoveryStats::kLast];
        // null while frames are still being watched, or when the next restart came first
        nlohmann::json held = nullptr;
        if (e.held >= 0)
        {
            held = e.held == 1;
        }
        last.push_back({
            {"uptime_s", e.uptime_s},
            {"trigger", recoveryTriggerName(e.trigger)},
            {"level", recoveryLevelName(e.level)},
            {"result", e.failed_step ? e.failed_step : "ok"},
            {"held", held},
            {"rail", railVerdictName(e.rail)},
            {"off_ms", e.off_ms},
            {"first_frame_ms", e.first_frame_ms},
            {"duration_ms", e.duration_ms},
        });
    }
#if CONFIG_CAMERA_AUTO_RECOVERY
    constexpr bool automatic = true;
#else
    constexpr bool automatic = false;
#endif
    result["recovery"] = {
        {"automatic", automatic},
        {"strongest_level", recoveryLevelName(cameraManager->strongestLevel())},
        {"suspended", stats.suspended},
        // seconds of quiet time left; the suspension lifts at the next automatic trigger after it
        {"resume_in_s", stats.suspended ? nlohmann::json(stats.resume_in_s) : nlohmann::json(nullptr)},
        {"unheld_in_row", stats.unheld_in_row},
        {"unheld_limit", stats.unheld_limit},
        {"held", stats.held},
        {"not_held", stats.not_held},
        {"suspensions", stats.suspensions},
        {"resumes", stats.resumes},
        {"by_trigger", by_trigger},
        {"by_level", by_level},
        {"rail", rail},
        {"refused", refused},
        {"frames_missing", status.frames_missing},
        {"restarted_by_recovery", stats.restarted_by_recovery},
        {"last", last},
    };
#if CONFIG_CAMERA_RECOVERY_ESP_RESTART
    result["recovery"]["esp_restart_armed"] = stats.esp_restart_armed;
#endif
    static constexpr const char* kReclaimNames[] = {"none", "returned", "streaming", "no_frame"};
    const CameraGateState gate = cameraGateState();
    result["gate"] = {
        {"open", gate.open},
        {"in_driver", gate.in_driver},
        {"frames_out", gate.frames_out},
        {"last_reclaim", kReclaimNames[static_cast<int>(gate.last_reclaim)]},
        {"drain_timeouts", gate.drain_timeouts},
        {"taken_back", gate.taken_back},
        {"at_timeout", {{"in_driver", gate.timeout_in_driver}, {"frames_out", gate.timeout_frames_out}}},
    };

    // Since boot or the last reset_frames. held: the consumer had the frame (UVC: the USB
    // transfer); wait: it waited in the driver for the frame. Triples are min, avg, max.
    const CameraFrameStats frames = cameraFrameStats(flag(json, "reset_frames", false));
    result["frames"] = {
        {"window_ms", frames.window_ms},
        {"delivered", frames.delivered},
        {"returned", frames.returned},
        {"stale", frames.stale},
        {"bytes", {frames.bytes_min, frames.bytes_avg, frames.bytes_max}},
        {"held_us", {frames.held_us_min, frames.held_us_avg, frames.held_us_max}},
        {"wait_us", {frames.wait_us_avg, frames.wait_us_max}},
        {"interval_us_max", frames.interval_us_max},
    };

    // Camera driver, since boot. vsync counts the sensor's frames whether or not anyone
    // reads them; the others say why a frame did not reach the consumer.
    camera_driver_stats_t driver{};
    esp_camera_get_driver_stats(&driver);
    result["driver"] = {
        {"vsync", driver.vsync},       {"frames", driver.frames},       {"replaced", driver.replaced}, {"empty", driver.empty},
        {"no_soi", driver.no_soi},     {"no_eoi", driver.no_eoi},       {"fb_ovf", driver.fb_ovf},     {"no_buffer", driver.no_buffer},
        {"ev_ovf", driver.ev_ovf},     {"timeouts", driver.timeouts},
    };
#if CONFIG_CAMERA_TEST_HOOKS
    result["driver"]["vsync_pad"] = cameraVsyncPadCount();
#endif
    // Where the last panic happened, kept across restarts until power is removed.
    if (PanicInfo panic; cameraLastPanic(panic))
    {
        char address[12];
        nlohmann::json backtrace = nlohmann::json::array();
        for (int i = 0; i < panic.depth; ++i)
        {
            snprintf(address, sizeof(address), "0x%08lx", static_cast<unsigned long>(panic.backtrace[i]));
            backtrace.push_back(address);
        }
        snprintf(address, sizeof(address), "0x%08lx", static_cast<unsigned long>(panic.vaddr));
        result["last_panic"] = {{"reason", panic.reason}, {"task", panic.task},   {"core", panic.core},           {"cause", panic.cause},
                                {"vaddr", address},       {"backtrace", backtrace}, {"boots_ago", panic.boots_ago}};
    }
#if CONFIG_GENERAL_INCLUDE_UVC_MODE
    // USB bus events since boot. A suspend while the device is in use is worth a look.
    uint32_t suspends = 0;
    uint32_t resumes = 0;
    uvc_usb_event_counts(&suspends, &resumes);
    result["usb"] = {{"suspends", suspends}, {"resumes", resumes}};
#endif

    // End of a test run: one WARN line, which the log manager's normal flush stores in the
    // persistent log. No flash write of its own.
    if (flag(json, "persist", false))
    {
        uint32_t attempts = 0;
        uint32_t successes = 0;
        for (const auto& counter : stats.by_trigger)
        {
            attempts += counter.attempts;
            successes += counter.successes;
        }
        char suspended_now[40] = "no";
        if (stats.suspended)
        {
            snprintf(suspended_now, sizeof(suspended_now), "yes, resumes in %lu s", static_cast<unsigned long>(stats.resume_in_s));
        }
        ESP_LOGW("[CAMERA_RECOVERY]",
                 "Summary: %lu/%lu ok (command %lu/%lu, frame_timeout %lu/%lu, boot_failure %lu/%lu), held %lu not_held %lu, rail collapsed %lu "
                 "partial %lu not_collapsed %lu inconclusive %lu, suspensions %lu resumes %lu, suspended now %s, refused cooldown %lu "
                 "suspended %lu busy %lu, frames missing %lu, reset %s%s",
                 static_cast<unsigned long>(successes), static_cast<unsigned long>(attempts),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::Command)].successes),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::Command)].attempts),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::FrameTimeout)].successes),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::FrameTimeout)].attempts),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::BootFailure)].successes),
                 static_cast<unsigned long>(stats.by_trigger[static_cast<int>(RecoveryTrigger::BootFailure)].attempts),
                 static_cast<unsigned long>(stats.held), static_cast<unsigned long>(stats.not_held),
                 static_cast<unsigned long>(stats.rail[static_cast<int>(RailVerdict::Collapsed)]),
                 static_cast<unsigned long>(stats.rail[static_cast<int>(RailVerdict::Partial)]),
                 static_cast<unsigned long>(stats.rail[static_cast<int>(RailVerdict::NotCollapsed)]),
                 static_cast<unsigned long>(stats.rail[static_cast<int>(RailVerdict::Inconclusive)]), static_cast<unsigned long>(stats.suspensions),
                 static_cast<unsigned long>(stats.resumes), suspended_now,
                 static_cast<unsigned long>(stats.refused[static_cast<int>(RecoveryRefusal::Cooldown)]),
                 static_cast<unsigned long>(stats.refused[static_cast<int>(RecoveryRefusal::Suspended)]),
                 static_cast<unsigned long>(stats.refused[static_cast<int>(RecoveryRefusal::Busy)]),
                 static_cast<unsigned long>(status.frames_missing), resetReasonName(status.reset_reason),
                 stats.restarted_by_recovery ? " (by recovery)" : "");
        result["persisted"] = true;
    }
#else
    (void)json;
#endif

    return CommandResult::getSuccessResult(result);
}

CommandResult getCameraClockCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    const auto cameraManager = registry->resolve<CameraManager>(DependencyType::camera_manager);
    if (!cameraManager)
    {
        return CommandResult::getErrorResult("Camera manager unavailable");
    }

    const CameraClock clock = cameraManager->clock();
    auto result = nlohmann::json{
        {"clock",
         {
             {"boot_hz", clock.boot_hz},
             {"requested_hz", clock.requested_hz},
             {"actual_hz", clock.actual_hz},
             {"source", clock.source},
             {"source_hz", clock.source_hz},
             {"divider", clock.div_num},
             {"div_b", clock.div_b},
             {"div_a", clock.div_a},
             {"pad_driven", clock.pad_driven},
             {"pad_drive", clock.pad_drive},
         }},
    };

#if CONFIG_CAMERA_TEST_HOOKS
    // {"trace": "start"} counts the edges on the XCLK pad for the next 2.5 s; a later call
    // returns what was counted as [from_ms, to_ms, kHz min, kHz max, divider].
    if (json.is_object() && json.contains("trace") && json["trace"] == "start")
    {
        result["trace"] = cameraClockTraceStart() ? "started" : "unavailable";
    }
    else
    {
        auto trace = nlohmann::json::array();
        for (const ClockTraceSegment& segment : cameraClockTrace())
        {
            trace.push_back({segment.from_ms, segment.to_ms, segment.khz_min, segment.khz_max, segment.divider});
        }
        result["trace"] = trace;
    }
#endif

    // The sensor part reads over SCCB while the stream runs; {"sensor": false} skips it.
    if (flag(json, "sensor", true))
    {
        const SensorClock sensor = cameraManager->sensorClock();
        if (sensor.failed)
        {
            result["sensor"] = {{"pid", sensor.pid}, {"error", sensor.failed}};
        }
        else
        {
            auto regs = nlohmann::json::array();
            for (int i = 0; i < sensor.reg_count; ++i)
            {
                regs.push_back(sensor.regs[i]);
            }
            // regs: OV3660 0x303a..0x303d, 0x3824, 0x460c; OV2640 CLKRC, R_DVP_SP
            result["sensor"] = {
                {"pid", sensor.pid},           {"regs", regs},
                {"vco_hz", sensor.vco_hz},     {"sysclk_hz", sensor.sysclk_hz},
                {"pclk_hz", sensor.pclk_hz},   {"hts", sensor.hts},
                {"vts", sensor.vts},           {"frame_period_us", sensor.frame_period_us},
            };
        }
    }
    return CommandResult::getSuccessResult(result);
}

#if CONFIG_CAMERA_POWER_CONTROL
namespace
{
constexpr int64_t kMaxOffMs = 30000;  // long enough to read 1V5_Cx with a DMM
}  // namespace

CommandResult cameraPowerCycleCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    // A running stream holds frames and the sensor pointer. The bench cycle is meant for
    // setup mode or after a failed camera boot, where nothing consumes frames.
    if (getUsbHandoverDone())
    {
        return CommandResult::getErrorResult({{"error", "busy"}, {"reason", "UVC streaming is running, switch to setup mode"}});
    }
#if CONFIG_GENERAL_ENABLE_WIRELESS
    if (const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
        projectConfig && projectConfig->getDeviceMode() == StreamingMode::WIFI)
    {
        return CommandResult::getErrorResult({{"error", "busy"}, {"reason", "WiFi streaming mode, switch to setup mode"}});
    }
#endif

    CycleRequest request{};
    request.level = RecoveryLevel::PowerCycle;
    if (json.contains("off_ms"))
    {
        if (!json["off_ms"].is_number_integer() || json["off_ms"].get<int64_t>() < 1 || json["off_ms"].get<int64_t>() > kMaxOffMs)
        {
            return CommandResult::getErrorResult("off_ms must be an integer from 1 to 30000");
        }
        request.off_ms = static_cast<uint32_t>(json["off_ms"].get<int64_t>());
    }
    for (const auto* key : {"trace", "force"})
    {
        if (json.contains(key) && !json[key].is_boolean())
        {
            return CommandResult::getErrorResult(std::string(key) + " must be a boolean");
        }
    }
    request.trace = json.value("trace", false);
    request.force = json.value("force", false);

    const auto cameraManager = registry->resolve<CameraManager>(DependencyType::camera_manager);
    if (!cameraManager)
    {
        return CommandResult::getErrorResult("Camera manager unavailable");
    }
    // Strict: without force nothing is touched on a board the probe did not confirm.
    if (!cameraManager->lines().available() && !request.force)
    {
        return CommandResult::getErrorResult(
            {{"error", "not_supported"}, {"lines", linePresenceName(cameraManager->lines().lastProbe().presence)}});
    }

    CycleReport report{};
    if (!cameraManager->runCycleBlocking(request, RecoveryTrigger::Bench, report))
    {
        return CommandResult::getErrorResult({{"error", "busy"}, {"reason", "another camera restart is running"}});
    }

    auto result = cycleReportJson(report);
    result["result"] = report.failed_step ? "failed" : "power_cycled";
    result["forced"] = request.force;
    result["camera_state"] = cameraRunStateName(cameraManager->getStatus().state);
    return report.failed_step ? CommandResult::getErrorResult(result) : CommandResult::getSuccessResult(result);
}
#endif
