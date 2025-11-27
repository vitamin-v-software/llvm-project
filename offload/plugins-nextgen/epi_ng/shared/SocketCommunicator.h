
#ifndef SOCKET_COMMUNICATOR_H
#define SOCKET_COMMUNICATOR_H

//#include "networking.h"

#include <mutex>

class Socket;

class SocketCommunicator {
  Socket *socket;

  std::unique_lock<std::mutex> lock;

public:
  SocketCommunicator(Socket *socket);
  ~SocketCommunicator();

  std::string read();
  void write(std::string buffer);
};

#endif
