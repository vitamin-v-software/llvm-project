##===----------------------------------------------------------------------===##
#
# Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
# See https://llvm.org/LICENSE.txt for license information.
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
#
##===----------------------------------------------------------------------===##
#
# Build a plugin for a EPI accelerator if available.
#
##===----------------------------------------------------------------------===##
set(LIBOMPTARGET_BUILD_EPI_NG_PLUGIN TRUE CACHE BOOL
  "Whether to build EPI_NG plugin")
if (NOT LIBOMPTARGET_BUILD_EPI_NG_PLUGIN)
  libomptarget_say("Not building EPI_NG offloading plugin: LIBOMPTARGET_BUILD_EPI_NG_PLUGIN is false")
  return()
endif()


if (NOT(CMAKE_SYSTEM_PROCESSOR MATCHES "(x86_64)|(aarch64)$" AND CMAKE_SYSTEM_NAME MATCHES "Linux"))
  libomptarget_say("Not building EPI offloading plugin: only support EPI in Linux x86_64 or aarch64 hosts.")
  return()
endif()

find_package(Protobuf REQUIRED)

libomptarget_say("Building EPI-NG offloading plugin.")

add_subdirectory(shared)

add_target_library(omptarget.rtl.epi_ng EPI-NG)


target_sources(omptarget.rtl.epi_ng
  PRIVATE
  client/rtl.cpp
  client/EPINGKernelTy.cpp
  client/EPINGDeviceTy.cpp
  client/EPINGGlobalHandlerTy.cpp
  client/EPINGPluginTy.cpp
  client/Generic.cpp
)


target_link_libraries (omptarget.rtl.epi_ng LINK_PUBLIC epi_ng-shared protobuf::libprotobuf FFI::ffi)
target_include_directories(omptarget.rtl.epi_ng
  PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/utils
  ${Protobuf_INCLUDE_DIRS}
  ${CMAKE_CURRENT_BINARY_DIR}/shared
)

# Install plugin under the lib destination folder.
install(TARGETS omptarget.rtl.epi_ng LIBRARY DESTINATION "${OPENMP_INSTALL_LIBDIR}")
