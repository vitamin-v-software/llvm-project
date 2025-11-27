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

#ifndef EPINGDEVICETY_H
#define EPINGDEVICETY_H

#include "PluginInterface.h"

#include "networking.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

/// Class implementing the device functionalities for EPI.
class EPINGDeviceTy : public GenericDeviceTy {
  int32_t DeviceId, NumDevices;
  Socket *net_socket;
  bool logEnabled;

public:
  /// Create the device with a specific id.
  EPINGDeviceTy(GenericPluginTy &Plugin, int32_t DeviceId, int32_t NumDevices,
                GV &EPINGGridValues, Socket *net_socket, bool logEnabled);

  ~EPINGDeviceTy();

  static GV queryServerGridValues(Socket *socket, bool logEnabled);

  Socket *getSocket() { return net_socket; }

  /// Initialize the device, which is a no-op
  Error initImpl(GenericPluginTy &Plugin) override;

  /// Deinitialize the device, which is a no-op
  Error deinitImpl() override;

  /// Construct the kernel for a specific image on the device.
  Expected<GenericKernelTy &>
  constructKernel(const char *KernelEntryName) override;

  /// Set the current context to this device, which is a no-op.
  Error setContext() override;

  /// Load the binary image into the device and allocate an image object.
  Expected<DeviceImageTy *> loadBinaryImpl(const __tgt_device_image *TgtImage,
                                           int32_t ImageId) override;

  /// Allocate memory. Use std::malloc in all cases.
  void *allocate(size_t Size, void *, TargetAllocTy Kind) override;

  /// Free the memory. Use std::free in all cases.
  int free(void *TgtPtr, TargetAllocTy Kind) override;

  /// This plugin does nothing to lock buffers. Do not return an error, just
  /// return the same pointer as the device pointer.
  Expected<void *> dataLockImpl(void *HstPtr, int64_t Size) override;

  /// Nothing to do when unlocking the buffer.
  Error dataUnlockImpl(void *HstPtr) override;

  /// Indicate that the buffer is not pinned.
  Expected<bool> isPinnedPtrImpl(void *HstPtr, void *&BaseHstPtr,
                                 void *&BaseDevAccessiblePtr,
                                 size_t &BaseSize) const override;

  /// Submit data to the device (host to device transfer).
  Error dataSubmitImpl(void *TgtPtr, const void *HstPtr, int64_t Size,
                       AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  /// Retrieve data from the device (device to host transfer).
  Error dataRetrieveImpl(void *HstPtr, const void *TgtPtr, int64_t Size,
                         AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  /// Exchange data between two devices within the plugin. This function is not
  /// supported in this plugin.
  Error dataExchangeImpl(const void *SrcPtr, GenericDeviceTy &DstGenericDevice,
                         void *DstPtr, int64_t Size,
                         AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  /// All functions are already synchronous. No need to do anything on this
  /// synchronization function.
  Error synchronizeImpl(__tgt_async_info &AsyncInfo) override;

  /// All functions are already synchronous. No need to do anything on this
  /// query function.
  Error queryAsyncImpl(__tgt_async_info &AsyncInfo) override;

  /// This plugin does not support interoperability
  Error initAsyncInfoImpl(AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  /// This plugin does not support interoperability
  Error initDeviceInfoImpl(__tgt_device_info *DeviceInfo) override;

  /// This plugin does not support the event API. Do nothing without failing.
  Error createEventImpl(void **EventPtrStorage) override;

  Error destroyEventImpl(void *EventPtr) override;

  Error recordEventImpl(void *EventPtr,
                        AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  Error waitEventImpl(void *EventPtr,
                      AsyncInfoWrapperTy &AsyncInfoWrapper) override;

  Error syncEventImpl(void *EventPtr) override;

  /// Print information about the device.
  Error obtainInfoImpl(InfoQueueTy &Info) override;

  /// This plugin should not setup the device environment.
  virtual bool shouldSetupDeviceEnvironment() const override;

  /// Getters and setters for stack size and heap size not relevant.
  Error getDeviceStackSize(uint64_t &Value) override;

  Error setDeviceStackSize(uint64_t Value) override;

  Error getDeviceHeapSize(uint64_t &Value) override;

  Error setDeviceHeapSize(uint64_t Value) override;

  virtual bool shouldSetupDeviceMemoryPool() const override { return false; }
};

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

#endif /* EPINGDEVICETY_H */
