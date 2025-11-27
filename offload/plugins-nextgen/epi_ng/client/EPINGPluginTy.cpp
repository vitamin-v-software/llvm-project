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
#include "EPINGGlobalHandlerTy.h"
#include "EPINGPluginTy.h"
#include "Generic.h"
#include "log.h"
#include "messages.pb.h"
#include "messagesOps.h"
#include "types.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

EPINGPluginTy::EPINGPluginTy(Triple::ArchType archType, Socket *net_socket,
                             bool couldConnect, bool logEnabled)
    : GenericPluginTy(archType), archType(archType), net_socket(net_socket),
      couldConnect(couldConnect), logEnabled(logEnabled) {

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
}

Expected<int32_t> EPINGPluginTy::initImpl() {
  if (!couldConnect) {
    return 0;
  } else {

    Response resp = genericLogAndRoundTripComm(
        __PRETTY_FUNCTION__, createEmptyCommand(Commands::PLUGIN_INIT),
        net_socket, logEnabled);

    return resp.response();
  }
}

Error EPINGPluginTy::deinitImpl() {
  if (!couldConnect) {
    return Plugin::success();
  } else {
    return genericErrorRemoteCall(__PRETTY_FUNCTION__, Commands::EXIT,
                                  net_socket, logEnabled);
  }
}

uint16_t EPINGPluginTy::getMagicElfBits() const {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::GET_MAGIC_ELF_BITS),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::GetMagicElfBits::riscv:
    EPI_NG::log::logMsg("            |-> Returning: EM_RISCV.", logEnabled);
    return ELF::EM_RISCV;
  case Responses::GetMagicElfBits::x86:
    EPI_NG::log::logMsg("            |-> Returning: EM_X86_64.", logEnabled);
    return ELF::EM_X86_64;
  case Responses::GetMagicElfBits::aarch64:
    EPI_NG::log::logMsg("            |-> Returning: EM_AARCH64.", logEnabled);
    return ELF::EM_AARCH64;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    __builtin_unreachable();
  }
}

/// This plugin does not support exchanging data between two devices.
bool EPINGPluginTy::isDataExchangable(int32_t SrcDeviceId,
                                      int32_t DstDeviceId) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createIsDataExchangeable(SrcDeviceId, DstDeviceId),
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

Expected<bool> EPINGPluginTy::isELFCompatible(uint32_t DeviceID,
                                              StringRef Image) const {
  auto ElfOrErr =
      ELF64LEObjectFile::create(MemoryBufferRef(Image, /*Identifier=*/""),
                                /*InitContent=*/false);
  if (!ElfOrErr)
    return ElfOrErr.takeError();

  std::optional<StringRef> Processor = ElfOrErr->tryGetCPUName();

  const char *ProcName = Processor.has_value() ? Processor->data() : "";
  
    Response resp = genericLogAndRoundTripComm(
        __PRETTY_FUNCTION__, createIsImageCompatible(ProcName), net_socket,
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
}

GenericGlobalHandlerTy *EPINGPluginTy::createGlobalHandler() {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
  return new EPINGGlobalHandlerTy(net_socket, logEnabled);
}

GenericDeviceTy *EPINGPluginTy::createDevice(GenericPluginTy &Plugin,
                                             int32_t DeviceId,
                                             int32_t NumDevices) {
  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
  GV EPINGGridValues =
      EPINGDeviceTy::queryServerGridValues(net_socket, logEnabled);
  return new EPINGDeviceTy(Plugin, DeviceId, NumDevices, EPINGGridValues,
                           net_socket, logEnabled);
}

Triple::ArchType EPINGPluginTy::getTripleArch() const { return archType; }

Triple::ArchType EPINGPluginTy::queryServerTripleArch(Socket *net_socket,
                                                      bool logEnabled) {

  Response resp = genericLogAndRoundTripComm(
      __PRETTY_FUNCTION__, createEmptyCommand(Commands::GET_TRIPLE_ARCH),
      net_socket, logEnabled);

  switch (resp.response()) {
  case Responses::GetTripleArch::riscv64:
    EPI_NG::log::logMsg("            |-> Returning: Triple::riscv64.",
                        logEnabled);
    return Triple::riscv64;
  case Responses::GetTripleArch::aarch64:
    EPI_NG::log::logMsg("            |-> Returning: Triple::aarch64.",
                        logEnabled);
    return Triple::aarch64;
  case Responses::GetTripleArch::x86_64:
    EPI_NG::log::logMsg("            |-> Returning: Triple::x86_64.",
                        logEnabled);
    return Triple::x86_64;
  default:
    EPI_NG::log::logError("            |-> ERROR: Unexpected response.");
    assert(false && "Unexpected ArchType returned from the device.");
  }
  __builtin_unreachable();
}

Socket *EPINGPluginTy::getNetSocket() const { return net_socket; }

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm
