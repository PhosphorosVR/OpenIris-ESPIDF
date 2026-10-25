#ifndef COMMANDMANAGER_HPP
#define COMMANDMANAGER_HPP

#include <CameraManager.hpp>
#include <ProjectConfig.hpp>
#include <functional>
#include <memory>
#include <nlohmann-json.hpp>
#include <optional>
#include <string>
#include <unordered_map>
#include "CommandResult.hpp"
#include "CommandSchema.hpp"
#include "DependencyRegistry.hpp"
#include "commands/camera_commands.hpp"
#include "commands/config_commands.hpp"
#include "commands/device_commands.hpp"
#include "commands/mdns_commands.hpp"
#include "commands/scan_commands.hpp"
#include "commands/simple_commands.hpp"
#include "commands/wifi_commands.hpp"
#if CONFIG_CAMERA_STATUS
#include "commands/camera_power_commands.hpp"
#endif
#if CONFIG_CAMERA_RECOVERY_ENABLE
#include "commands/camera_recovery_commands.hpp"
#endif

enum class CommandType
{
    None,
    PING,
    PAUSE,
    SET_WIFI,
    UPDATE_OTA_CREDENTIALS,
    UPDATE_WIFI,
    DELETE_NETWORK,
    UPDATE_AP_WIFI,
    SET_MDNS,
    GET_MDNS_NAME,
    UPDATE_CAMERA,
    SAVE_CONFIG,
    GET_CONFIG,
    RESET_CONFIG,
    RESTART_DEVICE,
    SCAN_NETWORKS,
    START_STREAMING,
    GET_WIFI_STATUS,
    CONNECT_WIFI,
    SWITCH_MODE,
    GET_DEVICE_MODE,
    SET_LED_DUTY_CYCLE,
    GET_LED_DUTY_CYCLE,
    SET_FAN_DUTY_CYCLE,
    GET_FAN_DUTY_CYCLE,
    GET_BOARD_REVISION,
    SET_BOARD_REVISION,
    SET_FAN_TUNING,
    SET_FAN_RAW_DUTY,
    GET_SERIAL,
    GET_LED_CURRENT,
    GET_BATTERY_STATUS,
    GET_WHO_AM_I,
    SET_DEBUG_LOG_ENABLED,
    GET_DEBUG_LOG_ENABLED,
    GET_LOGS,
    GET_PERSISTENT_LOGS,
    CLEAR_PERSISTENT_LOGS,
    // Feature commands only at the end, so no other value shifts.
#if CONFIG_CAMERA_STATUS
    GET_CAMERA_STATUS,
#endif
#if CONFIG_CAMERA_POWER_CONTROL
    CAMERA_POWER_CYCLE,
#endif
#if CONFIG_CAMERA_RECOVERY_ENABLE
    RECOVER_CAMERA,
#endif
#if CONFIG_CAMERA_TEST_HOOKS
    CAMERA_TEST_FAULT,
#endif
#if CONFIG_CAMERA_STATUS
    GET_CAMERA_CLOCK,
#endif
#if CONFIG_GENERAL_SETUP_MODE_ONCE
    SWITCH_MODE_ONCE,
#endif
};

class CommandManager
{
    std::shared_ptr<DependencyRegistry> registry;

   public:
    explicit CommandManager(const std::shared_ptr<DependencyRegistry>& DependencyRegistry) : registry(DependencyRegistry) {};
    std::function<CommandResult()> createCommand(const CommandType type, const nlohmann::json& json) const;

    CommandManagerResponse executeFromJson(std::string_view json) const;
    CommandManagerResponse executeFromType(CommandType type, std::string_view json) const;
};

#endif