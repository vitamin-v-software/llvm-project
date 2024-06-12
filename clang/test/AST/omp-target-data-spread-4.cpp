// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
void foo() {
  #pragma omp target data spread devices(1, 2, 3)\
  range(0:10)\
  chunk_size(4)\
  map(to: A[omp_spread_start:omp_spread_size])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:4:1, line:10:1> line:4:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:10:1>
// CHECK-NEXT:    `-OMPTargetDataSpreadDirective {{.*}} <line:5:3, line:8:47>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <line:5:34, col:49>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:42> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:45> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:48> 'int' 3
// CHECK-NEXT:      |-OMPRangeClause {{.*}} <line:6:3, col:13>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:9> 'int' 0
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:11> 'int' 10
// CHECK-NEXT:      |-OMPChunk_sizeClause {{.*}} <line:7:3, col:15>
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:14> 'int' 4
// CHECK-NEXT:      |-OMPMapClause {{.*}} <line:8:3, col:46>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <col:11, col:45> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:11> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:11> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:13> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:13> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:30> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:30> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>


