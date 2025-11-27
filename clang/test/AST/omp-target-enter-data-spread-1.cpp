// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target enter data spread devices(1,2,3) \
  nowait\
  map(to: A[0:10],\
          B[0:10])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:11:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:11:1>
// CHECK-NEXT:    |-OMPTargetEnterDataSpreadDirective {{.*}} <line:6:3, line:9:19>
// CHECK-NEXT:    | |-OMPDevicesClause {{.*}} <line:6:40, col:53>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:48> 'int' 1
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:50> 'int' 2
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:52> 'int' 3
// CHECK-NEXT:    | |-OMPNowaitClause {{.*}} <line:7:3, line:8:3>
// CHECK-NEXT:    | |-OMPMapClause {{.*}} <col:3, line:9:18>
// CHECK-NEXT:    | | |-ArraySectionExpr {{.*}} <line:8:11, col:17> '<array section type>' lvalue
// CHECK-NEXT:    | | | |-ImplicitCastExpr {{.*}} <col:11> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | | | | `-DeclRefExpr {{.*}} <col:11> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:    | | | |-IntegerLiteral {{.*}} <col:13> 'int' 0
// CHECK-NEXT:    | | | |-IntegerLiteral {{.*}} <col:15> 'int' 10
// CHECK-NEXT:    | | | `-<<<NULL>>>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <line:9:11, col:17> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:11> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:11> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:13> 'int' 0
// CHECK-NEXT:    | |   |-IntegerLiteral {{.*}} <col:15> 'int' 10
// CHECK-NEXT:    | |   `-<<<NULL>>>

