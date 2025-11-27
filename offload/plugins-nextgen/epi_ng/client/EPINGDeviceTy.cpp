//===-RTLs/generic-64bit/src/rtl.cpp - Target RTLs Implementation - C++ -*-===//
//
// Part of the LLVM Project, under the Apache License v2.0 with LLVM Exceptions.
// See https://llvm.org/LICENSE.txt for license information.
// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
//
//===----------------------------------------------------------------------===//
//
// RTL NextGen for EPI machine
//
//===----------------------------------------------------------------------===//

#include <iostream>

#include "PluginInterface.h"

#include "EPINGDeviceTy.h"
#include "EPINGKernelTy.h"
#include "EPINGPluginTy.h"

#include "SocketCommunicator.h"
#include "log.h"
#include "messages.pb.h"
#include "messagesOps.h"
#include "types.h"

#include "Generic.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

/// Create the device with a specific id.
EPINGDeviceTy::EPINGDeviceTy(GenericPluginTy &Plugin, int32_t DeviceId,
                             int32_t NumDevices, GV &EPINGGridValues,
                             Socket *net_socket, bool logEnabled)
    : GenericDeviceTy(Plugin, DeviceId, NumDevices, EPINGGridValues),
      DeviceId(DeviceId), NumDevices(NumDevices), net_socket(net_socket),
      logEnabled(logEnabled) {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
}

EPINGDeviceTy::~EPINGDeviceTy() {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
}

GV EPINGDeviceTy::queryServerGridValues(Socket *net_socket, bool logEnabled) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::GET_GRID_VALUES),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS: {
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    GVResp gvresp;
    gvresp.ParseFromString(resp.message());
    return {(unsigned int)gvresp.slot_size(),
            (unsigned int)gvresp.warp_size(),
            (unsigned int)gvresp.max_teams(),
            (unsigned int)gvresp.simple_buffer_size(),
            (unsigned int)gvresp.max_wg_size(),
            (unsigned int)gvresp.default_wg_size()};
  }
  case Responses::Generic::ERROR:
    EPI_NG::log::logError(
        EPI_NG::log::format("            |-> ERROR: {}.", resp.message()));
    __builtin_unreachable();
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

Error EPINGDeviceTy::initImpl(GenericPluginTy &Plugin) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createDeviceInit(DeviceId, NumDevices), net_socket,
      logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

Error EPINGDeviceTy::deinitImpl() {
  return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::DEVICE_DEINIT,
                                net_socket, logEnabled);
}

/// Construct the kernel for a specific image on the device.
Expected<GenericKernelTy &>
EPINGDeviceTy::constructKernel(const char *KernelEntryName) {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  // Allocate and create the kernel.
  EPINGKernelTy *EPINGKernel = Plugin.allocate<EPINGKernelTy>();
  new (EPINGKernel) EPINGKernelTy(KernelEntryName, OMP_TGT_EXEC_MODE_GENERIC,
                                  net_socket, logEnabled);

  return *EPINGKernel;
}

/// Set the current context to this device, which is a no-op.
Error EPINGDeviceTy::setContext() {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::SET_CONTEXT,
                                net_socket, logEnabled);
}

