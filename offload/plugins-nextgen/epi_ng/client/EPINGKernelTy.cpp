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

#include "EPINGKernelTy.h"
#include "Generic.h"
#include "SocketCommunicator.h"
#include "log.h"
#include "messages.pb.h"
#include "messagesOps.h"
#include "networking.h"
#include "types.h"

#include "llvm/ADT/SmallVector.h"
#include <ffi.h>

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

EPINGKernelTy::EPINGKernelTy(const char *Name,
                             OMPTgtExecModeFlags ExecutionMode, Socket *socket,
                             bool logEnabled)
    : GenericKernelTy(Name), Func(nullptr), net_socket(socket),
      logEnabled(logEnabled) {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
}

Error EPINGKernelTy::initImpl(GenericDeviceTy &Device, DeviceImageTy &Image) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);

  GlobalTy Global(getName(), 0);

  // Get the metadata (address) of the kernel function.
  GenericGlobalHandlerTy &GHandler = Device.Plugin.getGlobalHandler();
  if (auto Err = GHandler.getGlobalMetadataFromDevice(Device, Image, Global))
    return Err;

  if (!Global.getPtr()) {
    std::string errorStr =
        EPI_NG::log::format("Invalid function for kernel {}", getName());
    EPI_NG::log::logOMPPluginError(errorStr);
    return Plugin::error(errorStr.c_str());
  }

  Func = (void (*)())Global.getPtr();

  EPI_NG::log::logSendingRequest(logEnabled);

  std::string response;

  {
    SocketCommunicator comm(net_socket);
    comm.write(serialize(createEmptyCommand(Commands::GET_MAX_NUM_THREADS)));
    EPI_NG::log::logWaitingResponse(logEnabled);
    response = comm.read();
  }

  Response resp;
  resp.ParseFromString(response);
  EPI_NG::log::logMsg(
      EPI_NG::log::format("            |-> Response received: {}.",
                          resp.response()),
      logEnabled);

  Size size;
  size.ParseFromString(resp.message());

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "            |-> Setting MaxNumThreads = {} and returning: "
            "Plugin::success().",
            size.size()),
        logEnabled);
    MaxNumThreads = size.size();
    return Plugin::success();
  case Responses::Generic::ERROR:
    EPI_NG::log::logOMPPluginError(resp.message());
    return Plugin::error(resp.message().c_str());
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

Error EPINGKernelTy::launchImpl(GenericDeviceTy &GenericDevice,
                                uint32_t NumThreads, uint64_t NumBlocks,
                                KernelArgsTy &KernelArgs,
                                KernelLaunchParamsTy LaunchParams,
                                AsyncInfoWrapperTy &AsyncInfoWrapper) const {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
  EPI_NG::log::logSendingRequest(logEnabled);

  CallData callData;
  callData.set_num_args(KernelArgs.NumArgs);
  callData.set_start_address(reinterpret_cast<uint64_t>(Func));
  for (uint64_t i = 0; i < KernelArgs.NumArgs; i++)
    callData.add_arg_ptrs(
        reinterpret_cast<uint64_t>(*((void ***)(LaunchParams.Ptrs))[i]));

  Command cmd;
  cmd.set_command(Commands::LAUNCH_IMPL);
  cmd.set_payload(serialize(callData));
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
