
#ifndef SIGNALS_H
#define SIGNALS_H

class SignalHandlers {
public:
  SignalHandlers();
  virtual ~SignalHandlers();

  virtual void handlerNormalExit(pid_t pid) = 0;
  virtual void handlerSignalRecv(pid_t pid, int signal, const char *signame) = 0;
};


void setupSignals(SignalHandlers *handlers);

#endif
