set(srcs "main.c"
        "gatt.c"
        "gap.c"
)

idf_component_register(SRCS "${srcs}"
                    INCLUDE_DIRS "."
                    REQUIRES bt nvs_flash)
