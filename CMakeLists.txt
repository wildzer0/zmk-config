if(CONFIG_KB40H_USB_DFU_TOUCH)
  zephyr_library()
  zephyr_library_sources(src/dfu_touch.c)
endif()

if(CONFIG_ZMK_DISPLAY_STATUS_SCREEN_CUSTOM)
  target_sources(app PRIVATE src/status_screen.c)
endif()
