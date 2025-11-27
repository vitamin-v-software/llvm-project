; RUN: llc -mtriple riscv64-unknown-linux-gnu -mattr=+m,+f,+d,+a,+c,+zepi < %s | FileCheck %s --check-prefix=EPI

; EPI-NOT: _zepi

; ModuleID = 't.c'
define dso_local void @foo() {
entry:
  ret void
}
