set(camera_srcs "CameraManager/CameraManager.cpp")
if(CONFIG_CAMERA_STATUS)
  list(APPEND camera_srcs "CameraManager/CameraStatus.cpp" "CameraManager/CameraCycle.cpp" "CameraManager/CameraPanic.cpp")
endif()
if(CONFIG_CAMERA_POWER_CONTROL)
  list(APPEND camera_srcs "CameraManager/CamLines.cpp")
endif()
if(CONFIG_CAMERA_RAIL_SENSE)
  list(APPEND camera_srcs "CameraManager/RailSense.cpp")
endif()
if(CONFIG_CAMERA_RECOVERY_ENABLE)
  list(APPEND camera_srcs "CameraManager/CameraGate.cpp" "CameraManager/CameraRecovery.cpp")
endif()
if(CONFIG_CAMERA_TEST_HOOKS)
  list(APPEND camera_srcs "CameraManager/CameraClockTrace.cpp")
endif()

idf_component_register(SRCS ${camera_srcs}
  INCLUDE_DIRS "CameraManager"
  REQUIRES esp32-camera StateManager ProjectConfig driver esp_driver_ledc esp_psram
)

# REQUIRES cannot follow Kconfig (see FanManager/CMakeLists.txt), and a new REQUIRES
# edge reorders the link of every board. An optional requirement is only a link
# dependency added in the full pass, so boards without the feature stay untouched.
if(CONFIG_CAMERA_STATUS)
  idf_component_optional_requires(PRIVATE esp_timer)
  # CameraPanic.cpp records a panic before the IDF handler runs.
  target_link_libraries(${COMPONENT_LIB} INTERFACE "-Wl,--wrap=esp_panic_handler")
endif()
if(CONFIG_CAMERA_POWER_CONTROL)
  idf_component_optional_requires(PRIVATE Monitoring)
endif()
if(CONFIG_CAMERA_RAIL_SENSE)
  idf_component_optional_requires(PRIVATE esp_adc)
endif()
if(CONFIG_CAMERA_TEST_HOOKS)
  idf_component_optional_requires(PRIVATE esp_driver_pcnt)
endif()
