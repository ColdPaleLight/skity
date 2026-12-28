# Copyright 2021 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

# Only included on explicit opt-in. Keep the C headers and static libraries on
# one revision, including the non-CMake mobile distributions.
include(FetchContent)

function(skity_fetch_dawn)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  set(rev 5f44e9a4bbf8a56a2829486be47347f532fe0df6)
  set(base "https://github.com/google/dawn/releases/download/v20261223.164059")
  if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    FetchContent_Declare(skity_dawn_headers
      URL "${base}/dawn-headers-${rev}.tar.gz"
      URL_HASH SHA256=f3680ce240772fee1fc4bfbde5e4b1a960663f1b3b9a022d600c0cd230995025
      TLS_VERIFY ON)
    if(ANDROID)
      set(archive "dawn-android-${rev}")
      set(hash f95665585811d3d9fc72b3a89cdd7d9e76d911de953f687d298a736dc052c241)
      set(slice "${CMAKE_ANDROID_ARCH_ABI}")
      set(deps android log dl)
    else()
      set(archive "dawn-apple-${rev}.xcframework")
      set(hash 4495c00d320fa7f416c87c4bb1eae7bd046892ad981daf6ddd3485223ec89357)
      if(CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
        set(slice ios-arm64_x86_64-simulator)
      else()
        set(slice ios-arm64)
      endif()
      set(deps "-framework CoreFoundation" "-framework Foundation"
               "-framework IOSurface" "-framework QuartzCore" "-framework Metal"
               "-framework UIKit")
    endif()
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    set(arch "${CMAKE_OSX_ARCHITECTURES}")
    if(NOT arch)
      set(arch "${CMAKE_SYSTEM_PROCESSOR}")
    endif()
    if(arch STREQUAL "arm64")
      set(archive "Dawn-${rev}-macos-latest-Release")
      set(hash 984be03516fc108935e657d6dbdf998e9183c2317ebc526a50df4afd0c33dfb2)
    elseif(arch STREQUAL "x86_64")
      set(archive "Dawn-${rev}-macos-15-intel-Release")
      set(hash 1776a39fbd7c749cbd7bef695f1d8488d62eccc60904876cc6b9dc1919387ca3)
    endif()
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
    set(archive "Dawn-${rev}-ubuntu-latest-Release")
    set(hash 494fb97a073638089a12a6b0f0e5597023386c07781cd78b900cf196a8f24ce5)
  elseif(WIN32 AND CMAKE_SYSTEM_PROCESSOR MATCHES "AMD64|x86_64" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
    set(archive "Dawn-${rev}-windows-latest-Release")
    set(hash 04a2b688d6a519cb5933f2b701697d2219d5230c32b1bc33da9662c753dd9b21)
  endif()
  if(NOT archive)
    message(FATAL_ERROR "No pinned Dawn SDK for this target. Set SKITY_DAWN_FETCH=OFF and supply Dawn_DIR.")
  endif()

  FetchContent_Declare(skity_dawn_sdk
    URL "${base}/${archive}.tar.gz" URL_HASH SHA256=${hash} TLS_VERIFY ON)
  FetchContent_MakeAvailable(skity_dawn_sdk)
  if(ANDROID OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    FetchContent_MakeAvailable(skity_dawn_headers)
    set(lib "${skity_dawn_sdk_SOURCE_DIR}/${slice}/libwebgpu_dawn.a")
    if(NOT EXISTS "${lib}")
      message(FATAL_ERROR "Missing Dawn library for ${slice} at ${lib}")
    endif()
    set(SKITY_DAWN_HEADERS "${skity_dawn_headers_SOURCE_DIR}/include" PARENT_SCOPE)
    add_library(dawn::webgpu_dawn STATIC IMPORTED)
    set_target_properties(dawn::webgpu_dawn PROPERTIES
      IMPORTED_LOCATION "${lib}"
      INTERFACE_INCLUDE_DIRECTORIES "${skity_dawn_headers_SOURCE_DIR}/include"
      INTERFACE_LINK_LIBRARIES "${deps};Threads::Threads")
  else()
    set(SKITY_DAWN_HEADERS "${skity_dawn_sdk_SOURCE_DIR}/include" PARENT_SCOPE)
    set(Dawn_DIR "${skity_dawn_sdk_SOURCE_DIR}/lib/cmake/Dawn")
    find_package(Dawn CONFIG REQUIRED NO_DEFAULT_PATH)
  endif()
endfunction()
