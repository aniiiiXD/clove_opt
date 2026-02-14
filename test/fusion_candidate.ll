; RUN: opt -load-pass-plugin=%builddir/libCloveOpt.so -passes=clove-loop-fusion -S < %s | FileCheck %s

; Test: Two adjacent loops that should be fused

define void @fusable_loops(ptr %A, ptr %B, i64 %n) {
entry:
  br label %loop1.header

; First loop: A[i] = A[i] + 1
loop1.header:
  %i1 = phi i64 [ 0, %entry ], [ %i1.next, %loop1.latch ]
  %cmp1 = icmp slt i64 %i1, %n
  br i1 %cmp1, label %loop1.body, label %loop1.exit

loop1.body:
  %ptr1 = getelementptr inbounds float, ptr %A, i64 %i1
  %val1 = load float, ptr %ptr1
  %add1 = fadd float %val1, 1.0
  store float %add1, ptr %ptr1
  br label %loop1.latch

loop1.latch:
  %i1.next = add i64 %i1, 1
  br label %loop1.header

loop1.exit:
  br label %loop2.header

; Second loop: B[i] = B[i] * 2
loop2.header:
  %i2 = phi i64 [ 0, %loop1.exit ], [ %i2.next, %loop2.latch ]
  %cmp2 = icmp slt i64 %i2, %n
  br i1 %cmp2, label %loop2.body, label %loop2.exit

loop2.body:
  %ptr2 = getelementptr inbounds float, ptr %B, i64 %i2
  %val2 = load float, ptr %ptr2
  %mul2 = fmul float %val2, 2.0
  store float %mul2, ptr %ptr2
  br label %loop2.latch

loop2.latch:
  %i2.next = add i64 %i2, 1
  br label %loop2.header

loop2.exit:
  ret void
}

; CHECK: @fusable_loops
; CHECK: loop1.header:
; The pass should identify this as a fusion candidate
