# CMakeLists.txt — сборка нативного движка через Android NDK (стандартный путь).
# Для офлайн-сборки в песочнице используется tools/build_apk.sh (clang из NDK-пребилтов).
cmake_minimum_required(VERSION 3.18)
project(nativecorex86 C)

set(NCX_SRC
    nx_common.c
    nx_diag.c
    nx_cpu.c
    nx_lowmem.c
    nx_render.c
    nx_img.c
    nx_iso.c
    nx_squash.c
    nx_ext4.c
    nx_qcow.c
    nx_qmp.c
    nx_exec.c
    nx_container.c
    nx_vm.c
    nx_engine.c
    nx_jni.c
    nx_x86dec.c
    nx_arm64enc.c
    nx_arm32enc.c
    nx_aot.c
    nx_hooks.c
    nx_gles.c
    third_party/miniz/miniz.c
    third_party/miniz/miniz_tdef.c
    third_party/miniz/miniz_tinfl.c
    third_party/miniz/miniz_zip.c
)

add_library(nativecore SHARED ${NCX_SRC})

target_include_directories(nativecore PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})

# liblog — только на Android; на хост-тестах подменяется заглушкой
if(ANDROID)
    target_link_libraries(nativecore log)
else()
    target_link_libraries(nativecore pthread)
endif()

target_compile_options(nativecore PRIVATE -O2 -fvisibility=hidden -Wall -Wno-unused-function)
target_compile_definitions(nativecore PRIVATE _GNU_SOURCE=1)
