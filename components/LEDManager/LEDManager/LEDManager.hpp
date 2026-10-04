#pragma once
#ifndef _LEDMANAGER_HPP_
#define _LEDMANAGER_HPP_

#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#ifdef CONFIG_LED_EXTERNAL_CONTROL
#include "driver/ledc.h"
#endif

#include <esp_log.h>
#include <ProjectConfig.hpp>
#include <StateManager.hpp>
#include <algorithm>
#include <cstdint>
#include <helpers.hpp>
#include <unordered_map>
#include <vector>

// it kinda looks like different boards have these states swapped
#define LED_OFF 1
#define LED_ON 0

struct BlinkPatterns_t
{
    int state;
    int delayTime;
};

struct LEDStage
{
    bool isError;
    bool isRepeatable;
    std::vector<BlinkPatterns_t> patterns;
};

typedef std::unordered_map<LEDStates_e, LEDStage> ledStateMap_t;

class LEDManager
{
   public:
    LEDManager(gpio_num_t blink_led_pin, gpio_num_t illumninator_led_pin, QueueHandle_t ledStateQueue, std::shared_ptr<ProjectConfig> deviceConfig);

    void setup();
    void handleLED();
    size_t getTimeToDelayFor() const
    {
        return timeToDelayFor;
    }

    // Apply new external LED PWM duty cycle immediately (0-100)
    void setExternalLEDDutyCycle(uint8_t dutyPercent);
    uint8_t getExternalLEDDutyCycle() const
    {
        return deviceConfig ? deviceConfig->getDeviceConfig().led_external_pwm_duty_cycle : 0;
    }
#if CONFIG_CAMERA_RECOVERY_ENABLE
    // Looks for the recovery at every step of the camera error pattern, not only at its end.
    void pollCameraRecovery();
#endif
#if CONFIG_CAMERA_TEST_HOOKS
    // Bench: what the illuminator output carries right now (raw duty) and whether an error pattern runs.
    uint32_t externalDutyRaw() const;
    bool inErrorPattern() const;
#endif

   private:
    void toggleLED(bool state) const;
    // An error pattern is final. With camera recovery, a recovered camera ends the camera error pattern.
#if CONFIG_CAMERA_RECOVERY_ENABLE
    bool keepsErrorState(LEDStates_e newState);
#else
    bool keepsErrorState(LEDStates_e) { return ledStateMap[this->currentState].isError; }
#endif
    void displayCurrentPattern();
    void updateState(LEDStates_e newState);

    gpio_num_t blink_led_pin;
    gpio_num_t illumninator_led_pin;
    QueueHandle_t ledStateQueue;

    static ledStateMap_t ledStateMap;

    LEDStates_e buffer;
    LEDStates_e currentState;
    std::shared_ptr<ProjectConfig> deviceConfig;

    size_t currentPatternIndex = 0;
    size_t timeToDelayFor = 100;
    bool finishedPattern = false;

#if defined(CONFIG_LED_EXTERNAL_CONTROL) && defined(CONFIG_LED_EXTERNAL_AS_DEBUG)
    bool hasStoredExternalDuty = false;
    uint32_t storedExternalDuty = 0;  // raw 0-255
#endif
};

void HandleLEDDisplayTask(void* pvParameter);
#endif