// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   

void foo() {
  #pragma omp target spread devices(1, 2, 3)
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} {{.*}}:4:1, line:7:1> line:4:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:7:1>
// CHECK-NEXT:    `-OMPTargetSpreadDirective {{.*}} <line:5:3, col:45>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <col:29, col:44>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:37> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:40> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:43> 'int' 3