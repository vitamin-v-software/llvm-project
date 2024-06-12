// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   

void foo() {
  #pragma omp target spread teams distribute parallel for simd devices (1, 2, 3)
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} {{.*}}:4:1, line:7:1> line:4:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:7:1>
// CHECK-NEXT:    `-OMPTargetSpreadTeamsDistributeParallelForSimdDirective {{.*}} <line:5:3, col:81>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <col:64, col:80>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:73> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:76> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:79> 'int' 3

