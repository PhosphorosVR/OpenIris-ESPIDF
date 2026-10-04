idf_component_register(SRCS usb_device_uvc.c usb_dcd_guard.c
                    INCLUDE_DIRS "include"
                    REQUIRES usb esp_timer)

idf_component_get_property(tusb_lib espressif__tinyusb COMPONENT_LIB)

target_include_directories(${tusb_lib} PUBLIC "${COMPONENT_DIR}/tusb")
target_sources(${tusb_lib} PUBLIC "${COMPONENT_DIR}/tusb/usb_descriptors.c")

# The dwc2 driver is a managed component: usb_dcd_guard.c wraps its interrupt entry and transfer start.
target_link_libraries(${COMPONENT_LIB} INTERFACE
    "-Wl,--wrap=dcd_int_enable" "-Wl,--wrap=dcd_int_disable"
    "-Wl,--wrap=dcd_edpt_xfer" "-Wl,--wrap=dcd_edpt_xfer_fifo")

include(package_manager)
cu_pkg_define_version(${CMAKE_CURRENT_LIST_DIR})
