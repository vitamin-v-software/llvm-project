#ifndef LOG_H
#define LOG_H

#include <iostream>
#include <sstream>
#include <sys/types.h>
#include <unistd.h>

namespace EPI_NG {
namespace log {

void logSendingRequest(bool enable, std::ostream &output = std::cerr);
void logWaitingResponse(bool enable, std::ostream &output = std::cerr);
void logCall(std::string procName, bool isClient, bool isNGversion, bool enable,
             pid_t pid = getpid(), std::ostream &output = std::cerr);
void logMsg(std::string msg, bool enable, std::ostream &output = std::cout);
void logError(std::string msg);
void logOMPPluginError(std::string msg);

template <typename T> std::string showHex(T v) {
  std::stringstream ss;
  ss << std::hex << v;
  return ss.str();
}

template <typename T> std::string format(std::string msg, T v) {
  std::string::size_type pos = msg.find_first_of("{}");
  if (pos == std::string::npos)
    return msg;
  else {
    std::stringstream ss;
    ss << msg.substr(0, pos) << v << msg.substr(pos + 2);
    return ss.str();
  }
}

template <typename T0, typename T1>
std::string format(std::string msg, T0 v0, T1 v1) {
  return format(format(msg, v0), v1);
}

template <typename T0, typename T1, typename T2>
std::string format(std::string msg, T0 v0, T1 v1, T2 v2) {
  return format(format(msg, v0, v1), v2);
}

} // namespace log
} // namespace EPI_NG

#endif // LOG_H
