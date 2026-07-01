set(srcs
    "app_network.c"
    "web_prov.c"
    "esp_network_prov.c"
)

idf_component_register(
    SRCS ${srcs}
    INCLUDE_DIRS "include"
    PRIV_REQUIRES
        network_provisioning
        qrcode
        esp_wifi
        esp_event
        esp_netif
        esp_http_server
        nvs_flash
        protocomm
)