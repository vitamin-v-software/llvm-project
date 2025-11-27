// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target data spread devices(1, 2, 3)\
  range(0:10)\
  chunk_size(4)\
  map(tofrom: A[omp_spread_start-1:omp_spread_size],\
              B[omp_spread_start:omp_spread_size])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:12:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:12:1>
// CHECK-NEXT:    `-OMPTargetDataSpreadDirective {{.*}} <line:6:3, line:10:51>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <line:6:34, col:49>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:42> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:45> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:48> 'int' 3
// CHECK-NEXT:      |-OMPRangeClause {{.*}} <line:7:3, col:13>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:9> 'int' 0
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:11> 'int' 10
// CHECK-NEXT:      |-OMPChunk_sizeClause {{.*}} <line:8:3, col:15>
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:14> 'int' 4
// CHECK-NEXT:      |-OMPMapClause {{.*}} <line:9:3, line:10:50>
// CHECK-NEXT:      | |-ArraySectionExpr {{.*}} <line:9:15, col:51> '<array section type>' lvalue
// CHECK-NEXT:      | | |-ImplicitCastExpr {{.*}} <col:15> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      | | | `-DeclRefExpr {{.*}} <col:15> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:      | | |-BinaryOperator {{.*}} <col:17, col:34> 'int' '-'
// CHECK-NEXT:      | | | |-ImplicitCastExpr {{.*}} <col:17> 'int' <LValueToRValue>
// CHECK-NEXT:      | | | | `-DeclRefExpr {{.*}} <col:17> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      | | | `-IntegerLiteral {{.*}} <col:34> 'int' 1
// CHECK-NEXT:      | | |-ImplicitCastExpr {{.*}} <col:36> 'int' <LValueToRValue>
// CHECK-NEXT:      | | | `-DeclRefExpr {{.*}} <col:36> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      | | `-<<<NULL>>>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <line:10:15, col:49> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:15> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:15> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:17> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:17> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:34> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:34> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>



