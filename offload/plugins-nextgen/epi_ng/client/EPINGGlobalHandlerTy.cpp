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

#include "PluginInterface.h"

#include "EPINGGlobalHandlerTy.h"

#include "llvm/Support/DynamicLibrary.h"

#include "EPINGDeviceTy.h"
#include "log.h"
#include "messages.pb.h"
#include "messagesOps.h"
#include "networking.h"
#include "types.h"
#include <iostream>

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

EPINGGlobalHandlerTy::EPINGGlobalHandlerTy(Socket *net_socket, bool logEnabled)
    : net_socket(net_socket), logEnabled(logEnabled) {}

Error EPINGGlobalHandlerTy::getGlobalMetadataFromDevice(
    GenericDeviceTy &GenericDevice, DeviceImageTy &Image,
    GlobalTy &DeviceGlobal) {

  std::string GlobalName = std::string(DeviceGlobal.getName().data());

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createGetGlobalMetadata(GlobalName), net_socket,
      logEnabled);

  BinaryEntry entry;
  entry.ParseFromString(resp.message());

  switch (resp.response()) {
  case Responses::Generic::SUCCESS:
    EPI_NG::log::logMsg(
        EPI_NG::log::format(
            "            |-> Setting DeviceGlobal.setPtr(0x{}) and returning: "
            "Plugin::success().",
            EPI_NG::log::showHex(reinterpret_cast<void *>(entry.addr()))),
        logEnabled);
    DeviceGlobal.setPtr(reinterpret_cast<void *>(entry.addr()));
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
