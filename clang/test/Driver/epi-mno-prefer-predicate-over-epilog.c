// RUN: %clang %s --target=riscv32-unknown-linux-gnu -### 2>&1 \
// RUN:     | FileCheck --check-prefix=RV32 %s
// RUN: not %clang %s --target=riscv32-unknown-linux-gnu -mepi -### 2>&1 \
// RUN:     | FileCheck --check-prefix=RV32-EPI-DEFAULT %s
// RUN: not %clang %s --target=riscv32-unknown-linux-gnu -mepi -mno-prefer-predicate-over-epilog \
// RUN:     -### 2>&1 | FileCheck --check-prefix=RV32-EPI-DISABLE %s
// RUN: %clang %s --target=riscv64-unknown-linux-gnu -### 2>&1 \
// RUN:     | FileCheck --check-prefix=RV64 %s
// RUN: %clang %s --target=riscv64-unknown-linux-gnu -mepi -### 2>&1 \
// RUN:     | FileCheck --check-prefix=RV64-EPI-DEFAULT %s
// RUN: %clang %s --target=riscv64-unknown-linux-gnu -mepi -mno-prefer-predicate-over-epilog \
// RUN:     -### 2>&1 | FileCheck --check-prefix=RV64-EPI-DISABLE %s

// RV32-NOT: "-prefer-predicate-over-epilog
// RV32-EPI-DEFAULT: "-mllvm" "--prefer-predicate-over-epilogue=predicate-dont-vectorize"
// RV32-EPI-DISABLE: "-mllvm" "--prefer-predicate-over-epilogue=scalar-epilogue"
// RV64-NOT: "-prefer-predicate-over-epilog
// RV64-EPI-DEFAULT: "-mllvm" "--prefer-predicate-over-epilogue=predicate-dont-vectorize"
// RV64-EPI-DISABLE: "-mllvm" "--prefer-predicate-over-epilogue=scalar-epilogue"
