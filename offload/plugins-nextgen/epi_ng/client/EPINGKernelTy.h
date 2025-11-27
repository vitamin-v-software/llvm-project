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

#ifndef EPINGKERNELTY_H
#define EPINGKERNELTY_H

#include "PluginInterface.h"
#include "networking.h"

#include <mutex>

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

/// Class implementing kernel functionalities for EPI.
struct EPINGKernelTy : public GenericKernelTy {
  /// Construct the kernel with a name, execution mode and a function.
  EPINGKernelTy(const char *Name, OMPTgtExecModeFlags ExecutionMode,
                Socket *socket, bool logEnabled);

  /// Initialize the kernel.
  Error initImpl(GenericDeviceTy &GenericDevice, DeviceImageTy &Image) override;

  /// Launch the kernel.
  Error launchImpl(GenericDeviceTy &GenericDevice, uint32_t NumThreads,
                   uint64_t NumBlocks, KernelArgsTy &KernelArgs,
                   KernelLaunchParamsTy LaunchParams,
                   AsyncInfoWrapperTy &AsyncInfoWrapper) const override;

private:
  /// The kernel function to execute.
  void (*Func)(void);
  Socket *net_socket;
  bool logEnabled;
};

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

#endif /* EPINGKERNELTY_H */
