#include "device_commands.hpp"
#include <cstdio>
#include "LEDManager.hpp"
#include "MonitoringManager.hpp"
#ifdef CONFIG_FAN_PWM_ENABLE
#include "FanManager.hpp"
#endif
#include "esp_mac.h"

#if CONFIG_DEBUG_LOG_ENABLE
#include "LogManager.hpp"
#endif

CommandResult setDeviceModeCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("mode") || !json["mode"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing or unsupported mode");
    }

    const auto mode = json["mode"].get<int>();
    if (mode < 0 || mode > 2)
    {
        return CommandResult::getErrorResult("Invalid payload - unsupported mode");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setDeviceMode(static_cast<StreamingMode>(mode));

    return CommandResult::getSuccessResult("Device mode set");
}

CommandResult updateOTACredentialsCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto oldDeviceConfig = projectConfig->getDeviceConfig();
    auto OTALogin = oldDeviceConfig.OTALogin;
    auto OTAPassword = oldDeviceConfig.OTAPassword;
    auto OTAPort = oldDeviceConfig.OTAPort;

    if (json.contains("login") && json["login"].is_string())
    {
        if (const auto newLogin = json["login"].get<std::string>(); strcmp(newLogin.c_str(), "") != 0)
        {
            OTALogin = newLogin;
        }
    }

    if (json.contains("password") && json["password"].is_string())
    {
        OTAPassword = json["password"].get<std::string>();
    }

    if (json.contains("port") && json["port"].is_number_integer())
    {
        if (const auto newPort = json["port"].get<int>(); newPort >= 82)
        {
            OTAPort = newPort;
        }
    }

    projectConfig->setOTAConfig(OTALogin, OTAPassword, OTAPort);
    return CommandResult::getSuccessResult("OTA Config set");
}

CommandResult updateLEDDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("dutyCycle") || !json["dutyCycle"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing dutyCycle");
    }

    const auto dutyCycle = json["dutyCycle"].get<int>();

    if (dutyCycle < 0 || dutyCycle > 100)
    {
        return CommandResult::getErrorResult("Invalid payload - unsupported dutyCycle");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setLEDDUtyCycleConfig(dutyCycle);

    // Try to apply the change live via LEDManager if available
    auto ledMgr = registry->resolve<LEDManager>(DependencyType::led_manager);
    if (ledMgr)
    {
        ledMgr->setExternalLEDDutyCycle(static_cast<uint8_t>(dutyCycle));
    }

    return CommandResult::getSuccessResult("LED duty cycle set");
}

