_IOAccelDisplayPipeTransactionSetPipePreGammaTable:
0x7FF80D347690 pushq %rbp 
0x7FF80D347691 movq %rsp, %rbp 
0x7FF80D347694 pushq %r15 
0x7FF80D347696 pushq %r14 
0x7FF80D347698 pushq %r13 
0x7FF80D34769A pushq %r12 
0x7FF80D34769C pushq %rbx 
0x7FF80D34769D subq $0x18, %rsp 
0x7FF80D3476A1 movss %xmm1, -0x30(%rbp) 
0x7FF80D3476A6 movss %xmm0, -0x2c(%rbp) 
0x7FF80D3476AB testq %rdi, %rdi 
0x7FF80D3476AE je 0x7ff80d34778f 
0x7FF80D3476B4 movq %r8, %rbx 
0x7FF80D3476B7 movq %rcx, %r14 
0x7FF80D3476BA movq %rdx, %r15 
0x7FF80D3476BD movq %rsi, %r13 
0x7FF80D3476C0 movq %rdi, %r12 
0x7FF80D3476C3 callq _CFGetTypeID 
0x7FF80D3476C8 cmpq $0x20000, %rbx 
0x7FF80D3476CF ja 0x7ff80d34778f 
0x7FF80D3476D5 cmpq 0x36ac4d84(%rip), %rax ; _kIOAccelDisplayPipeID
0x7FF80D3476DC jne 0x7ff80d34778f 
0x7FF80D3476E2 movq %rbx, %rdi 
0x7FF80D3476E5 shlq $0x4, %rdi 
0x7FF80D3476E9 addq $0x18, %rdi 
0x7FF80D3476ED movl $0xd5c66cd2, %esi 
0x7FF80D3476F2 movq %rdi, -0x38(%rbp) 
0x7FF80D3476F6 callq _malloc_type_malloc 
0x7FF80D3476FB movl 0x50(%r12), %ecx 
0x7FF80D347700 movl %ecx, (%rax) 
0x7FF80D347702 movss -0x2c(%rbp), %xmm0 
0x7FF80D347707 movss %xmm0, 0x10(%rax) 
0x7FF80D34770C movss -0x30(%rbp), %xmm0 
0x7FF80D347711 movss %xmm0, 0x14(%rax) 
0x7FF80D347716 movl %ebx, 0x8(%rax) 
0x7FF80D347719 movl $0x0, 0x4(%rax) 
0x7FF80D347720 testq %rbx, %rbx 
0x7FF80D347723 je 0x7ff80d347762 
0x7FF80D347725 movq %rax, %rdx 
0x7FF80D347728 addq $0x24, %rdx 
0x7FF80D34772C xorl %ecx, %ecx 
0x7FF80D34772E movss (%r13,%rcx,4), %xmm0 
0x7FF80D347735 movss %xmm0, -0xc(%rdx) 
0x7FF80D34773A movss (%r15,%rcx,4), %xmm0 
0x7FF80D347740 movss %xmm0, -0x8(%rdx) 
0x7FF80D347745 movss (%r14,%rcx,4), %xmm0 
0x7FF80D34774B movss %xmm0, -0x4(%rdx) 
0x7FF80D347750 movl $0x0, (%rdx) 
0x7FF80D347756 incq %rcx 
0x7FF80D347759 addq $0x10, %rdx 
0x7FF80D34775D cmpq %rcx, %rbx 
0x7FF80D347760 jne 0x7ff80d34772e 
0x7FF80D347762 movl 0x14(%r12), %edi 
0x7FF80D347767 movl $0x6, %esi 
0x7FF80D34776C movq %rax, %r14 
0x7FF80D34776F movq %rax, %rdx 
0x7FF80D347772 movq -0x38(%rbp), %rcx 
0x7FF80D347776 xorl %r8d, %r8d 
0x7FF80D347779 xorl %r9d, %r9d 
0x7FF80D34777C callq _IOConnectCallStructMethod 
0x7FF80D347781 movl %eax, %ebx 
0x7FF80D347783 movq %r14, %rdi 
0x7FF80D347786 callq _free 
0x7FF80D34778B movl %ebx, %eax 
0x7FF80D34778D jmp 0x7ff80d347794 
0x7FF80D34778F movl $0xe00002c2, %eax 
0x7FF80D347794 addq $0x18, %rsp 
0x7FF80D347798 popq %rbx 
0x7FF80D347799 popq %r12 
0x7FF80D34779B popq %r13 
0x7FF80D34779D popq %r14 
0x7FF80D34779F popq %r15 
0x7FF80D3477A1 popq %rbp 
0x7FF80D3477A2 retq 
