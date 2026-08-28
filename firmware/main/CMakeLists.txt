idf_component_register(SRCS
                       "main.c"
                       "hal_input.c"
                       "hal_display.c"
                       "hal_audio.c"
                       "game.c"
                       "ui.c"
                       "identity.c"
                       "net_prov.c"
                       "table_snap.c"
                       "table_http.c"
                       "third_party/qrcodegen/qrcodegen.c"
                       INCLUDE_DIRS "." "third_party/qrcodegen"
                       PRIV_REQUIRES driver esp_lcd esp_driver_i2s nvs_flash esp_wifi esp_event esp_netif bt
                                     esp_http_server)