CommandResult updateFanDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    if (!json.contains("dutyCycle") || !json["dutyCycle"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing dutyCycle");
    }

    const auto dutyCycle = json["dutyCycle"].get<int>();

    auto fanMgr = registry->resolve<FanManager>(DependencyType::fan_manager);
    if (!fanMgr)
    {
        return CommandResult::getErrorResult("Fan manager unavailable");
    }

    // The FanManager owns the permitted range because the lower bound depends on
    // the fan drive characteristic it detected. Rejecting rather than clamping is
    // the behaviour callers have always seen and stays that way.
    if (!fanMgr->isPercentAllowed(dutyCycle))
    {
        return CommandResult::getErrorResult("Invalid payload - dutyCycle outside allowed range");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setFanDutyCycleConfig(dutyCycle);

    fanMgr->setFanDutyCycle(static_cast<uint8_t>(dutyCycle));

    return CommandResult::getSuccessResult("Fan duty cycle set");
#else
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult restartDeviceCommand()
{
    OpenIrisTasks::ScheduleRestart(2000);
    return CommandResult::getSuccessResult("Device restarted");
}

CommandResult getLEDDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto deviceCfg = projectConfig->getDeviceConfig();
    int duty = deviceCfg.led_external_pwm_duty_cycle;
    const auto json = nlohmann::json{{"led_external_pwm_duty_cycle", duty}};
    return CommandResult::getSuccessResult(json);
}

CommandResult getFanDutyCycleCommand(std::shared_ptr<DependencyRegistry> registry)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto deviceCfg = projectConfig->getDeviceConfig();
    int duty = deviceCfg.fan_pwm_duty_cycle;

    // fan_pwm_duty_cycle keeps its name and meaning; everything else is added so
    // a UI can bound its slider and grey out "off" where the hardware has none.
    auto json = nlohmann::json{{"fan_pwm_duty_cycle", duty}};
    if (auto fanMgr = registry->resolve<FanManager>(DependencyType::fan_manager))
    {
        const FanStatus status = fanMgr->status();
        json["min_percent"] = status.min_percent;
        json["max_percent"] = status.max_percent;
        json["can_turn_off"] = status.can_turn_off;
        json["revision"] = status.revision;
        json["fallback_active"] = status.fallback_active;
    }
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult getBoardRevisionCommand(std::shared_ptr<DependencyRegistry> registry)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    auto fanMgr = registry->resolve<FanManager>(DependencyType::fan_manager);
    if (!fanMgr)
    {
        return CommandResult::getErrorResult("Fan manager unavailable");
    }

    const FanStatus status = fanMgr->status();
    const auto json = nlohmann::json{
        {"revision", status.revision},
        {"source", status.revision_source},
        {"curve", status.curve},
        {"fallback_active", status.fallback_active},
        {"sample_a_mv", status.sample_a_mv},
        {"sample_b_mv", status.sample_b_mv},
    };
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult setBoardRevisionCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    if (!json.contains("revision") || !json["revision"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing revision");
    }

    const auto revision = json["revision"].get<int>();
    if (revision != 0 && revision != 45 && revision != 50)
    {
        return CommandResult::getErrorResult("Invalid payload - revision must be 0 (measure), 45 or 50");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setBoardRevisionOverride(revision);

    return CommandResult::getSuccessResult("Board revision override stored, restart to apply");
#else
    (void)json;
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult setFanTuningCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    const auto deviceCfg = projectConfig->getDeviceConfig();

    // Every field is optional; -1 puts one back on its built-in default.
    auto pick = [&json](const char* key, int fallback) {
        if (json.contains(key) && json[key].is_number_integer())
        {
            return json[key].get<int>();
        }
        return fallback;
    };

    projectConfig->setFanTuningConfig(pick("min_percent", deviceCfg.fan_min_percent), pick("kickstart_percent", deviceCfg.fan_kickstart_percent),
                                      pick("kickstart_ms", deviceCfg.fan_kickstart_ms));

    return CommandResult::getSuccessResult("Fan tuning stored, restart to apply the kickstart values");
#else
    (void)json;
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult setFanRawDutyCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
#ifdef CONFIG_FAN_PWM_ENABLE
    if (!json.contains("raw") || !json["raw"].is_number_integer())
    {
        return CommandResult::getErrorResult("Invalid payload - missing raw");
    }

    auto fanMgr = registry->resolve<FanManager>(DependencyType::fan_manager);
    if (!fanMgr)
    {
        return CommandResult::getErrorResult("Fan manager unavailable");
    }

    const auto raw = json["raw"].get<int>();
    const auto maxRaw = static_cast<int>(fanMgr->maxRawDuty());
    if (raw < 0 || raw > maxRaw)
    {
        return CommandResult::getErrorResult("Invalid payload - raw outside 0..max_raw");
    }

    if (!fanMgr->setRawDuty(static_cast<uint32_t>(raw)))
    {
        return CommandResult::getErrorResult("Fan PWM not initialized");
    }

    const auto result = nlohmann::json{{"raw", raw}, {"max_raw", maxRaw}};
    return CommandResult::getSuccessResult(result);
#else
    (void)json;
    return CommandResult::getErrorResult("Fan PWM disabled in config");
#endif
}

CommandResult startStreamingCommand()
{
    // since we're trying to kill the serial handler
    // from *inside* the serial handler, we'd deadlock.
    // we can just pass nullptr to the vtaskdelete(),
    // but then we won't get any response, so we schedule a timer instead
    esp_timer_create_args_t args{.callback = activateStreaming,
                                 .arg = nullptr,
                                 .dispatch_method = ESP_TIMER_TASK,
                                 .name = "activateStreaming",
                                 .skip_unhandled_events = false};

    esp_timer_handle_t activateStreamingTimer;
    esp_timer_create(&args, &activateStreamingTimer);
    // 150 ms, so the response is out before the serial task is torn down; esp_timer counts in microseconds
    esp_timer_start_once(activateStreamingTimer, 150ULL * 1000ULL);
    // streamServer.startStreamServer();
    return CommandResult::getSuccessResult("Streaming starting");
}

CommandResult switchModeCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("mode") || !json["mode"].is_string())
    {
        return CommandResult::getErrorResult("Invalid payload - missing mode");
    }

    auto modeStr = json["mode"].get<std::string>();
    StreamingMode newMode;

    ESP_LOGI("[DEVICE_COMMANDS]", "Switch mode command received with mode: %s", modeStr.c_str());

    if (modeStr == "uvc")
    {
        newMode = StreamingMode::UVC;
    }
    else if (modeStr == "wifi")
    {
        newMode = StreamingMode::WIFI;
    }
    else if (modeStr == "setup" || modeStr == "auto")
    {
        newMode = StreamingMode::SETUP;
    }
    else
    {
        return CommandResult::getErrorResult("Invalid mode - use 'uvc', 'wifi', or 'auto'");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    ESP_LOGI("[DEVICE_COMMANDS]", "Setting device mode to: %d", (int)newMode);
    projectConfig->setDeviceMode(newMode);

    return CommandResult::getSuccessResult("Device mode switched, restart to apply");
}

#if CONFIG_GENERAL_SETUP_MODE_ONCE
CommandResult switchModeOnceCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
    if (!json.contains("mode") || !json["mode"].is_string())
    {
        return CommandResult::getErrorResult("Invalid payload - missing mode");
    }

    // Setup is the only mode a device should fall out of by itself.
    if (json["mode"].get<std::string>() != "setup")
    {
        return CommandResult::getErrorResult("Invalid mode - only 'setup' can be set until power-off");
    }

    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    projectConfig->setSetupOnce();

    return CommandResult::getSuccessResult("Setup mode set until power-off, restart to apply");
}
#endif

