#ifndef MESSAGES_OPS_H
#define MESSAGES_OPS_H

#include <string>
#include <cstdint>
#include "messages.pb.h"

template<typename T>
std::string serialize(const T& message){
  std::string s;
  message.SerializeToString(&s);
  return s;
}

Command createEmptyCommand(uint32_t command);
Command createDeviceInit(int32_t deviceId, int32_t numDevices);
Command createGetGlobalMetadata(std::string globalName);
Command createIsDataExchangeable(int32_t SrcDeviceId, int32_t DstDeviceId);
Command createIsImageCompatible(const char *arch);
Command createWithSize(uint32_t command, uint64_t size);
void createBinaryEntry(BinaryEntry *obj, uint64_t addr, const char *name, uint64_t size, int32_t flags, int32_t data);
void createInfoEntry(InfoEntry *obj, std::string key, std::string value, std::string units); 



#endif // MESSAGES_OPS_H
