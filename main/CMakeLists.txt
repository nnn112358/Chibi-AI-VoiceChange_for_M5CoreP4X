idf_component_register(
    SRCS "main.cpp" "app_state.cpp" "board_memory.cpp" "models.cpp" "audio.cpp" "pcm.cpp" "talk.cpp"
         "ui.cpp" "logbuf.cpp" "ethernet.cpp" "http_server.cpp" "wav.cpp"
    INCLUDE_DIRS "."
    EMBED_TXTFILES "index.html"
    REQUIRES chibi_asr chibi m5unified esp_timer esp_psram esp_app_format driver esp_eth esp_netif esp_event esp_http_server
)
