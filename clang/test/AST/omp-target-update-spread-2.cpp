// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target update spread devices(1,2,3) \
  range(0:10)\
  chunk_size(4)\
  nowait\
  to(A[omp_spread_start:omp_spread_size])\
  from(B[omp_spread_start:omp_spread_size])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:13:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:13:1>
// CHECK-NEXT:    |-OMPTargetUpdateSpreadDirective {{.*}} <line:6:3, line:11:44>
// CHECK-NEXT:    | |-OMPDevicesClause {{.*}} <line:6:36, col:49>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:44> 'int' 1
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:46> 'int' 2
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:48> 'int' 3
// CHECK-NEXT:    | |-OMPRangeClause {{.*}} <line:7:3, col:13>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:9> 'int' 0
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:11> 'int' 10
// CHECK-NEXT:    | |-OMPChunk_sizeClause {{.*}} <line:8:3, col:15>
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:14> 'int' 4
// CHECK-NEXT:    | |-OMPNowaitClause {{.*}} <line:9:3, line:10:3>
// CHECK-NEXT:    | |-OMPToClause {{.*}} <col:3, col:41>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <col:6, col:40> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:6> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:6> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:8> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:8> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:25> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:25> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:    | |   `-<<<NULL>>>
// CHECK-NEXT:    | |-OMPFromClause {{.*}} <line:11:3, col:43>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <col:8, col:42> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:8> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:8> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:10> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:10> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:27> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:27> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:    | |   `-<<<NULL>>>



