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

#ifndef EPINGGLOBALHANDLERTY_H
#define EPINGGLOBALHANDLERTY_H

#include "PluginInterface.h"

#include "Generic.h"
#include "networking.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

class EPINGGlobalHandlerTy final : public GenericGlobalHandlerTy {
  Socket *net_socket;
  bool logEnabled;

public:
  EPINGGlobalHandlerTy(Socket *net_socket, bool logEnabled);
  Error getGlobalMetadataFromDevice(GenericDeviceTy &GenericDevice,
                                    DeviceImageTy &Image,
                                    GlobalTy &DeviceGlobal) override;
};

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

#endif /* EPINGGLOBALHANDLERTY_H */
