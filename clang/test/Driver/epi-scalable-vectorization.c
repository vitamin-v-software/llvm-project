// RUN: %clang %s --target=riscv64-unknown-linux-gnu -mepi -### 2>&1 | FileCheck --check-prefix=MEPI %s
// RUN: %clang %s --target=riscv64-unknown-linux-gnu -mepi -mepi-allow-fixed-vectorization -### 2>&1 \
// RUN:   | FileCheck --check-prefix=MEPI-FIXED %s

// MEPI:  "--scalable-vectorization=only
// MEPI-FIXED-NOT:  "--scalable-vectorization=
