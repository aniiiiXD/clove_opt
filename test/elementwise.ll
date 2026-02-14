; RUN: opt -load-pass-plugin=%builddir/libCloveOpt.so -passes=clove-elementwise-fusion -S < %s | FileCheck %s

; Test: Producer-consumer elementwise loops

define void @elementwise_chain(ptr %A, ptr %B, ptr %C, ptr %D, i64 %n) {
entry:
  br label %loop1.header

; First loop: A[i] = B[i] + C[i]
loop1.header:
  %i1 = phi i64 [ 0, %entry ], [ %i1.next, %loop1.latch ]
  %cmp1 = icmp slt i64 %i1, %n
  br i1 %cmp1, label %loop1.body, label %loop1.exit

loop1.body:
  %ptrB = getelementptr inbounds float, ptr %B, i64 %i1
  %ptrC = getelementptr inbounds float, ptr %C, i64 %i1
  %ptrA = getelementptr inbounds float, ptr %A, i64 %i1
  %valB = load float, ptr %ptrB
  %valC = load float, ptr %ptrC
  %sum = fadd float %valB, %valC
  store float %sum, ptr %ptrA
  br label %loop1.latch

loop1.latch:
  %i1.next = add i64 %i1, 1
  br label %loop1.header

loop1.exit:
  br label %loop2.header

; Second loop: D[i] = A[i] * 2 (reads from A, which was written in loop1)
loop2.header:
  %i2 = phi i64 [ 0, %loop1.exit ], [ %i2.next, %loop2.latch ]
  %cmp2 = icmp slt i64 %i2, %n
  br i1 %cmp2, label %loop2.body, label %loop2.exit

loop2.body:
  %ptrA2 = getelementptr inbounds float, ptr %A, i64 %i2
  %ptrD = getelementptr inbounds float, ptr %D, i64 %i2
  %valA = load float, ptr %ptrA2
  %prod = fmul float %valA, 2.0
  store float %prod, ptr %ptrD
  br label %loop2.latch

loop2.latch:
  %i2.next = add i64 %i2, 1
  br label %loop2.header

loop2.exit:
  ret void
}

; CHECK: @elementwise_chain
; The pass should identify the producer-consumer relationship
