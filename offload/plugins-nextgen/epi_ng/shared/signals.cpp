#include <stdio.h>

#include <sys/types.h>
#include <sys/wait.h>
#include <cstring>

#include "signals.h"


static SignalHandlers *signalHandlers;

static void dispatcher(int signalNumber) {
  int wstatus;
  pid_t pid;

  switch(signalNumber) {
  case SIGCHLD:
    pid = waitpid(-1, &wstatus, WNOHANG);
    while (pid != 0 && pid != -1) {
      if(WIFEXITED(wstatus)) {
	//printf("The child %d exited normally", pid);
        signalHandlers->handlerNormalExit(pid);
      } else if(WIFSIGNALED(wstatus)) {
        int signal = WTERMSIG(wstatus);
        signalHandlers->handlerSignalRecv(pid, signal, strsignal(signal));
      }
      pid = waitpid(-1, &wstatus, WNOHANG);
    }
    break;
  default:
    break;
  }
}

void setupSignals(SignalHandlers *handlers) {
  struct sigaction signal_action;

  signalHandlers = handlers;
  
  signal_action.sa_handler = dispatcher;
  signal_action.sa_flags = SA_RESTART;
  sigfillset(&signal_action.sa_mask);
  sigaction(SIGCHLD, &signal_action, NULL); // Don't care about the old handler.
}

SignalHandlers::SignalHandlers() {};
SignalHandlers::~SignalHandlers() {};
