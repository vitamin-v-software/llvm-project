
#include "Generic.h"

#include <iostream>

#include "log.h"
#include "messages.pb.h"
#include "messagesOps.h"
#include "types.h"

namespace llvm {
namespace omp {
namespace target {
namespace plugin {

Response genericLogAndRoundTripComm(std::string procName, Command command,
                                    Socket *net_socket, bool logEnabled) {
  EPI_NG::log::logCall(procName, true, true, logEnabled);
  EPI_NG::log::logSendingRequest(logEnabled);

  std::string response;

  {
    SocketCommunicator comm(net_socket);
    comm.write(serialize(command));
    EPI_NG::log::logWaitingResponse(logEnabled);
    response = comm.read();
  }

  Response resp;
  resp.ParseFromString(response);
  EPI_NG::log::logMsg(
      EPI_NG::log::format("            |-> Response received: {}.",
                          resp.response()),
      logEnabled);

  return resp;
}

Error genericErrorRemoteCall(std::string procName, uint32_t command,
                             Socket *net_socket, bool logEnabled) {

  Response resp = genericLogAndRoundTripComm(
      procName, createEmptyCommand(command), net_socket, logEnabled);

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
