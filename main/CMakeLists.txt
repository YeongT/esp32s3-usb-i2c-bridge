idf_component_register(
    SRCS
        "main.c"
        "i2c/bridge_i2c.c"
        "i2c/i2c_bus.c"
        "usb/bridge_usb.c"
        "usb/usb_debug.c"
        "usb/usb_descriptors.c"
        "usb/usb_reboot.c"
        "usb/usb_wcid.c"
    # Headers are included path-qualified ("usb/usb_wcid.h"), so the component
    # root is the only include dir needed.
    INCLUDE_DIRS "."
    # esp_timer: usb_reboot.c defers the download-mode reset off the EP0 callback.
    PRIV_REQUIRES driver esp_timer
)