/// Load the binary image into the device and allocate an image object.
Expected<DeviceImageTy *>
EPINGDeviceTy::loadBinaryImpl(const __tgt_device_image *TgtImage,
                              int32_t ImageId) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  DeviceImageTy *Image = Plugin.allocate<DeviceImageTy>();
  new (Image) DeviceImageTy(ImageId, *this, TgtImage);

  std::string image(reinterpret_cast<char *>(Image->getStart()),
                    Image->getSize());

  BinaryImpl binaryImpl;
  binaryImpl.set_image(image);
  for (__tgt_offload_entry *start = TgtImage->EntriesBegin;
       start < TgtImage->EntriesEnd; start++) {
    createBinaryEntry(binaryImpl.add_entries(),
                      reinterpret_cast<uint64_t>(start->addr), start->name,
                      start->size, start->flags, start->data);
  }

  Command cmd;
  cmd.set_command(Commands::LOAD_BINARY_IMPL);
  cmd.set_payload(serialize(binaryImpl));

  Response resp = genericLogAndRoundTripComm(__PRETTY_FUNCTION__, cmd,
                                             net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS: {
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Image;
  }
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Allocate memory. Use std::malloc in all cases.
void *EPINGDeviceTy::allocate(size_t Size, void *, TargetAllocTy Kind) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  int marshalledKind;

  Allocation allocation;
  allocation.set_size(Size);
  switch (Kind) {
  case TARGET_ALLOC_DEFAULT:
    marshalledKind = AllocateKind::DEFAULT;
    break;
  case TARGET_ALLOC_DEVICE:
    marshalledKind = AllocateKind::DEVICE;
    break;
  case TARGET_ALLOC_DEVICE_NON_BLOCKING:
    marshalledKind = AllocateKind::DEVICE_NON_BLOCKING;
    break;
  case TARGET_ALLOC_HOST:
    marshalledKind = AllocateKind::HOST;
    break;
  case TARGET_ALLOC_SHARED:
    marshalledKind = AllocateKind::SHARED;
    break;
  }
  allocation.set_kind(marshalledKind);

  Command cmd;
  cmd.set_command(Commands::ALLOCATE);
  cmd.set_payload(serialize(allocation));

  EPI_NG::log::logSendingRequest(logEnabled);
  std::string response;

  {
    SocketCommunicator comm(net_socket);
    comm.write(serialize(cmd));
    EPI_NG::log::logWaitingResponse(logEnabled);
    response = comm.read();
  }

  Response resp;
  resp.ParseFromString(response);
  EPI_NG::log::logMsg(
      EPI_NG::log::format("            |-> Response received: {}.",
                          resp.response()),
      logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    allocation.ParseFromString(resp.message());
    EPI_NG::log::logMsg(
        EPI_NG::log::format("            |-> Returning: 0x{}.",
                            EPI_NG::log::showHex(allocation.ptr())),
        logEnabled);
    return reinterpret_cast<void *>(allocation.ptr());
  case Responses::Generic::ERROR:
    EPI_NG::log::logError(EPI_NG::log::format(
        "            |-> Returning nullptr (Error: {}).", resp.message()));
    return nullptr;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Free the memory. Use std::free in all cases.
int EPINGDeviceTy::free(void *TgtPtr, TargetAllocTy Kind) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  Allocation allocation;
  allocation.set_kind(Kind);
  allocation.set_ptr(reinterpret_cast<uint64_t>(TgtPtr));

  Command cmd;
  cmd.set_command(Commands::FREE);
  cmd.set_payload(serialize(allocation));

  EPI_NG::log::logSendingRequest(logEnabled);
  std::string response;
  {
    SocketCommunicator comm(net_socket);
    comm.write(serialize(cmd));
    EPI_NG::log::logWaitingResponse(logEnabled);
    response = comm.read();
  }

  Response resp;
  resp.ParseFromString(response);
  EPI_NG::log::logMsg(
      EPI_NG::log::format("            |-> Response received: {}.",
                          resp.response()),
      logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: OFFLOAD_SUCCESS.",
                        logEnabled);
    return OFFLOAD_SUCCESS;
  case Responses::Generic::ERROR:
    EPI_NG::log::logError(EPI_NG::log::format(
        "            |-> Returning OFFLOAD_FAIL (Error: {}).", resp.message()));
    return OFFLOAD_FAIL;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// This plugin does nothing to lock buffers. Do not return an error, just
/// return the same pointer as the device pointer.
Expected<void *> EPINGDeviceTy::dataLockImpl(void *HstPtr, int64_t Size) {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  EPI_NG::log::logSendingRequest(logEnabled);

  Allocation allocation;
  allocation.set_ptr(reinterpret_cast<uint64_t>(HstPtr));

  Command cmd;
  cmd.set_command(Commands::DATA_LOCK_IMPL);
  cmd.set_payload(serialize(allocation));

  std::string response;
  {
    SocketCommunicator comm(net_socket);
    comm.write(serialize(cmd));
    EPI_NG::log::logWaitingResponse(logEnabled);
    response = comm.read();
  }

  Response resp;
  resp.ParseFromString(response);
  allocation.ParseFromString(resp.message());
  EPI_NG::log::logMsg(
      EPI_NG::log::format("            |-> Response received: {}.",
                          resp.response()),
      logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg(
        EPI_NG::log::format("            |-> Returning pointer 0x{}.",
                            EPI_NG::log::showHex(allocation.ptr())),
        logEnabled);
    return reinterpret_cast<void *>(allocation.ptr());
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Nothing to do when unlocking the buffer.
Error EPINGDeviceTy::dataUnlockImpl(void *HstPtr) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::DATA_UNLOCK_IMPL,
                                net_socket, logEnabled);
}

/// Indicate that the buffer is not pinned.
Expected<bool> EPINGDeviceTy::isPinnedPtrImpl(void *HstPtr, void *&BaseHstPtr,
                                              void *&BaseDevAccessiblePtr,
                                              size_t &BaseSize) const {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::IS_PINNED_PTR),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Bool::TRUE:
    EPI_NG::log::logMsg("            |-> Returning: true.", logEnabled);
    return true;
  case Responses::Bool::FALSE:
    EPI_NG::log::logMsg("            |-> Returning: false.", logEnabled);
    return false;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Submit data to the device (host to device transfer).
Error EPINGDeviceTy::dataSubmitImpl(void *TgtPtr, const void *HstPtr,
                                    int64_t Size,
                                    AsyncInfoWrapperTy &AsyncInfoWrapper) {

  std::string dataStr(reinterpret_cast<const char *>(HstPtr), Size);

  DataWithAddress data;
  data.set_address(reinterpret_cast<uint64_t>(TgtPtr));
  data.set_data(dataStr);

  Command cmd;
  cmd.set_command(Commands::DATA_SUBMIT);
  cmd.set_payload(serialize(data));

  Response resp = genericLogAndRoundTripComm(__PRETTY_FUNCTION__, cmd,
                                             net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Retrieve data from the device (device to host transfer).
Error EPINGDeviceTy::dataRetrieveImpl(void *HstPtr, const void *TgtPtr,
                                      int64_t Size,
                                      AsyncInfoWrapperTy &AsyncInfoWrapper) {

  DataWithAddress data;
  data.set_address(reinterpret_cast<uint64_t>(TgtPtr));
  data.set_size(Size);

  Command cmd;
  cmd.set_command(Commands::DATA_RETRIEVE);
  cmd.set_payload(serialize(data));

  Response resp = genericLogAndRoundTripComm(__PRETTY_FUNCTION__, cmd,
                                             net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    std::memcpy(HstPtr, resp.message().c_str(), Size);
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// Exchange data between two devices within the plugin. This function is not
/// supported in this plugin.
Error EPINGDeviceTy::dataExchangeImpl(const void *SrcPtr,
                                      GenericDeviceTy &DstGenericDevice,
                                      void *DstPtr, int64_t Size,
                                      AsyncInfoWrapperTy &AsyncInfoWrapper) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__,
                                Commands::DATA_EXCHANGE_IMPL, net_socket,
                                logEnabled);
}

/// All functions are already synchronous. No need to do anything on this
/// synchronization function.
Error EPINGDeviceTy::synchronizeImpl(__tgt_async_info &AsyncInfo) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::SYNCHRONIZE_IMPL,
                                net_socket, logEnabled);
}

/// All functions are already synchronous. No need to do anything on this
/// query function.
Error EPINGDeviceTy::queryAsyncImpl(__tgt_async_info &AsyncInfo) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::QUERY_ASYNC_IMPL,
                                net_socket, logEnabled);
}

