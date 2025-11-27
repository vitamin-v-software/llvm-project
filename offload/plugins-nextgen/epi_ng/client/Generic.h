#ifndef GENERIC_H
#define GENERIC_H

#include "PluginInterface.h"

#include "SocketCommunicator.h"
#include "messages.pb.h"
#include "networking.h"

#include <string>

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

Response genericLogAndRoundTripComm(std::string procName, Command command,
                                    Socket *net_socket, bool logEnabled);

Error genericErrorRemoteCall(std::string procName, uint32_t command,
                             Socket *net_socket, bool logEnabled);

} // namespace plugin
} // namespace target
} // namespace omp
} // namespace llvm

#endif // GENERIC_H
