_IOAccelDisplayPipeTransactionSetPipePostGammaTable:
0x7FF80D3477A3 pushq %rbp 
0x7FF80D3477A4 movq %rsp, %rbp 
0x7FF80D3477A7 pushq %r15 
0x7FF80D3477A9 pushq %r14 
0x7FF80D3477AB pushq %r13 
0x7FF80D3477AD pushq %r12 
0x7FF80D3477AF pushq %rbx 
0x7FF80D3477B0 subq $0x18, %rsp 
0x7FF80D3477B4 movss %xmm1, -0x30(%rbp) 
0x7FF80D3477B9 movss %xmm0, -0x2c(%rbp) 
0x7FF80D3477BE testq %rdi, %rdi 
0x7FF80D3477C1 je 0x7ff80d3478a2 
0x7FF80D3477C7 movq %r8, %rbx 
0x7FF80D3477CA movq %rcx, %r14 
0x7FF80D3477CD movq %rdx, %r15 
0x7FF80D3477D0 movq %rsi, %r13 
0x7FF80D3477D3 movq %rdi, %r12 
0x7FF80D3477D6 callq _CFGetTypeID 
0x7FF80D3477DB cmpq $0x20000, %rbx 
0x7FF80D3477E2 ja 0x7ff80d3478a2 
0x7FF80D3477E8 cmpq 0x36ac4c71(%rip), %rax ; _kIOAccelDisplayPipeID
0x7FF80D3477EF jne 0x7ff80d3478a2 
0x7FF80D3477F5 movq %rbx, %rdi 
0x7FF80D3477F8 shlq $0x4, %rdi 
0x7FF80D3477FC addq $0x18, %rdi 
0x7FF80D347800 movl $0xcc32b89c, %esi 
0x7FF80D347805 movq %rdi, -0x38(%rbp) 
0x7FF80D347809 callq _malloc_type_malloc 
0x7FF80D34780E movl 0x50(%r12), %ecx 
0x7FF80D347813 movl %ecx, (%rax) 
0x7FF80D347815 movss -0x2c(%rbp), %xmm0 
0x7FF80D34781A movss %xmm0, 0x10(%rax) 
0x7FF80D34781F movss -0x30(%rbp), %xmm0 
0x7FF80D347824 movss %xmm0, 0x14(%rax) 
0x7FF80D347829 movl %ebx, 0x8(%rax) 
0x7FF80D34782C movl $0x0, 0x4(%rax) 
0x7FF80D347833 testq %rbx, %rbx 
0x7FF80D347836 je 0x7ff80d347875 
0x7FF80D347838 movq %rax, %rdx 
0x7FF80D34783B addq $0x24, %rdx 
0x7FF80D34783F xorl %ecx, %ecx 
0x7FF80D347841 movss (%r13,%rcx,4), %xmm0 
0x7FF80D347848 movss %xmm0, -0xc(%rdx) 
0x7FF80D34784D movss (%r15,%rcx,4), %xmm0 
0x7FF80D347853 movss %xmm0, -0x8(%rdx) 
0x7FF80D347858 movss (%r14,%rcx,4), %xmm0 
0x7FF80D34785E movss %xmm0, -0x4(%rdx) 
0x7FF80D347863 movl $0x0, (%rdx) 
0x7FF80D347869 incq %rcx 
0x7FF80D34786C addq $0x10, %rdx 
0x7FF80D347870 cmpq %rcx, %rbx 
0x7FF80D347873 jne 0x7ff80d347841 
0x7FF80D347875 movl 0x14(%r12), %edi 
0x7FF80D34787A movl $0x7, %esi 
0x7FF80D34787F movq %rax, %r14 
0x7FF80D347882 movq %rax, %rdx 
0x7FF80D347885 movq -0x38(%rbp), %rcx 
0x7FF80D347889 xorl %r8d, %r8d 
0x7FF80D34788C xorl %r9d, %r9d 
0x7FF80D34788F callq _IOConnectCallStructMethod 
0x7FF80D347894 movl %eax, %ebx 
0x7FF80D347896 movq %r14, %rdi 
0x7FF80D347899 callq _free 
0x7FF80D34789E movl %ebx, %eax 
0x7FF80D3478A0 jmp 0x7ff80d3478a7 
0x7FF80D3478A2 movl $0xe00002c2, %eax 
0x7FF80D3478A7 addq $0x18, %rsp 
0x7FF80D3478AB popq %rbx 
0x7FF80D3478AC popq %r12 
0x7FF80D3478AE popq %r13 
0x7FF80D3478B0 popq %r14 
0x7FF80D3478B2 popq %r15 
0x7FF80D3478B4 popq %rbp 
0x7FF80D3478B5 retq 