CommandResult getDeviceModeCommand(std::shared_ptr<DependencyRegistry> registry)
{
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
#if CONFIG_GENERAL_SETUP_MODE_ONCE
    // "mode" and "value" stay the stored mode, "once" is added while setup mode overrides it.
    StreamingMode currentMode = projectConfig->getDeviceModeConfig().mode;
#else
    StreamingMode currentMode = projectConfig->getDeviceMode();
#endif

    const char* modeStr = "unknown";
    switch (currentMode)
    {
    case StreamingMode::UVC:
        modeStr = "UVC";
        break;
    case StreamingMode::WIFI:
        modeStr = "WiFi";
        break;
    case StreamingMode::SETUP:
        modeStr = "Setup";
        break;
    }

    const auto json = nlohmann::json{
        {"mode", modeStr},
        {"value", static_cast<int>(currentMode)},
    };
#if CONFIG_GENERAL_SETUP_MODE_ONCE
    if (projectConfig->isSetupOnce())
    {
        auto withOnce = json;
        withOnce["once"] = "setup";
        return CommandResult::getSuccessResult(withOnce);
    }
#endif
    return CommandResult::getSuccessResult(json);
}

CommandResult getSerialNumberCommand(std::shared_ptr<DependencyRegistry> /*registry*/)
{
    // Read MAC for STA interface
    uint8_t mac[6] = {0};
    esp_read_mac(mac, ESP_MAC_WIFI_STA);

    char serial_no_sep[13];
    // Serial without separators (12 hex chars)
    std::snprintf(serial_no_sep, sizeof(serial_no_sep), "%02X%02X%02X%02X%02X%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    char mac_colon[18];
    // MAC with colons
    std::snprintf(mac_colon, sizeof(mac_colon), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    const auto json = nlohmann::json{
        {"serial", serial_no_sep},
        {"mac", mac_colon},
    };
    return CommandResult::getSuccessResult(json);
}

CommandResult getLEDCurrentCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_MONITORING_LED_CURRENT
    auto mon = registry->resolve<MonitoringManager>(DependencyType::monitoring_manager);
    if (!mon)
    {
        return CommandResult::getErrorResult("MonitoringManager unavailable");
    }
    float ma = mon->getCurrentMilliAmps();
    const auto json = nlohmann::json{{"led_current_ma", std::format("{:.3f}", static_cast<double>(ma))}};
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Monitoring disabled");
#endif
}

CommandResult getBatteryStatusCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_MONITORING_BATTERY_ENABLE
    auto mon = registry->resolve<MonitoringManager>(DependencyType::monitoring_manager);
    if (!mon)
    {
        return CommandResult::getErrorResult("MonitoringManager unavailable");
    }

    const auto status = mon->getBatteryStatus();
    if (!status.valid)
    {
        return CommandResult::getErrorResult("Battery voltage unavailable");
    }

    const auto json = nlohmann::json{
        {"voltage_mv", std::format("{:.2f}", static_cast<double>(status.voltage_mv))},
        {"percentage", std::format("{:.1f}", static_cast<double>(status.percentage))},
    };
    return CommandResult::getSuccessResult(json);
#else
    return CommandResult::getErrorResult("Battery monitor disabled");
#endif
}

