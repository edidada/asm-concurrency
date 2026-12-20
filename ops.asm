bits 64
section .text
%ifidn __OUTPUT_FORMAT__, win64
  %define ptr1 rcx
%else
  %define ptr1 rdi
%endif

%macro function 1
%ifidn __OUTPUT_FORMAT__, macho64
  global _%1
  _%1:
%else
  global %1
  %1:
%endif
%endmacro

function locked_add
    lock add qword [ptr1], 1
    ret

function ticket
    mov eax, 1
    lock xadd [ptr1], rax
    ret

function cas_increment
    mov rax, [ptr1]
.retry:
    lea rdx, [rax+1]
    lock cmpxchg [ptr1], rdx
    jne .retry             ; failure refreshed RAX
    ret

function full_fence
    mfence
    ret

%ifidn __OUTPUT_FORMAT__, elf64
section .note.GNU-stack noalloc noexec nowrite progbits
%endif
