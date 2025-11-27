
#ifndef NETWORKING_H
#define NETWORKING_H

#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>

#include <exception>
#include <string>
#include <mutex>

#include "SocketCommunicator.h"

class OpenSocketException: public std::exception {
  std::string message;
public:
  OpenSocketException(int errNum);
  ~OpenSocketException();

  virtual const char* what() const throw() override;
};

class BindException: public std::exception {
  std::string message;
public:
  BindException(int errNum);
  ~BindException();

  virtual const char* what() const throw() override;
};

class ConnectException: public std::exception {
  std::string message;
public:
  ConnectException(int errNum);
  ~ConnectException();

  virtual const char* what() const throw() override;
};

class HostException: public std::exception {
  std::string message;
public:
  HostException(int errNum);
  ~HostException();

  virtual const char* what() const throw() override;
};

class ListenException: public std::exception {
  std::string message;
public:
  ListenException(int errNum);
  ~ListenException();

  virtual const char* what() const throw() override;
};

class AcceptException: public std::exception {
  std::string message;
public:
  AcceptException(int errNum);
  ~AcceptException();

  virtual const char* what() const throw() override;
};

class ReconfigureException: public std::exception {
  const std::string message;
public:
  ReconfigureException();
  ~ReconfigureException();

  virtual const char* what() const throw() override;
};

class ReadException: public std::exception {
  std::string message;
public:
  ReadException(int errNum);
  ~ReadException();

  virtual const char* what() const throw() override;
};

class WriteException: public std::exception {
  std::string message;
public:
  WriteException(int errNum);
  ~WriteException();

  virtual const char* what() const throw() override;
};

class ConnectionClosedException: public std::exception {
  const std::string message;
public:
  ConnectionClosedException();
  ~ConnectionClosedException();

  virtual const char* what() const throw() override;
};


class Socket {
  bool configured;
  int fd;
  struct sockaddr_in socket_info;
  socklen_t socket_len;
  unsigned int serial_number;
  std::mutex *socket_mutex;

  std::string read();
  void write(std::string buffer);

  friend std::string SocketCommunicator::read();
  friend void SocketCommunicator::write(std::string buffer);

public:
  Socket();
  Socket(int fd, struct sockaddr_in socket_info, socklen_t socket_len);
  ~Socket();

  void configure(int port, int queue_len = 4);
  Socket accept();
  void connect(int port, std::string host);
  bool connect_noexception(int port, std::string host);
  void close();
  
  std::string toString();
  std::mutex *get_mutex();
};


#endif