CommandResult getInfoCommand(std::shared_ptr<DependencyRegistry> /*registry*/)
{
    const char* who = CONFIG_GENERAL_BOARD;
    const char* ver = CONFIG_GENERAL_VERSION;
    // Ensure non-null strings
    if (!who)
        who = "";
    if (!ver)
        ver = "";

    const auto json = nlohmann::json{
        {"who_am_i", who},
        {"version", ver},
    };
    return CommandResult::getSuccessResult(json);
}

CommandResult setDebugLogEnabledCommand(std::shared_ptr<DependencyRegistry> registry, const nlohmann::json& json)
{
#if CONFIG_DEBUG_LOG_ENABLE
    if (!json.contains("enabled") || !json["enabled"].is_boolean())
    {
        return CommandResult::getErrorResult("Invalid payload - missing enabled flag");
    }

    const bool enabled = json["enabled"].get<bool>();
    const auto projectConfig = registry->resolve<ProjectConfig>(DependencyType::project_config);
    auto lm = registry->resolve<LogManager>(DependencyType::log_manager);
    if (!lm)
    {
        return CommandResult::getErrorResult("LogManager unavailable");
    }

    projectConfig->setDebugLogEnabledConfig(enabled);
    lm->setEnabled(enabled);

    return CommandResult::getSuccessResult(nlohmann::json{{"enabled", enabled}});
#else
    (void)registry;
    (void)json;
    return CommandResult::getErrorResult("Debug logging disabled in firmware");
#endif
}

CommandResult getDebugLogEnabledCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_DEBUG_LOG_ENABLE
    auto lm = registry->resolve<LogManager>(DependencyType::log_manager);
    if (!lm)
    {
        return CommandResult::getErrorResult("LogManager unavailable");
    }

    return CommandResult::getSuccessResult(nlohmann::json{{"enabled", lm->isEnabled()}});
#else
    (void)registry;
    return CommandResult::getErrorResult("Debug logging disabled in firmware");
#endif
}

CommandResult getLogsCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_DEBUG_LOG_ENABLE
    auto lm = registry->resolve<LogManager>(DependencyType::log_manager);
    if (!lm)
    {
        return CommandResult::getErrorResult("LogManager unavailable");
    }

    auto entries = lm->getRecentLogs();

    // Limit to newest 20 entries to keep CDC response small
    const size_t max_entries = 20;
    size_t start = entries.size() > max_entries ? entries.size() - max_entries : 0;

    nlohmann::json logs = nlohmann::json::array();
    for (size_t i = start; i < entries.size(); i++)
    {
        const auto& e = entries[i];
        // Truncate message to 120 chars to limit response size
        char msg[121];
        strncpy(msg, e.message, 120);
        msg[120] = '\0';
        logs.push_back({
            {"t", e.timestamp_ms},
            {"l", e.level == ESP_LOG_ERROR ? "E" : "W"},
            {"m", msg},
        });
    }

    return CommandResult::getSuccessResult(nlohmann::json{{"enabled", lm->isEnabled()}, {"count", (int)entries.size()}, {"logs", logs}});
#else
    (void)registry;
    return CommandResult::getErrorResult("Debug logging disabled");
#endif
}

CommandResult getPersistentLogsCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_DEBUG_LOG_ENABLE
    auto lm = registry->resolve<LogManager>(DependencyType::log_manager);
    if (!lm)
    {
        return CommandResult::getErrorResult("LogManager unavailable");
    }

    std::string logs = lm->getPersistentLogs();
    // Truncate to 3KB to stay within CDC transfer limits
    if (logs.size() > 3072)
    {
        logs = logs.substr(logs.size() - 3072);
        logs = "[truncated]\n" + logs;
    }
    return CommandResult::getSuccessResult(nlohmann::json{{"enabled", lm->isEnabled()}, {"logs", logs}});
#else
    (void)registry;
    return CommandResult::getErrorResult("Debug logging disabled");
#endif
}

CommandResult clearPersistentLogsCommand(std::shared_ptr<DependencyRegistry> registry)
{
#if CONFIG_DEBUG_LOG_ENABLE
    auto lm = registry->resolve<LogManager>(DependencyType::log_manager);
    if (!lm)
    {
        return CommandResult::getErrorResult("LogManager unavailable");
    }

    const bool cleared = lm->clearPersistentLogs();
    if (!cleared)
    {
        return CommandResult::getErrorResult("Failed to clear persistent logs");
    }

    return CommandResult::getSuccessResult(nlohmann::json{{"enabled", lm->isEnabled()}, {"cleared", true}});
#else
    (void)registry;
    return CommandResult::getErrorResult("Debug logging disabled");
#endif
}
