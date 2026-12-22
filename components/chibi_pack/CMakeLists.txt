idf_component_register(SRCS "src/unpack.cpp" "src/load.cpp" INCLUDE_DIRS "include"
                       REQUIRES esp_partition esp_timer esp_rom)
target_compile_options(${COMPONENT_LIB} PRIVATE -O3)
