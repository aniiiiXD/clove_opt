; RUN: opt -load-pass-plugin=%builddir/libCloveOpt.so -passes=clove-memory-opt -S < %s | FileCheck %s

; Test: Reduction pattern detection

define float @sum_reduction(ptr %A, i64 %n) {
entry:
  br label %loop.header

loop.header:
  %i = phi i64 [ 0, %entry ], [ %i.next, %loop.latch ]
  %sum = phi float [ 0.0, %entry ], [ %sum.next, %loop.latch ]
  %cmp = icmp slt i64 %i, %n
  br i1 %cmp, label %loop.body, label %loop.exit

loop.body:
  %ptr = getelementptr inbounds float, ptr %A, i64 %i
  %val = load float, ptr %ptr
  %sum.next = fadd float %sum, %val
  br label %loop.latch

loop.latch:
  %i.next = add i64 %i, 1
  br label %loop.header

loop.exit:
  ret float %sum
}

; CHECK: @sum_reduction
; CHECK: !clove.reduction

; Dot product reduction
define float @dot_product(ptr %A, ptr %B, i64 %n) {
entry:
  br label %loop.header

loop.header:
  %i = phi i64 [ 0, %entry ], [ %i.next, %loop.latch ]
  %dot = phi float [ 0.0, %entry ], [ %dot.next, %loop.latch ]
  %cmp = icmp slt i64 %i, %n
  br i1 %cmp, label %loop.body, label %loop.exit

loop.body:
  %ptrA = getelementptr inbounds float, ptr %A, i64 %i
  %ptrB = getelementptr inbounds float, ptr %B, i64 %i
  %valA = load float, ptr %ptrA
  %valB = load float, ptr %ptrB
  %prod = fmul float %valA, %valB
  %dot.next = fadd float %dot, %prod
  br label %loop.latch

loop.latch:
  %i.next = add i64 %i, 1
  br label %loop.header

loop.exit:
  ret float %dot
}

; CHECK: @dot_product
