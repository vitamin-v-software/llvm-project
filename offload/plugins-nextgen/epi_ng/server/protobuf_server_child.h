
#ifndef PROTOBUF_SERVER_H
#define PROTOBUF_SERVER_H

#include "childs.h"
#include "messages.pb.h"
#include "networking.h"
#include <map>

class ProtobufServerProcess : public ChildProcess {
  void *dynlib;
  std::map<std::string, BinaryEntry> entryMap;
  bool logEnabled;

public:
  ProtobufServerProcess(bool logEnabled);
  ~ProtobufServerProcess();

private:
  void code(Socket socket) override;
  Response loadBinaryImpl(BinaryImpl binaryImpl);
  void free(uint64_t ptr, uint32_t kind);
  void *allocate(uint64_t size, uint32_t kind);
  Response lookupEntry(std::string entryName);
  void launchImpl(Response &response, CallData callData);
  int getTripleArch();
  int getMagicElfBits();
};

#endif
