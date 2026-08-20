# FindSkia.cmake - 从 opt 目录使用已构建的 Skia（GN 构建产物）
# 使用前需在 opt/skia 下通过 gn gen && ninja 构建出 out/Release-<arch>

set(SKIA_OPT_DIR "${CMAKE_SOURCE_DIR}/opt" CACHE PATH "Third-party (opt) root")
set(SKIA_ROOT "${SKIA_OPT_DIR}/skia" CACHE PATH "Skia source root")

if(CMAKE_BUILD_TYPE)
    string(TOUPPER "${CMAKE_BUILD_TYPE}" _cmake_build_type_upper)
else()
    set(_cmake_build_type_upper "RELEASE")
endif()

if(_cmake_build_type_upper STREQUAL "DEBUG")
    set(_skia_cfg "Debug")
else()
    set(_skia_cfg "Release")
endif()

# 检测架构以选择 out 目录（可覆盖）
if(CMAKE_OSX_ARCHITECTURES)
    list(GET CMAKE_OSX_ARCHITECTURES 0 _arch)
    string(TOLOWER "${_arch}" _arch_lower)
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "arm64|aarch64")
    set(_arch_lower "arm64")
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|amd64")
    set(_arch_lower "x64")
else()
    set(_arch_lower "x64")
endif()

set(SKIA_TARGET "${CMAKE_SYSTEM_NAME}")

if(SKIA_TARGET MATCHES "Darwin")
    set(_skia_out_name "${_skia_cfg}-macos-${_arch_lower}")
elseif(SKIA_TARGET MATCHES "OHOS")
    set(_skia_out_name "${_skia_cfg}-ohos-${_arch_lower}")
elseif(SKIA_TARGET MATCHES "Linux")
    set(_skia_out_name "${_skia_cfg}-linux-${_arch_lower}")
endif()

set(SKIA_BUILD_OUT "${SKIA_ROOT}/out/${_skia_out_name}")

message(STATUS "[FindSkia] target=${SKIA_TARGET}, arch=${_arch_lower}")
message(STATUS "[FindSkia] CMAKE_BUILD_TYPE='${CMAKE_BUILD_TYPE}', resolved_skia_cfg='${_skia_cfg}'")
message(STATUS "[FindSkia] SKIA_ROOT='${SKIA_ROOT}'")
message(STATUS "[FindSkia] SKIA_BUILD_OUT='${SKIA_BUILD_OUT}'")

if(NOT EXISTS "${SKIA_BUILD_OUT}/libskia.a")
    message(FATAL_ERROR
        "Skia not found at ${SKIA_BUILD_OUT}. "
        "Expected ${_skia_cfg} output for current build type. "
        "For OHOS arm64 examples: out/Debug-ohos-arm64 (Debug) or out/Release-ohos-arm64 (Release).")
endif()

# Skia 内部用 "include/core/xxx.h"，需要根目录在 include 路径；
# 对外再暴露 include/ 子目录，这样我们可用简洁的 core/xxx.h、encode/xxx.h
set(SKIA_INCLUDE_DIR "${SKIA_ROOT}")
set(SKIA_INCLUDE_DIR_PUBLIC "${SKIA_ROOT}/include")
set(SKIA_LIBRARY_DIR "${SKIA_BUILD_OUT}")

# 依赖库（不含 libskia.a，避免与 IMPORTED_LOCATION 重复链接）
set(SKIA_DEPS
    ${SKIA_LIBRARY_DIR}/libbentleyottmann.a
    ${SKIA_LIBRARY_DIR}/libexpat.a
    ${SKIA_LIBRARY_DIR}/libfreetype2.a
    ${SKIA_LIBRARY_DIR}/libharfbuzz.a
    ${SKIA_LIBRARY_DIR}/libicu.a
    ${SKIA_LIBRARY_DIR}/libjsonreader.a
    ${SKIA_LIBRARY_DIR}/libpng.a
    ${SKIA_LIBRARY_DIR}/libskcms.a
    ${SKIA_LIBRARY_DIR}/libwuffs.a
)
# 仅链接存在的依赖
set(SKIA_DEPS_RESOLVED)
foreach(LIB ${SKIA_DEPS})
    if(EXISTS "${LIB}")
        list(APPEND SKIA_DEPS_RESOLVED "${LIB}")
    else()
        message(STATUS "[FindSkia] optional dep missing: ${LIB}")
    endif()
endforeach()

# libskia.a 里常已编入 skparagraph 的 .o，但会引用未编进同包的符号：
# SkUnicodes::ICU::Make、SkUnicode::*、SkShapers::HB::* 等在独立静态库中（GN m132 OHOS 产物）。
# 必须在 libskia.a 之后把这些库也链上，否则 ld.lld 报 undefined symbol。
set(SKIA_MODULE_LIBS
    ${SKIA_LIBRARY_DIR}/libskshaper.a
    ${SKIA_LIBRARY_DIR}/libskunicode_icu.a
    ${SKIA_LIBRARY_DIR}/libskunicode_core.a
)
set(SKIA_MODULE_LIBS_RESOLVED)
foreach(LIB ${SKIA_MODULE_LIBS})
    if(EXISTS "${LIB}")
        list(APPEND SKIA_MODULE_LIBS_RESOLVED "${LIB}")
    else()
        message(STATUS "[FindSkia] optional module missing: ${LIB}")
    endif()
endforeach()

if(APPLE)
    find_library(COREFOUNDATION_LIB CoreFoundation REQUIRED)
    find_library(COREGRAPHICS_LIB CoreGraphics REQUIRED)
    find_library(CORETEXT_LIB CoreText REQUIRED)
    find_library(IMAGEIO_LIB ImageIO REQUIRED)
    find_library(METAL_LIB Metal REQUIRED)
    find_library(QUARTZCORE_LIB QuartzCore REQUIRED)
    find_library(APPSERVICES_LIB ApplicationServices REQUIRED)  # CoreText 字体等
    set(SKIA_SYSTEM_LIBS
        ${COREFOUNDATION_LIB}
        ${COREGRAPHICS_LIB}
        ${CORETEXT_LIB}
        ${IMAGEIO_LIB}
        ${METAL_LIB}
        ${QUARTZCORE_LIB}
        ${APPSERVICES_LIB}
    )
elseif(UNIX)
    set(SKIA_SYSTEM_LIBS pthread)
endif()

add_library(skia STATIC IMPORTED GLOBAL)
set_target_properties(skia PROPERTIES
    IMPORTED_LOCATION "${SKIA_LIBRARY_DIR}/libskia.a"
    INTERFACE_INCLUDE_DIRECTORIES "${SKIA_INCLUDE_DIR};${SKIA_INCLUDE_DIR_PUBLIC}"
    INTERFACE_LINK_LIBRARIES "${SKIA_DEPS_RESOLVED};${SKIA_MODULE_LIBS_RESOLVED};${SKIA_SYSTEM_LIBS};z"
)

message(STATUS "[FindSkia] Skia root: ${SKIA_ROOT}")
message(STATUS "[FindSkia] Skia out: ${SKIA_BUILD_OUT}")
message(STATUS "[FindSkia] imported lib: ${SKIA_LIBRARY_DIR}/libskia.a")
