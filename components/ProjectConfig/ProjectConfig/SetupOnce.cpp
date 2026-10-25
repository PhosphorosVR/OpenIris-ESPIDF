// Only built with CONFIG_GENERAL_SETUP_MODE_ONCE (see CMakeLists.txt).
// Setup mode for one power session: switch_mode_once sets it, getDeviceMode() answers
// SETUP while it holds, the stored mode is not touched (docs/SETUP_MODUS_AUF_ZEIT.md).
#include "ProjectConfig.hpp"

#include "esp_attr.h"
#include "esp_rom_sys.h"
#include "esp_system.h"
#include "soc/reset_reasons.h"

static auto SETUP_ONCE_TAG = "[SETUP_ONCE]";

namespace
{
constexpr uint32_t kSetupOnce = 0x53544f31;  // "STO1"
// Survives every reset but power-on and needs no flash write.
RTC_NOINIT_ATTR uint32_t s_setup_once;

// Runs with the global constructors, a second ahead of load(). A start that is neither
// a software reset nor a reset through USB drops the marker right here, so a power-on
// cannot be hidden by a USB reset that follows before load() has looked.
__attribute__((constructor)) void dropAfterOtherReset()
{
    switch (esp_rom_get_reset_reason(0))
    {
        case RESET_REASON_CORE_SW:
        case RESET_REASON_CPU0_SW:
        case RESET_REASON_CORE_USB_UART:
        case RESET_REASON_CORE_USB_JTAG:
            break;
        default:
            s_setup_once = 0;
    }
}
}  // namespace

void ProjectConfig::loadSetupOnce()
{
    if (s_setup_once != kSetupOnce)
    {
        return;
    }
    // Kept across the restarts an update goes through: restart_device, and the reset the
    // USB-Serial/JTAG sends when a program opens the port. Any other start ends it, so a
    // device never stays in setup mode once its power was off. A panic, a watchdog and a
    // brownout handled in software are software resets to the chip; this tells them apart.
    const esp_reset_reason_t reason = esp_reset_reason();
    if (reason == ESP_RST_SW || reason == ESP_RST_USB)
    {
        ESP_LOGI(SETUP_ONCE_TAG, "Setup mode until power-off holds, stored mode %d stays", static_cast<int>(this->config.device_mode.mode));
        return;
    }
    s_setup_once = 0;
    ESP_LOGI(SETUP_ONCE_TAG, "Setup mode until power-off ended by this start (reset reason %d)", static_cast<int>(reason));
}

void ProjectConfig::setSetupOnce()
{
    s_setup_once = kSetupOnce;
    ESP_LOGI(SETUP_ONCE_TAG, "Setup mode until power-off set, stored mode %d stays", static_cast<int>(this->config.device_mode.mode));
}

void ProjectConfig::clearSetupOnce()
{
    if (s_setup_once == kSetupOnce)
    {
        ESP_LOGI(SETUP_ONCE_TAG, "Setup mode until power-off ended");
    }
    s_setup_once = 0;
}

bool ProjectConfig::isSetupOnce() const
{
    return s_setup_once == kSetupOnce;
}
