
#include "messagesOps.h"
#include "messages.pb.h"
#include "types.h"

Command createEmptyCommand(uint32_t command) {
  Command cmd;
  cmd.set_command(command);
  cmd.set_payload("");

  return cmd;
}

Command createDeviceInit(int32_t DeviceId, int32_t NumDevices) {
  CommandDeviceInit cmdDeviceInit;
  cmdDeviceInit.set_device_id(DeviceId);
  cmdDeviceInit.set_num_devices(NumDevices);

  Command cmd;
  cmd.set_command(Commands::DEVICE_INIT);
  cmd.set_payload(serialize(cmdDeviceInit));

  return cmd;
}

Command createGetGlobalMetadata(std::string globalName) {
  BinaryEntry entry;
  entry.set_name(globalName);

  Command cmd;
  cmd.set_command(Commands::GET_GLOBAL_METADATA);
  cmd.set_payload(serialize(entry));

  return cmd;
}

Command createIsDataExchangeable(int32_t SrcDeviceId, int32_t DstDeviceId) {
  CommandIsDataExchangeable cmdIsDataExchangeable;
  cmdIsDataExchangeable.set_source_device_id(SrcDeviceId);
  cmdIsDataExchangeable.set_dest_device_id(DstDeviceId);

  Command cmd;
  cmd.set_command(Commands::IS_DATA_EXCHANGEABLE);
  cmd.set_payload(serialize(cmdIsDataExchangeable));

  return cmd;
}

Command createIsImageCompatible(const char *arch) {
  Command cmd;
  cmd.set_command(Commands::IS_IMAGE_COMPATIBLE);
  cmd.set_payload(std::string(arch));

  return cmd;
}

Command createWithSize(uint32_t command, uint64_t size) {
  Size value;
  value.set_size(size);

  Command cmd;  
  cmd.set_command(Commands::SET_HEAP_SIZE);
  cmd.set_payload(serialize(value));

  return cmd;
}

void createBinaryEntry(BinaryEntry * obj, uint64_t addr, const char *name, uint64_t size, int32_t flags, int32_t data) {
  obj->set_addr(addr);
  obj->set_name(std::string(name));
  obj->set_size(size);
  obj->set_flags(flags);
  obj->set_data(data);
}

void createInfoEntry(InfoEntry *obj, std::string key, std::string value, std::string units) {
  obj->set_key(key);
  obj->set_value(value);
  obj->set_units(units);
}
