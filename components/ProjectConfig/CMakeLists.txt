set(project_config_srcs "ProjectConfig/ProjectConfig.cpp")
if(CONFIG_GENERAL_SETUP_MODE_ONCE)
  list(APPEND project_config_srcs "ProjectConfig/SetupOnce.cpp")
endif()

idf_component_register(
  SRCS ${project_config_srcs}
  INCLUDE_DIRS
    "ProjectConfig"
  REQUIRES Preferences Helpers
)
