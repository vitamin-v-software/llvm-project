find_package(Protobuf REQUIRED)

add_library(epi_ng-shared
   childs.cpp
   networking.cpp
   signals.cpp
   messages.pb.cc
   messagesOps.cpp
   log.cpp
   types.cpp
   SocketCommunicator.cpp
   envUtils.cpp)
target_include_directories (epi_ng-shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR} ${Protobuf_INCLUDE_DIRS})

protobuf_generate_cpp(PROTO_SRCS PROTO_HDRS DESCRIPTORS PROTO_DESCS messages.proto)

