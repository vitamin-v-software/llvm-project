// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -verify %s   

void foo() {
  #pragma omp target spread teams distribute parallel // expected-error {{'#pragma omp target spread teams distribute parallel' is not supported}}
   for (int i = 0 ; i < 10; i++) { }
}


