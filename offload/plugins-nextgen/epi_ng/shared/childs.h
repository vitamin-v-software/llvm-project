
#ifndef CHILDS_H
#define CHILDS_H

#include <exception>
#include <string>

#include "networking.h"

class NotImplementedException: public std::exception {

  std::string _methodName;
  char* message;
  
public:
  NotImplementedException(std::string methodName);
  ~NotImplementedException();

  virtual const char* what() const throw() override;
};


class ChildProcess {
public:
  ChildProcess();
  virtual ~ChildProcess();

  virtual void callCode(Socket socket);

protected:
  virtual void code(Socket socket);
};

#endif
