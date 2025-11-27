// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target update spread devices(1,2,3) \
  nowait\
  to(A[0:10])\
  from(B[0:10])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:11:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:11:1>
// CHECK-NEXT:    |-OMPTargetUpdateSpreadDirective {{.*}} <line:6:3, line:9:16>
// CHECK-NEXT:    | |-OMPDevicesClause {{.*}} <line:6:36, col:49>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:44> 'int' 1
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:46> 'int' 2
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:48> 'int' 3
// CHECK-NEXT:    | |-OMPNowaitClause {{.*}} <line:7:3, line:8:3>
// CHECK-NEXT:    | |-OMPToClause {{.*}} <col:3, col:13>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <col:6, col:12> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:6> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:6> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:8> 'int' 0
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:10> 'int' 10
// CHECK-NEXT:    | |   `-<<<NULL>>>
// CHECK-NEXT:    | |-OMPFromClause {{.*}} <line:9:3, col:15>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <col:8, col:14> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:8> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:8> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:10> 'int' 0
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:12> 'int' 10
// CHECK-NEXT:    | |   `-<<<NULL>>>


