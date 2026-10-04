#include "camera_recovery_commands.hpp"
#include <cstring>
#include "camera_power_commands.hpp"
#if CONFIG_CAMERA_TEST_HOOKS
#include <LEDManager.hpp>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb_dcd_guard.h"
#include "usb_device_uvc.h"
#endif

CommandResult recoverCameraCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (json.contains("level") && !json["level"].is_string())
    {
        return CommandResult::getErrorResult("level must be auto, reinit, reset or power_cycle");
    }
    const std::string requested = json.value("level", std::string("auto"));
    bool level_auto = false;
    RecoveryLevel level = RecoveryLevel::Reinit;
    if (requested == "auto")
    {
        level_auto = true;
    }
    else if (requested == "reinit")
    {
        level = RecoveryLevel::Reinit;
    }
    else if (requested == "reset")
    {
        level = RecoveryLevel::HwReset;
    }
    else if (requested == "power_cycle")
    {
        level = RecoveryLevel::PowerCycle;
    }
    else
    {
        return CommandResult::getErrorResult("level must be auto, reinit, reset or power_cycle");
    }

    const auto cameraManager = registry->resolve<CameraManager>(DependencyType::camera_manager);
    if (!cameraManager)
    {
        return CommandResult::getErrorResult("Camera manager unavailable");
    }

    CycleReport report{};
    if (!cameraManager->recover(level_auto, level, report))
    {
        return CommandResult::getErrorResult({{"error", "busy"}, {"reason", "another camera restart is running"}});
    }

    // Refused before anything was touched: cooldown, or a level this board does not have.
    const char* failed = report.failed_step;
    if (failed && (std::strcmp(failed, "cooldown") == 0 || std::strcmp(failed, "not_supported") == 0))
    {
        return CommandResult::getErrorResult({{"error", failed}, {"requested", requested}});
    }

    auto result = cycleReportJson(report);
    result["result"] = failed ? "failed" : "recovered";
    result["trigger"] = "command";
    result["requested"] = requested;
    result["performed"] = recoveryLevelName(report.level);
    result["degraded"] = level_auto && report.level != RecoveryLevel::PowerCycle;
    result["camera_state"] = cameraRunStateName(cameraManager->getStatus().state);
    return failed ? CommandResult::getErrorResult(result) : CommandResult::getSuccessResult(result);
}

#if CONFIG_CAMERA_TEST_HOOKS
CommandResult cameraTestFaultCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("kind") || !json["kind"].is_string())
    {
        return CommandResult::getErrorResult("kind must be hold_reset or sensor_standby");
    }
    const auto cameraManager = registry->resolve<CameraManager>(DependencyType::camera_manager);
    if (!cameraManager)
    {
        return CommandResult::getErrorResult("Camera manager unavailable");
    }
    const std::string kind = json["kind"].get<std::string>();
    if (kind == "usb_state")
    {
        // Also as WARN lines: they reach the persistent log when the serial replies are dead.
        nlohmann::json lines = nlohmann::json::array();
        char line[160];
        for (int part = 0; uvc_usb_state(part, line, sizeof(line)); ++part)
        {
            ESP_LOGW("[USB_STATE]", "%s", line);
            lines.push_back(line);
        }
        return CommandResult::getSuccessResult({{"usb", lines}});
    }
    if (kind == "usb_suspend")
    {
        // The suspend event alone, as after 3 ms of bus silence. {"watch": false} leaves out the remedy.
        const bool watch = !json.contains("watch") || !json["watch"].is_boolean() || json["watch"].get<bool>();
        uvc_usb_fake_suspend(watch);
        return CommandResult::getSuccessResult({{"fault", kind}, {"watch", watch}});
    }
    if (kind == "usb_sof_watch")
    {
        uvc_usb_watch_for_sof();
        return CommandResult::getSuccessResult({{"fault", kind}});
    }
    if (kind == "stack")
    {
        // The least free stack a task has had since boot, in bytes. Names are cut to 15 characters.
        if (!json.contains("task") || !json["task"].is_string() || json["task"].get<std::string>().size() >= configMAX_TASK_NAME_LEN)
        {
            return CommandResult::getErrorResult("task must be a task name of at most 15 characters");
        }
        const std::string name = json["task"].get<std::string>();
        const TaskHandle_t task = xTaskGetHandle(name.c_str());
        if (!task)
        {
            return CommandResult::getErrorResult({{"error", "no_such_task"}, {"task", name}});
        }
        return CommandResult::getSuccessResult({{"task", name}, {"least_free", uxTaskGetStackHighWaterMark(task)}});
    }
    if (kind == "crash")
    {
        // A store to an unmapped address, to check that the panic record survives the restart.
        volatile uintptr_t address = 4;
        *reinterpret_cast<volatile uint32_t*>(address) = 0;
    }
    if (kind == "led_state")
    {
        const auto ledManager = registry->resolve<LEDManager>(DependencyType::led_manager);
        if (!ledManager)
        {
            return CommandResult::getErrorResult("LED manager unavailable");
        }
        return CommandResult::getSuccessResult({{"duty_raw", ledManager->externalDutyRaw()}, {"error_pattern", ledManager->inErrorPattern()}});
    }
    if (kind == "sensor_reg")
    {
        // Bench access to one sensor register; a restart of the camera undoes any write.
        if (!json.contains("reg") || !json["reg"].is_number_integer() || (json.contains("value") && !json["value"].is_number_integer()) ||
            (json.contains("mask") && !json["mask"].is_number_integer()))
        {
            return CommandResult::getErrorResult("reg, value and mask must be integers");
        }
        const int reg = json["reg"].get<int>();
        const bool write = json.contains("value");
        const int value = cameraManager->sensorRegister(reg, write, json.value("mask", 0xff), write ? json["value"].get<int>() : 0);
        if (value < 0)
        {
            return CommandResult::getErrorResult({{"error", "camera_down"}, {"reg", reg}});
        }
        return CommandResult::getSuccessResult({{"reg", reg}, {"value", value}, {"written", write}});
    }
    if (const char* error = cameraManager->injectFault(kind.c_str()))
    {
        return CommandResult::getErrorResult({{"error", error}, {"kind", kind}});
    }
    return CommandResult::getSuccessResult({{"fault", kind}});
}
#endif
