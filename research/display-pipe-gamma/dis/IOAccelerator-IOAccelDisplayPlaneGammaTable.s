_IOAccelDisplayPlaneGammaTable:
0x7FF80D3474DD pushq %rbp 
0x7FF80D3474DE movq %rsp, %rbp 
0x7FF80D3474E1 pushq %r15 
0x7FF80D3474E3 pushq %r14 
0x7FF80D3474E5 pushq %r13 
0x7FF80D3474E7 pushq %r12 
0x7FF80D3474E9 pushq %rbx 
0x7FF80D3474EA subq $0x18, %rsp 
0x7FF80D3474EE movss %xmm1, -0x34(%rbp) 
0x7FF80D3474F3 movss %xmm0, -0x2c(%rbp) 
0x7FF80D3474F8 movl %esi, -0x30(%rbp) 
0x7FF80D3474FB testq %rdi, %rdi 
0x7FF80D3474FE je 0x7ff80d3475db 
0x7FF80D347504 movq %r9, %rbx 
0x7FF80D347507 movq %r8, %r14 
0x7FF80D34750A movq %rcx, %r15 
0x7FF80D34750D movq %rdx, %r12 
0x7FF80D347510 movq %rdi, %r13 
0x7FF80D347513 callq _CFGetTypeID 
0x7FF80D347518 cmpq $0x20000, %rbx 
0x7FF80D34751F ja 0x7ff80d3475db 
0x7FF80D347525 cmpq 0x36ac4f34(%rip), %rax ; _kIOAccelDisplayPipeID
0x7FF80D34752C jne 0x7ff80d3475db 
0x7FF80D347532 movq %rbx, %rdi 
0x7FF80D347535 shlq $0x4, %rdi 
0x7FF80D347539 addq $0x18, %rdi 
0x7FF80D34753D movl $0x9b4a9f1a, %esi 
0x7FF80D347542 movq %rdi, -0x40(%rbp) 
0x7FF80D347546 callq _malloc_type_malloc 
0x7FF80D34754B movl 0x50(%r13), %ecx 
0x7FF80D34754F movl %ecx, (%rax) 
0x7FF80D347551 movss -0x2c(%rbp), %xmm0 
0x7FF80D347556 movss %xmm0, 0x10(%rax) 
0x7FF80D34755B movss -0x34(%rbp), %xmm0 
0x7FF80D347560 movss %xmm0, 0x14(%rax) 
0x7FF80D347565 movl %ebx, 0x8(%rax) 
0x7FF80D347568 movl -0x30(%rbp), %ecx 
0x7FF80D34756B movl %ecx, 0x4(%rax) 
0x7FF80D34756E testq %rbx, %rbx 
0x7FF80D347571 je 0x7ff80d3475af 
0x7FF80D347573 movq %rax, %rdx 
0x7FF80D347576 addq $0x24, %rdx 
0x7FF80D34757A xorl %ecx, %ecx 
0x7FF80D34757C movss (%r12,%rcx,4), %xmm0 
0x7FF80D347582 movss %xmm0, -0xc(%rdx) 
0x7FF80D347587 movss (%r15,%rcx,4), %xmm0 
0x7FF80D34758D movss %xmm0, -0x8(%rdx) 
0x7FF80D347592 movss (%r14,%rcx,4), %xmm0 
0x7FF80D347598 movss %xmm0, -0x4(%rdx) 
0x7FF80D34759D movl $0x0, (%rdx) 
0x7FF80D3475A3 incq %rcx 
0x7FF80D3475A6 addq $0x10, %rdx 
0x7FF80D3475AA cmpq %rcx, %rbx 
0x7FF80D3475AD jne 0x7ff80d34757c 
0x7FF80D3475AF movl 0x14(%r13), %edi 
0x7FF80D3475B3 movl $0x5, %esi 
0x7FF80D3475B8 movq %rax, %r14 
0x7FF80D3475BB movq %rax, %rdx 
0x7FF80D3475BE movq -0x40(%rbp), %rcx 
0x7FF80D3475C2 xorl %r8d, %r8d 
0x7FF80D3475C5 xorl %r9d, %r9d 
0x7FF80D3475C8 callq _IOConnectCallStructMethod 
0x7FF80D3475CD movl %eax, %ebx 
0x7FF80D3475CF movq %r14, %rdi 
0x7FF80D3475D2 callq _free 
0x7FF80D3475D7 movl %ebx, %eax 
0x7FF80D3475D9 jmp 0x7ff80d3475e0 
0x7FF80D3475DB movl $0xe00002c2, %eax 
0x7FF80D3475E0 addq $0x18, %rsp 
0x7FF80D3475E4 popq %rbx 
0x7FF80D3475E5 popq %r12 
0x7FF80D3475E7 popq %r13 
0x7FF80D3475E9 popq %r14 
0x7FF80D3475EB popq %r15 
0x7FF80D3475ED popq %rbp 
0x7FF80D3475EE retq 
