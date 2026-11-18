set(FONT_SRCS "fonts/font_time_132.c" "fonts/font_big_52.c" "fonts/font_ui_24.c"
              "fonts/font_ui_19.c" "fonts/font_ui_18.c" "fonts/font_ui_16.c"
              "fonts/font_msg_22.c" "fonts/font_msg_36.c" "fonts/font_msg_36b.c" "fonts/font_msg_28.c" "fonts/font_msg_26.c" "fonts/font_msg_30.c" "fonts/font_p2_40.c" "fonts/font_p2_32.c" "fonts/font_p2_30.c" "fonts/font_p2_22cn.c" "fonts/font_p2_22u.c" "fonts/font_p2_18u.c" "fonts/font_p2_16u.c" "fonts/font_p2_26.c" "fonts/font_p3_68.c" "fonts/font_p3_44.c" "fonts/font_p3_32cn.c" "fonts/font_p3_24cn.c" "fonts/font_p4_92.c" "fonts/font_p4_40.c" "fonts/font_p4_34.c" "fonts/font_p4_32.c" "fonts/font_p4_26.c" "fonts/font_p4_20.c"
              "fonts/font_bc_230.c" "fonts/font_bc_colon.c" "fonts/font_bc_46.c" "fonts/font_bc_70.c" "fonts/font_bc_36.c" "fonts/font_bc_22.c" "fonts/font_bc_20.c" "fonts/font_bc_54.c")

idf_component_register(SRCS "main.cpp" "panel_lcd.cpp" "web_admin.cpp" "app_time.cpp" "storage.cpp"
                            "time_page.cpp" "lvgl_glue.cpp" "meas.cpp" "proto.cpp" "cards.cpp" "fan.cpp" "big_clock.cpp" "page2.cpp" "page3.cpp" "page4.cpp" "photo_page.cpp" "custom_cfg.cpp" "custom_page.cpp" "boot_splash.cpp" "weather.cpp" "p2_assets.c" ${FONT_SRCS}
                       INCLUDE_DIRS "."
                       EMBED_TXTFILES "www/index.html" "www/index.html.gz"
                       PRIV_REQUIRES esp_wifi esp_http_server nvs_flash esp_netif esp_event lwip
                                     spi_flash esp_partition
                                     esp_driver_gpio esp_driver_ledc esp_timer esp_mm esp_lcd esp_http_client esp-tls mbedtls
                                     lvgl esp_lvgl_port fatfs wear_levelling vfs)

