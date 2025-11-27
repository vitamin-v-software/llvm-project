
#include <arpa/inet.h> // htonl
#include <cerrno>
#include <netdb.h>   // gethostbyname & h_errno
#include <strings.h> // bzero
#include <unistd.h>  // close

#include <cassert>
#include <cstring>
#include <sstream>

#include "networking.h"
#include <iostream>

OpenSocketException::OpenSocketException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail opening socket. Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
OpenSocketException::~OpenSocketException(){};
const char *OpenSocketException::what() const throw() { return message.data(); }

BindException::BindException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at bind(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
BindException::~BindException(){};
const char *BindException::what() const throw() { return message.data(); }

ConnectException::ConnectException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at connect(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
ConnectException::~ConnectException(){};
const char *ConnectException::what() const throw() { return message.data(); }

HostException::HostException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at gethostbyname(). Error " << errNum << " ("
                << hstrerror(errNum) << ")";

  message = stringBuilder.str();
}
HostException::~HostException(){};
const char *HostException::what() const throw() { return message.data(); }

ListenException::ListenException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at listen(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
ListenException::~ListenException(){};
const char *ListenException::what() const throw() { return message.data(); }

AcceptException::AcceptException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at accept(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
AcceptException::~AcceptException(){};
const char *AcceptException::what() const throw() { return message.data(); }

ReconfigureException::ReconfigureException()
    : message("Tried to configure an already configured socket") {}
ReconfigureException::~ReconfigureException(){};
const char *ReconfigureException::what() const throw() {
  return message.data();
}

ReadException::ReadException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at read(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
ReadException::~ReadException(){};
const char *ReadException::what() const throw() { return message.data(); }

WriteException::WriteException(int errNum) {
  std::stringstream stringBuilder;
  stringBuilder << "Fail at write(). Error " << errNum << " ("
                << strerror(errNum) << ")";

  message = stringBuilder.str();
}
WriteException::~WriteException(){};
const char *WriteException::what() const throw() { return message.data(); }

ConnectionClosedException::ConnectionClosedException()
    : message("The connection has been closed by the other end.") {}
ConnectionClosedException::~ConnectionClosedException(){};
const char *ConnectionClosedException::what() const throw() {
  return message.data();
}

Socket::Socket(): socket_mutex(new std::mutex()) {
  int ret, errNum;
  configured = false;
  ret = socket(AF_INET, SOCK_STREAM, 0);
  errNum = errno;
  if (ret < 0)
    throw OpenSocketException(errNum);
  else
    fd = ret;
  serial_number = 0;
}

Socket::Socket(int fd, struct sockaddr_in socket_info, socklen_t socket_len)
    : fd(fd), socket_info(socket_info), socket_len(socket_len), socket_mutex(new std::mutex()) {
  configured = true;
  serial_number = 0;
};

Socket::~Socket() { delete socket_mutex; }

void Socket::configure(int port, int queue_len) {
  int ret, errNum;

  if (configured)
    throw ReconfigureException();

  socket_len = sizeof(socket_info);

  bzero(&socket_info, socket_len);
  socket_info.sin_family = AF_INET;
  socket_info.sin_port = htons(port);
  socket_info.sin_addr.s_addr = INADDR_ANY;

  ret = bind(fd, (const struct sockaddr *)&socket_info, socket_len);
  errNum = errno;
  if (ret < 0)
    throw BindException(errNum);

  ret = listen(fd, queue_len);
  errNum = errno;
  if (ret < 0)
    throw ListenException(errNum);

  configured = true;
}

Socket Socket::accept() {
  struct sockaddr_in client_socket_info;
  socklen_t client_socket_len;
  int ret, errNum;

  ret =
      ::accept(fd, (struct sockaddr *)&client_socket_info, &client_socket_len);
  errNum = errno;
  if (ret < 0)
    throw AcceptException(errNum);

  return Socket(ret, client_socket_info, client_socket_len);
}

void Socket::connect(int port, std::string host) {
  int ret, errNum;
  struct hostent *server_info;

  if (configured)
    throw ReconfigureException();

  socket_len = sizeof(socket_info);
  
  server_info = gethostbyname(host.c_str());
  errNum = h_errno;
  if (server_info == nullptr)
    throw HostException(h_errno);

  bzero(&socket_info, socket_len);
  socket_info.sin_family = AF_INET;
  socket_info.sin_port = htons(port);
  bcopy(server_info->h_addr, &socket_info.sin_addr.s_addr, server_info->h_length);
  
  ret = ::connect(fd, (const struct sockaddr *)&socket_info, socket_len);
  errNum = errno;
  if (ret < 0)
    throw ConnectException(errNum);

  configured = true;
}

/* This is a version of connect that returns if the connection was
 * successful or no. Suitable for using from compilation units
 * with -fno_exception
 */
bool Socket::connect_noexception(int port, std::string host) {
  try {
    this->connect(port, host);
    return true;
  } catch (std::exception e) {
    return false;
  }
}

void Socket::close() { ::close(fd); }

std::string Socket::read() {
  int len, read, cur_read, errNum;
  unsigned int serial_number_read;

  read = 0;
  while(sizeof(serial_number_read)-read > 0) {
    cur_read = ::read(fd, reinterpret_cast<char *>(&serial_number_read)+read, sizeof(serial_number_read)-read);
    errNum = errno;
    if(cur_read < 0) throw ReadException(errNum);
    if(cur_read == 0) throw ConnectionClosedException();
    read = read + cur_read;
  }

  if(serial_number != serial_number_read) {
    std::cerr << "Socket serial numbers desynced!! Expected " << serial_number << ", got " << serial_number_read << ". Assuming received serial number correct" << std::endl;
    serial_number = serial_number_read;
  }
  serial_number = serial_number + 1;

  read = 0;
  while(sizeof(len)-read > 0) {
    cur_read = ::read(fd, reinterpret_cast<char *>(&len)+read, sizeof(len)-read);
    errNum = errno;
    if(cur_read < 0) throw ReadException(errNum);
    if(cur_read == 0) throw ConnectionClosedException();
    read = read + cur_read;
  }

  std::string s;
  s.resize(len);
  char *buffer = s.data();
  buffer[len] = '\0';
 
  read = 0;
  while(len-read > 0) {
    cur_read = ::read(fd, buffer+read, len-read);
    errNum = errno;
    if(cur_read < 0) throw ReadException(errNum);
    if(cur_read == 0) throw ConnectionClosedException();
    read = read + cur_read;
  }

  return s;
}

void Socket::write(std::string buffer) {
  unsigned int len = buffer.length(), wrote, cur_wrote, errNum;
  assert(len > 0 && "ERROR: Invalid string length when writing to a socket"); 

  //send(fd, &serial_number, sizeof(serial_number), 0);
  wrote = 0;
  while(sizeof(serial_number)-wrote > 0) {
    cur_wrote = ::send(fd, reinterpret_cast<char *>(&serial_number)+wrote, sizeof(serial_number)-wrote, 0);
    errNum = errno;
    if(cur_wrote < 0) throw WriteException(errNum);
    if(cur_wrote == 0) throw ConnectionClosedException();
    wrote = wrote + cur_wrote;
  }

  //send(fd, &len, sizeof(int), 0);
  wrote = 0;
  while(sizeof(len)-wrote > 0) { //loop en el write
    cur_wrote = ::send(fd, reinterpret_cast<char *>(&len)+wrote, sizeof(len)-wrote, 0);
    errNum = errno;
    if(cur_wrote < 0) throw WriteException(errNum);
    if(cur_wrote == 0) throw ConnectionClosedException();
    wrote = wrote + cur_wrote;
  }
  
  serial_number = serial_number + 1;

  //send(fd, buffer.c_str(), len, 0);
  wrote = 0;
  while(len-wrote > 0) {
    cur_wrote = ::send(fd, buffer.c_str()+wrote, len-wrote, 0);
    errNum = errno;
    if(cur_wrote < 0) throw WriteException(errNum);
    if(cur_wrote == 0) throw ConnectionClosedException();
    wrote = wrote + cur_wrote;
  }
}

std::string Socket::toString() {
  std::stringstream stringBuilder;

  stringBuilder << "Socket(configured = " << configured;

  if (configured) {
    stringBuilder << ", fd = " << fd << ", socket_info = "
                  << /*socket_info*/ "\"Believe me, I'm a struct sockaddr_in\""
                  << ", socket_len = " << socket_len << ")";
  }
  stringBuilder << ")";

  return stringBuilder.str();
}

std::mutex *Socket::get_mutex() { return socket_mutex; }
