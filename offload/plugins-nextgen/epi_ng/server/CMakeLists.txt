cmake_minimum_required(VERSION 3.22)

message("Building EPI-NG server")

project(epi_ng-server LANGUAGES C CXX)

list(INSERT CMAKE_MODULE_PATH 0
  "${CMAKE_CURRENT_SOURCE_DIR}/cmake/modules"
  )

find_package(FFI REQUIRED)
find_package(Protobuf REQUIRED)

add_subdirectory(../shared shared)

set(CMAKE_INCLUDE_CURRENT_DIR TRUE)

add_executable(epi-offload-server main_server.cpp protobuf_server_child.cpp)
target_include_directories(epi-offload-server PUBLIC ${Protobuf_INCLUDE_DIRS} ${FFI_INCLUDE_DIRS} ${CMAKE_CURRENT_BINARY_DIR}/shared)
target_link_libraries (epi-offload-server LINK_PUBLIC epi_ng-shared protobuf::libprotobuf FFI::ffi)

install(TARGETS epi-offload-server
        RUNTIME DESTINATION bin)
