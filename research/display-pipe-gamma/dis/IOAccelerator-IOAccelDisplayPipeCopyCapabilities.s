_IOAccelDisplayPipeCopyCapabilities:
0x7FF80D346988 pushq %rbp 
0x7FF80D346989 movq %rsp, %rbp 
0x7FF80D34698C pushq %r14 
0x7FF80D34698E pushq %rbx 
0x7FF80D34698F subq $0x10, %rsp 
0x7FF80D346993 movq $0x4000, -0x20(%rbp) 
0x7FF80D34699B movq $0x0, -0x18(%rbp) 
0x7FF80D3469A3 testq %rdi, %rdi 
0x7FF80D3469A6 je 0x7ff80d346a10 
0x7FF80D3469A8 movq %rdi, %r14 
0x7FF80D3469AB callq _CFGetTypeID 
0x7FF80D3469B0 cmpq 0x36ac5aa9(%rip), %rax ; _kIOAccelDisplayPipeID
0x7FF80D3469B7 jne 0x7ff80d346a10 
0x7FF80D3469B9 movl $0x4000, %edi 
0x7FF80D3469BE movl $0xdf07a1cb, %esi 
0x7FF80D3469C3 callq _malloc_type_malloc 
0x7FF80D3469C8 movq %rax, %rbx 
0x7FF80D3469CB movl 0x14(%r14), %edi 
0x7FF80D3469CF xorl %r14d, %r14d 
0x7FF80D3469D2 leaq -0x20(%rbp), %r9 
0x7FF80D3469D6 movl $0x2, %esi 
0x7FF80D3469DB xorl %edx, %edx 
0x7FF80D3469DD xorl %ecx, %ecx 
0x7FF80D3469DF movq %rax, %r8 
0x7FF80D3469E2 callq _IOConnectCallStructMethod 
0x7FF80D3469E7 testl %eax, %eax 
0x7FF80D3469E9 jne 0x7ff80d346a06 
0x7FF80D3469EB movq 0x32cc39d6(%rip), %rax ; 
0x7FF80D3469F2 movq (%rax), %rsi 
0x7FF80D3469F5 leaq -0x18(%rbp), %rcx 
0x7FF80D3469F9 movq %rbx, %rdi 
0x7FF80D3469FC xorl %edx, %edx 
0x7FF80D3469FE callq _IOCFUnserialize 
0x7FF80D346A03 movq %rax, %r14 
0x7FF80D346A06 movq %rbx, %rdi 
0x7FF80D346A09 callq _free 
0x7FF80D346A0E jmp 0x7ff80d346a13 
0x7FF80D346A10 xorl %r14d, %r14d 
0x7FF80D346A13 movq %r14, %rax 
0x7FF80D346A16 addq $0x10, %rsp 
0x7FF80D346A1A popq %rbx 
0x7FF80D346A1B popq %r14 
0x7FF80D346A1D popq %rbp 
0x7FF80D346A1E retq 
