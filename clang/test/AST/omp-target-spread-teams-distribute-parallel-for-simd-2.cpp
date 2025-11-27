// RUN: %clang_cc1 -triple x86_64-unknown-unknown -fopenmp -ast-dump %s \
// RUN: | FileCheck %s   
int A[10];
int B[10];
void foo() {
  #pragma omp target spread teams distribute parallel for simd devices (1, 2, 3)\
  spread_schedule(static,4)\
  num_teams(2)\
  map(to: A[omp_spread_start:omp_spread_size])\
  map(from: B[omp_spread_start:omp_spread_size])\
  nowait\
  depend(in:A[omp_spread_start:omp_spread_size]) depend(out:B[omp_spread_start:omp_spread_size])
   for (int i = 0 ; i < 10; i++) { }
}

// CHECK:`-FunctionDecl {{.*}} <line:5:1, line:14:1> line:5:6 foo 'void ()'
// CHECK-NEXT:  `-CompoundStmt {{.*}} <col:12, line:14:1>
// CHECK-NEXT:    `-OMPTargetSpreadTeamsDistributeParallelForSimdDirective {{.*}} <line:6:3, line:12:97>
// CHECK-NEXT:      |-OMPDevicesClause {{.*}} <line:6:64, col:80>
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:73> 'int' 1
// CHECK-NEXT:      | |-IntegerLiteral {{.*}} <col:76> 'int' 2
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:79> 'int' 3
// CHECK-NEXT:      |-OMPSpread_scheduleClause {{.*}} <line:7:3, col:27>
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:26> 'int' 4
// CHECK-NEXT:      |-OMPNum_teamsClause {{.*}} <line:8:3, col:14>
// CHECK-NEXT:      | `-IntegerLiteral {{.*}} <col:13> 'int' 2
// CHECK-NEXT:      |-OMPMapClause {{.*}} <line:9:3, col:46>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <col:11, col:45> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:11> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:11> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:13> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:13> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:30> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:30> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>
// CHECK-NEXT:      |-OMPMapClause {{.*}} <line:10:3, col:48>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <col:13, col:47> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:13> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:13> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:15> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:15> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:32> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:32> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>
// CHECK-NEXT:      |-OMPNowaitClause {{.*}} <line:11:3, line:12:3>
// CHECK-NEXT:      |-OMPDependClause {{.*}} <col:3, col:48>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <col:13, col:47> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:13> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:13> 'int[10]' lvalue Var {{.*}} 'A' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:15> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:15> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:32> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:32> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>
// CHECK-NEXT:      |-OMPDependClause {{.*}} <col:50, col:96>
// CHECK-NEXT:      | `-ArraySectionExpr {{.*}} <col:61, col:95> '<array section type>' lvalue
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:61> 'int *' <ArrayToPointerDecay>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:61> 'int[10]' lvalue Var {{.*}} 'B' 'int[10]'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:63> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:63> 'int' lvalue Var {{.*}} 'omp_spread_start' 'int'
// CHECK-NEXT:      |   |-ImplicitCastExpr {{.*}} <col:80> 'int' <LValueToRValue>
// CHECK-NEXT:      |   | `-DeclRefExpr {{.*}} <col:80> 'int' lvalue Var {{.*}} 'omp_spread_size' 'int'
// CHECK-NEXT:      |   `-<<<NULL>>>


