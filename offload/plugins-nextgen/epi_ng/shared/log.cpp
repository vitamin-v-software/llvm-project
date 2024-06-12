
#include "log.h"

#include <chrono>

namespace EPI_NG {
namespace log {

long getMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

void logSendingRequest(bool enable, std::ostream &output) {
  if (enable)
    output << "            |-> Sending request." << std::endl;
}

void logWaitingResponse(bool enable, std::ostream &output) {
  if (enable)
    output << "            |-> Waiting for a response." << std::endl;
}

void logCall(std::string procName, bool isClient, bool isNGversion, bool enable,
             pid_t pid, std::ostream &output) {
  if (enable)
    output << "#" << (isNGversion ? "✓" : " ")
           << "EPI-NG [Timestamp: " << getMillis() << "]["
           << (isClient ? "Client" : "Server") << " PID " << pid
           << "] TRACE: Procedure \"" << procName << "\" called." << std::endl;
}

void logMsg(std::string msg, bool enable, std::ostream &output) {
  if (enable)
    output << msg << std::endl;
}

void logError(std::string msg) { logMsg(msg, true, std::cerr); }

void logOMPPluginError(std::string msg) {
  logError(EPI_NG::log::format("            |-> Returning: Plugin::error({}).",
                               msg));
}

} // namespace log
} // namespace EPI_NG