/// This plugin does not support interoperability
Error EPINGDeviceTy::initAsyncInfoImpl(AsyncInfoWrapperTy &AsyncInfoWrapper) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__,
                                Commands::INIT_ASYNC_INFO_IMPL, net_socket,
                                logEnabled);
}

/// This plugin does not support interoperability
Error EPINGDeviceTy::initDeviceInfoImpl(__tgt_device_info *DeviceInfo) {

  return genericErrorRemoteCall(__PRETTY_FUNCTION__,
                                Commands::INIT_DEVICE_INFO_IMPL, net_socket,
                                logEnabled);
}

/// This plugin does not support the event API. Do nothing without failing.
Error EPINGDeviceTy::createEventImpl(void **EventPtrStorage) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, false, logEnabled);
  *EventPtrStorage = nullptr;
  return Plugin::success();
}

Error EPINGDeviceTy::destroyEventImpl(void *EventPtr) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, false, logEnabled);
  return Plugin::success();
}

Error EPINGDeviceTy::recordEventImpl(void *EventPtr,
                                     AsyncInfoWrapperTy &AsyncInfoWrapper) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, false, logEnabled);
  return Plugin::success();
}

Error EPINGDeviceTy::waitEventImpl(void *EventPtr,
                                   AsyncInfoWrapperTy &AsyncInfoWrapper) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, false, logEnabled);
  return Plugin::success();
}

Error EPINGDeviceTy::syncEventImpl(void *EventPtr) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, false, logEnabled);
  return Plugin::success();
}

/// Print information about the device.
Error EPINGDeviceTy::obtainInfoImpl(InfoQueueTy &Info) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::OBTAIN_INFO_IMPL),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS: {
    InfoData infoData;
    infoData.ParseFromString(resp.message());
    for (int entryNumber = 0; entryNumber < infoData.entries_size();
         entryNumber++) {
      InfoEntry entry = infoData.entries(entryNumber);
      Info.add(entry.key(), entry.value(), entry.units());
    }
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Plugin::success();
  }
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

bool EPINGDeviceTy::shouldSetupDeviceEnvironment() const {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__,
      createEmptyCommand(Commands::SHOULD_SETUP_DEVICE_ENVIRONMENT), net_socket,
      logEnabled);

  switch (resp.response()) {
  case Responses::Bool::TRUE:
    EPI_NG::log::logMsg("            |-> Returning: true.", logEnabled);
    return true;
  case Responses::Bool::FALSE:
    EPI_NG::log::logMsg("            |-> Returning: false.", logEnabled);
    return false;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
};

// DONE
Error EPINGDeviceTy::getDeviceStackSize(uint64_t &Value) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::GET_STACK_SIZE),
      net_socket, logEnabled);

  Size size;
  size.ParseFromString(resp.message());

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    Value = size.size();
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

// DONE
Error EPINGDeviceTy::setDeviceStackSize(uint64_t Value) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createWithSize(Commands::SET_STACK_SIZE, Value),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

// DONE
Error EPINGDeviceTy::getDeviceHeapSize(uint64_t &Value) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::GET_HEAP_SIZE),
      net_socket, logEnabled);

  Size size;
  size.ParseFromString(resp.message());

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    Value = size.size();
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

// DONE
Error EPINGDeviceTy::setDeviceHeapSize(uint64_t Value) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createWithSize(Commands::SET_HEAP_SIZE, Value),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg("            |-> Returning: Plugin::success().",
                        logEnabled);
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm
