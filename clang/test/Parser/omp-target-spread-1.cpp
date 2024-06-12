// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -verify %s 
void foo() {
  #pragma omp target spread devices(1, 2, 3)
   { } // expected-error {{#pragma omp target spread' must be a for loop}}
} 