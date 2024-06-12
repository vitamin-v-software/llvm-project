
#include <iostream>
#include <stdio.h>
#include <stdlib.h> // getenv
#include <unistd.h> // fork, sleep & getpid

#include "childs.h"
#include "envUtils.h"
#include "log.h"
#include "networking.h"
#include "signals.h"

#include "protobuf_server_child.h"

class TestSignalHandlers : public SignalHandlers {

public:
  TestSignalHandlers(){};
  virtual ~TestSignalHandlers(){};

  void handlerNormalExit(pid_t pid) override {
    std::cerr << "The child " << pid << " exited normally" << std::endl;
  };
  void handlerSignalRecv(pid_t pid, int signal, const char *signame) override {
    std::cerr << "The child " << pid << " received signal " << signal << " ("
              << signame << ")" << std::endl;
  };
};

int main(int argc, char *argv[]) {

  int pid;

  ::setvbuf(stdout, NULL, _IONBF, 0);

  // Setup signals
  TestSignalHandlers signalHandlers;
  setupSignals(&signalHandlers);

  // Configuration
  char *port_str_or_null = getenv("EPI_NG_PORT");
  int port = port_str_or_null == nullptr ? 5555 : atoi(port_str_or_null);

  bool logEnabled = env_var_is_true_or_set("EPI_NG_ENABLE_LOG", true);

  // Create socket
  Socket socket;

  EPI_NG::log::logMsg(EPI_NG::log::format("Starting server in port: {}", port),
                      logEnabled);
  socket.configure(port);

  // Start processing connections
  while (1) {

    try {
      EPI_NG::log::logMsg("Server started, waiting for connections",
                          logEnabled);
      Socket client_socket = socket.accept();
      EPI_NG::log::logMsg("New connection", logEnabled);

      // pid = 0;
      pid = fork();
      if (pid == -1) {
        EPI_NG::log::logMsg("Failed fork()", logEnabled);
        return -1;
      } else if (pid == 0) {
        ProtobufServerProcess child(logEnabled);
        child.callCode(client_socket);
        // The ChildProcess::callCode procedure should have called exit(0),
        // because all the child behaviour must be implemented in
        // ChildProcess::code.
        __builtin_unreachable();
      } else {
        // The father doesn't do anything else with the socket, it just tries to
        // accept another connection
        client_socket.close();
      }

    } catch (AcceptException e) {
      EPI_NG::log::logMsg("The accept() call failed. Waiting 1 second",
                          logEnabled);
      sleep(1);
    }
  }

  return 0;
}
