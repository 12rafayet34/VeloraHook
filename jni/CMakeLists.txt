cmake_minimum_required(VERSION 3.22)
project(velorahook C CXX ASM)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

include(FetchContent)

FetchContent_Declare(lsplant
  GIT_REPOSITORY https://github.com/LSPosed/LSPlant.git
  GIT_TAG v5.1
  GIT_SHALLOW TRUE)
FetchContent_Declare(shadowhook
  GIT_REPOSITORY https://github.com/bytedance/android-inline-hook.git
  GIT_TAG main
  GIT_SHALLOW TRUE)

FetchContent_GetProperties(lsplant)
if(NOT lsplant_POPULATED)
  FetchContent_Populate(lsplant)
endif()
FetchContent_GetProperties(shadowhook)
if(NOT shadowhook_POPULATED)
  FetchContent_Populate(shadowhook)
endif()

# ---- LSPlant (ART hook engine) ----
set(LSPLANT_BUILD_SHARED OFF CACHE BOOL "" FORCE)
add_subdirectory(${lsplant_SOURCE_DIR}/lsplant/src/main/jni ${CMAKE_BINARY_DIR}/lsplant)
# lsplant.hpp uses std::function without including <functional>
if(TARGET lsplant_static)
  target_compile_options(lsplant_static PRIVATE -include functional -include optional -include algorithm)
endif()
if(TARGET lsplant)
  target_compile_options(lsplant PRIVATE -include functional -include optional -include algorithm)
endif()

# ---- ShadowHook + bundled xDL (inline hook + ELF symbol lookup) ----
set(SH_DIR ${shadowhook_SOURCE_DIR}/shadowhook/src/main/cpp)
if(ANDROID_ABI STREQUAL "arm64-v8a")
  set(SH_ARCH arm64)
elseif(ANDROID_ABI STREQUAL "armeabi-v7a")
  set(SH_ARCH arm)
else()
  message(FATAL_ERROR "unsupported ABI: ${ANDROID_ABI}")
endif()

file(GLOB SH_SRC
  ${SH_DIR}/*.c
  ${SH_DIR}/arch/${SH_ARCH}/*.c
  ${SH_DIR}/arch/${SH_ARCH}/*.S
  ${SH_DIR}/common/*.c
  ${SH_DIR}/third_party/*/*.c)

add_library(shadowhook_static STATIC ${SH_SRC})
target_include_directories(shadowhook_static PUBLIC
  ${SH_DIR}/include
  ${SH_DIR}/third_party/xdl)
target_include_directories(shadowhook_static PRIVATE
  ${SH_DIR}
  ${SH_DIR}/arch/${SH_ARCH}
  ${SH_DIR}/common
  ${SH_DIR}/third_party/bsd
  ${SH_DIR}/third_party/lss)
target_compile_options(shadowhook_static PRIVATE -Os -w)

# ---- the module itself ----
add_library(velorahook SHARED main.cpp)
target_include_directories(velorahook PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(velorahook PRIVATE -O2 -Wall)
target_link_libraries(velorahook PRIVATE lsplant_static shadowhook_static log)
