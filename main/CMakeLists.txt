idf_component_register(
    SRCS
        "main.c"
        "i2c/bridge_i2c.c"
        "usb/bridge_usb.c"
        "usb/usb_descriptors.c"
        "usb/usb_reboot.c"
        "usb/usb_wcid.c"
    # Headers are included path-qualified ("usb/usb_wcid.h"), so the component
    # root is the only include dir needed.
    INCLUDE_DIRS "."
    PRIV_REQUIRES driver
)
