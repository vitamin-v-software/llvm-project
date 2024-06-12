// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -verify %s  

void foo() {
  #pragma omp target spread parallel for devices(1, 2, 3) // expected-error {{'#pragma omp target spread parallel for' is not supported}}
   for (int i = 0 ; i < 10; i++) { }
}

