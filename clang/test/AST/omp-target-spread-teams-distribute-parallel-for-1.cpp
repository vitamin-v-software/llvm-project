// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   

void foo() {
  #pragma omp target spread teams distribute parallel for devices (1, 2, 3)
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} {{.*}}:4:1, line:7:1> line:4:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:7:1>
// CHECK-NEXT:    `-OMPTargetSpreadTeamsDistributeParallelForDirective {{.*}} <line:5:3, col:76>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <col:59, col:75>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:68> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:71> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:74> 'int' 3
