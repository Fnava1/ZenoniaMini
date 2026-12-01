cmake_minimum_required(VERSION 3.10)
project(zenonia_miyoo C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

add_library(zenonia_core OBJECT
    src/loader/so_loader.c
    src/loader/bionic_bridge.c
    src/apk/apk_reader.c
    src/jni/falso_jni.c
    src/gles/gles1_shim.c
    src/platform/miyoo_fb.c
    src/platform/miyoo_input.c
    src/platform/miyoo_rumble.c
)

target_include_directories(zenonia_core PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_compile_options(zenonia_core PUBLIC
    -mcpu=cortex-a7
    -mtune=cortex-a7
    -mfpu=neon-vfpv4
    -O3
    -ftree-vectorize
)

target_link_libraries(zenonia_core PUBLIC
    SDL
    SDL_mixer
    z
    m
    dl
    pthread
)

add_executable(zenonia3_wrapper
    src/z3/main_z3.c
    src/z3/miyoo_audio_z3.c
    src/z3/miyoo_title_ipa.c
    src/z3/miyoo_options_ui.c
    src/z3/miyoo_menu_ux.c
)
target_link_libraries(zenonia3_wrapper PRIVATE zenonia_core)

add_executable(zenonia1_wrapper
    src/z1/main_z1.c
    src/z1/miyoo_audio_z1.c
)
target_link_libraries(zenonia1_wrapper PRIVATE zenonia_core)

add_executable(zenonia2_wrapper
    src/z2/main_z2.c
    src/z2/miyoo_audio_z2.c
)
target_link_libraries(zenonia2_wrapper PRIVATE zenonia_core)
