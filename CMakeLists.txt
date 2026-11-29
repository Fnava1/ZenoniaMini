cmake_minimum_required(VERSION 3.10)
project(zenonia3_miyoo C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_executable(zenonia3_wrapper
    src/main.c
    src/loader/so_loader.c
    src/loader/bionic_bridge.c
    src/apk/apk_reader.c
    src/audio/miyoo_audio.c
    src/jni/falso_jni.c
    src/gles/gles1_shim.c
    src/platform/miyoo_fb.c
    src/platform/miyoo_input.c
    src/platform/miyoo_title_ipa.c
    src/platform/miyoo_rumble.c
    src/platform/miyoo_options_ui.c
    src/platform/miyoo_menu_ux.c
)

target_include_directories(zenonia3_wrapper PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_options(zenonia3_wrapper PRIVATE
    -mcpu=cortex-a7
    -mtune=cortex-a7
    -mfpu=neon-vfpv4
    -O3
    -ftree-vectorize
)

target_link_libraries(zenonia3_wrapper PRIVATE
    SDL
    SDL_mixer
    z
    m
    dl
    pthread
)
