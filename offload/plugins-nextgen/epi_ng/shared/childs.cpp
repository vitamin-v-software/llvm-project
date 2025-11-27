
#include <exception>
#include <sstream>
#include <cstdlib>

#include "childs.h"

NotImplementedException::NotImplementedException(std::string methodName): _methodName(methodName) {
  std::stringstream stringBuilder;
  stringBuilder << "Method '" << _methodName << "' is not implemented";

  std::string temp = stringBuilder.str();
  message = new char [temp.length()+1];
  temp.copy (message, temp.length()+1);
};
NotImplementedException::~NotImplementedException(){
  delete [] message;
};
const char* NotImplementedException::what() const throw() {
  return message;
}


ChildProcess::ChildProcess() {};
ChildProcess::~ChildProcess() {};

void ChildProcess::callCode(Socket socket) {
  // We don't allow nested openmp target
  ::setenv("OMP_TARGET_OFFLOAD", "disabled", 1);
  this -> code(socket);
  exit(0); // Nothing else must be done by the child
};

void ChildProcess::code(Socket socket) {
  std::stringstream stringBuilder;
  stringBuilder << "ChildProcess::code(" << socket.toString() << ")";
  throw NotImplementedException(stringBuilder.str());
};
