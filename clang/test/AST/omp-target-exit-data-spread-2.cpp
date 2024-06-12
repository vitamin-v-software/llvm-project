// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target exit data spread devices(1,2,3) \
  range(1:10)\
  chunk_size(4)\
  nowait\
  map(from: A[omp_spread_start:omp_spread_size],\
          B[omp_spread_start:omp_spread_size])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:13:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:13:1>
// CHECK-NEXT:    |-OMPTargetExitDataSpreadDirective {{.*}} <line:6:3, line:11:47>
// CHECK-NEXT:    | |-OMPDevicesClause {{.*}} <line:6:39, col:52>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:47> 'int' 1
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:49> 'int' 2
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:51> 'int' 3
// CHECK-NEXT:    | |-OMPRangeClause {{.*}} <line:7:3, col:13>
// CHECK-NEXT:    | | |-IntegerLiteral {{.*}} <col:9> 'int' 1
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:11> 'int' 10
// CHECK-NEXT:    | |-OMPChunk_sizeClause {{.*}} <line:8:3, col:15>
// CHECK-NEXT:    | | `-IntegerLiteral {{.*}} <col:14> 'int' 4
// CHECK-NEXT:    | |-OMPNowaitClause {{.*}} <line:9:3, line:10:3>
// CHECK-NEXT:    | |-OMPMapClause {{.*}} <col:3, line:11:46>
// CHECK-NEXT:    | | |-ArraySectionExpr {{.*}} <line:10:13, col:47> '<array section type>' lvalue
// CHECK-NEXT:    | | | |-ImplicitCastExpr {{.*}} <col:13> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | | | | `-DeclRefExpr {{.*}} <col:13> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:    | | | |-ImplicitCastExpr {{.*}} <col:15> 'int' <LValueToRValue>
// CHECK-NEXT:    | | | | `-DeclRefExpr {{.*}} <col:15> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:    | | | |-ImplicitCastExpr {{.*}} <col:32> 'int' <LValueToRValue>
// CHECK-NEXT:    | | | | `-DeclRefExpr {{.*}} <col:32> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:    | | | `-<<<NULL>>>
// CHECK-NEXT:    | | `-ArraySectionExpr {{.*}} <line:11:11, col:45> '<array section type>' lvalue
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:11> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:11> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:13> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:13> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:    | |   |-ImplicitCastExpr {{.*}} <col:30> 'int' <LValueToRValue>
// CHECK-NEXT:    | |   | `-DeclRefExpr {{.*}} <col:30> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:    | |   `-<<<NULL>>>




