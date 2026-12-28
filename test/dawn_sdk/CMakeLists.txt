# Copyright 2021 The Lynx Authors. All rights reserved.
# Licensed under the Apache License Version 2.0 that can be found in the
# LICENSE file in the root directory of this source tree.

cmake_minimum_required(VERSION 3.15)
project(DawnSDKConsumer LANGUAGES C CXX)

find_package(skity CONFIG REQUIRED NO_DEFAULT_PATH NO_CMAKE_FIND_ROOT_PATH)
if(CMAKE_CROSSCOMPILING AND NOT CMAKE_OSX_SYSROOT MATCHES "[Ss]imulator")
  add_library(dawn_consumer SHARED consumer.c)
  if(ANDROID)
    target_link_options(dawn_consumer PRIVATE -Wl,--no-undefined)
    target_link_libraries(dawn_consumer PRIVATE android)
  endif()
else()
  add_executable(dawn_consumer consumer.c)
endif()
if(APPLE OR ANDROID)
  target_sources(dawn_consumer PRIVATE presenter.c)
endif()
if(APPLE)
  enable_language(OBJC)
  target_sources(dawn_consumer PRIVATE presenter.m)
  target_link_libraries(dawn_consumer PRIVATE "-framework QuartzCore" "-framework Foundation")
endif()
target_link_libraries(dawn_consumer PRIVATE skity::capi)
set_target_properties(dawn_consumer PROPERTIES LINKER_LANGUAGE CXX)

file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/consumer-$<CONFIG>.txt"
     CONTENT "$<TARGET_FILE:dawn_consumer>\n$<TARGET_PROPERTY:dawn_consumer,TYPE>\n")
