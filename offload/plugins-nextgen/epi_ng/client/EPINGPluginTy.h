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

#ifndef EPINGPLUGINTY_H
#define EPINGPLUGINTY_H

#include "PluginInterface.h"
#include "networking.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

class EPINGPluginTy final : public GenericPluginTy {
  Triple::ArchType archType;
  Socket *net_socket;
  bool couldConnect, logEnabled;

public:
  /// Create the EPI-NG plugin.
  EPINGPluginTy(Triple::ArchType archType, Socket *net_socket, bool couldConnect, bool logEnabled);

  /// This class should not be copied.
  EPINGPluginTy(const EPINGPluginTy &) = delete;
  EPINGPluginTy(EPINGPluginTy &&) = delete;

  /// Initialize the plugin and return the number of devices.
  Expected<int32_t> initImpl() override;

  /// Deinitialize the plugin.
  Error deinitImpl() override;

  /// Get the ELF code to recognize the compatible binary images.
  uint16_t getMagicElfBits() const override;

  bool isDataExchangable(int32_t SrcDeviceId, int32_t DstDeviceId) override;

  Expected<bool> isELFCompatible(uint32_t DeviceID,
                                 StringRef Image) const override;

  GenericDeviceTy *createDevice(GenericPluginTy &Plugin, int32_t DeviceId,
                                int32_t NumDevices) override;

  GenericGlobalHandlerTy *createGlobalHandler() override;

  Triple::ArchType getTripleArch() const override;

  static Triple::ArchType queryServerTripleArch(Socket *net_socket,
                                                bool logEnabled);

  Socket *getNetSocket() const;

  const char *getName() const override { return GETNAME(TARGET_NAME); }
};

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

#endif /* EPINGPLUGINTY_H */
