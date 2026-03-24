# the minimum version of CMake.
cmake_minimum_required(VERSION 3.5.0)
project(skm LANGUAGES CXX)

# Skia 头文件依赖 C++17（std::optional、std::is_*_v、CTAD 等），OHOS 工具链需指定
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(NATIVERENDER_ROOT_PATH ${CMAKE_CURRENT_SOURCE_DIR})

list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/cmake)
include(FindSkia)

if(DEFINED PACKAGE_FIND_FILE)
    include(${PACKAGE_FIND_FILE})
endif()

include_directories(${NATIVERENDER_ROOT_PATH}
                    ${NATIVERENDER_ROOT_PATH}/include)

set(ENTRY_SOURCES napi_init.cpp)
if(CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    list(APPEND ENTRY_SOURCES skia_gl_renderer.cpp skm_font_resources.cpp)
    add_compile_definitions(__OHOS__=1)
endif()

add_library(entry SHARED ${ENTRY_SOURCES})
target_link_libraries(entry PUBLIC libace_napi.z.so skia)
# OHOS: EGL/GLES 用于 Skia GPU 渲染；ace_ndk.z 提供 OH_NativeXComponent_*；hilog_ndk.z 用于 HiLog
if(CMAKE_SYSTEM_NAME STREQUAL "OHOS")
    target_link_libraries(entry PUBLIC EGL GLESv2 ace_ndk.z hilog_ndk.z rawfile.z)
endif()
