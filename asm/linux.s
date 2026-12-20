.text
.globl locked_add
locked_add:
    lock addq $1, (%rdi)
    ret

.globl ticket
ticket:
    movl $1, %eax
    lock xaddq %rax, (%rdi)
    ret

.globl cas_increment
cas_increment:
    movq (%rdi), %rax
.Lretry:
    leaq 1(%rax), %rdx
    lock cmpxchgq %rdx, (%rdi)
    jne .Lretry
    ret

.globl full_fence
full_fence:
    mfence
    ret

.section .note.GNU-stack,"",@progbits
