
#include "SocketCommunicator.h"
#include "networking.h"

SocketCommunicator::SocketCommunicator(Socket *socket)
    : socket(socket), lock(*(socket->get_mutex())) {}

SocketCommunicator::~SocketCommunicator() {}

std::string SocketCommunicator::read() { return socket->read(); }

void SocketCommunicator::write(std::string buffer) { socket->write(buffer); }
