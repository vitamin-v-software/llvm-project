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

#include "EPINGPluginTy.h"

#include "envUtils.h"
#include "log.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

Socket *socket = nullptr;
bool logEnabled = false;

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

extern "C" {
llvm::omp::target::plugin::GenericPluginTy *createPlugin_epi_ng() {
  using llvm::omp::target::plugin::socket;
  using llvm::omp::target::plugin::logEnabled;
  using llvm::omp::target::plugin::EPINGPluginTy;

  char *port_str_or_null = getenv("EPI_NG_PORT");
  int port = port_str_or_null == nullptr ? 5555 : atoi(port_str_or_null);

  char *ip_str_or_null = getenv("EPI_NG_HOST");
  char *ip_str;

  if (ip_str_or_null == nullptr) {
    ip_str = new char[10];
    std::memcpy(ip_str, "127.0.0.1", 10);
  } else {
    ip_str = ip_str_or_null;
  }

  logEnabled = env_var_is_true_or_set("EPI_NG_ENABLE_LOG", false);

  bool dont_die_on_connection_error =
      env_var_is_true_or_set("EPI_NG_DONT_DIE_ON_CONNECTION_ERROR", false);

  // If the variable "EPI_NG_DISABLED" is set, then try to silently and
  // gracefully prevent the plugin from start. Currently, as the GenericPluginTy
  // is constructed with couldConnect = false and logEnabled = false, initImpl()
  // will return 0 devices and not log anything
  bool plugin_disabled = env_var_is_true_or_set("EPI_NG_DISABLED", false);

  if (plugin_disabled) {
    return new EPINGPluginTy(llvm::Triple::UnknownArch, nullptr, false, false);
  }

  EPI_NG::log::logCall(__PRETTY_FUNCTION__, true, true, logEnabled);
  EPI_NG::log::logMsg(
      EPI_NG::log::format("Starting client to connect to {} port {}", port,
                          ip_str),
      logEnabled);

  socket = new Socket();
  bool couldConnect = socket->connect_noexception(port, ip_str);

  if (!couldConnect && !dont_die_on_connection_error) {
    EPI_NG::log::logError(
        "ERROR: Could not connect to the server. Terminating...\nTo prevent "
        "termination set the environment variable "
        "EPI_NG_DONT_DIE_ON_CONNECTION_ERROR to 1");
    __builtin_unreachable();
  }

  // The GenericPluginTy class requires a valid archType, so it cannot be
  // queried inside the constructor.
  llvm::Triple::ArchType archType;
  if (couldConnect) {
    archType = EPINGPluginTy::queryServerTripleArch(socket, logEnabled);
  } else {
    archType = llvm::Triple::UnknownArch;
  }

  return new EPINGPluginTy(archType, socket, couldConnect, logEnabled);
}
}
