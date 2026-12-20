.code
locked_add PROC
    lock add QWORD PTR [rcx], 1
    ret
locked_add ENDP

ticket PROC
    mov eax, 1
    lock xadd QWORD PTR [rcx], rax
    ret
ticket ENDP

cas_increment PROC
    mov rax, [rcx]
again:
    lea rdx, [rax+1]
    lock cmpxchg QWORD PTR [rcx], rdx
    jne again
    ret
cas_increment ENDP

full_fence PROC
    mfence
    ret
full_fence ENDP
END
