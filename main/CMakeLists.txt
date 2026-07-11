idf_component_register(
    SRCS
        "main.c"
        "bridge_i2c.c"
        "bridge_usb.c"
        "usb_descriptors.c"
    INCLUDE_DIRS "."
    PRIV_REQUIRES driver
)
