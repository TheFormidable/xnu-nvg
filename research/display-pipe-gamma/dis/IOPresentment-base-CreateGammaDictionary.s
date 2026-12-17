__ZN25IOPresentmentCapabilities34IOPresentmentCreateGammaDictionaryEjjP9__CFArray:
0x7FF812E9D9CE pushq %rbp 
0x7FF812E9D9CF movq %rsp, %rbp 
0x7FF812E9D9D2 pushq %r15 
0x7FF812E9D9D4 pushq %r14 
0x7FF812E9D9D6 pushq %rbx 
0x7FF812E9D9D7 pushq %rax 
0x7FF812E9D9D8 movq %rdi, %r15 
0x7FF812E9D9DB cmpl %esi, 0x428(%rdi) 
0x7FF812E9D9E1 jbe 0x7ff812e9da29 
0x7FF812E9D9E3 movq %rcx, %r14 
0x7FF812E9D9E6 movq 0x2d16c9db(%rip), %rax ; 
0x7FF812E9D9ED movq (%rax), %rdi 
0x7FF812E9D9F0 movq 0x2d16ccc1(%rip), %rdx ; 
0x7FF812E9D9F7 movq 0x2d16ccca(%rip), %rcx ; 
0x7FF812E9D9FE xorl %esi, %esi 
0x7FF812E9DA00 callq _CFDictionaryCreateMutable 
0x7FF812E9DA05 testq %rax, %rax 
0x7FF812E9DA08 je 0x7ff812e9da3c 
0x7FF812E9DA0A movq %rax, %rbx 
0x7FF812E9DA0D xorl %esi, %esi 
0x7FF812E9DA0F movq %rax, %rdx 
0x7FF812E9DA12 callq __ZN25IOPresentmentCapabilities34IOPresentmentSetFlagsForDictionaryEyP14__CFDictionary 
0x7FF812E9DA17 testq %r14, %r14 
0x7FF812E9DA1A je 0x7ff812e9da51 
0x7FF812E9DA1C movq %r14, %rdi 
0x7FF812E9DA1F movq %rbx, %rsi 
0x7FF812E9DA22 callq _CFArrayAppendValue 
0x7FF812E9DA27 jmp 0x7ff812e9da51 
0x7FF812E9DA29 movq 0x18(%r15), %rdi 
0x7FF812E9DA2D testq %rdi, %rdi 
0x7FF812E9DA30 je 0x7ff812e9da4f 
0x7FF812E9DA32 movq (%rdi), %rax 
0x7FF812E9DA35 movl $0x10, %esi 
0x7FF812E9DA3A jmp 0x7ff812e9da4d 
0x7FF812E9DA3C movq 0x18(%r15), %rdi 
0x7FF812E9DA40 testq %rdi, %rdi 
0x7FF812E9DA43 je 0x7ff812e9da4f 
0x7FF812E9DA45 movq (%rdi), %rax 
0x7FF812E9DA48 movl $0x800, %esi 
0x7FF812E9DA4D callq *(%rax) 
0x7FF812E9DA4F xorl %ebx, %ebx 
0x7FF812E9DA51 movq %rbx, %rax 
0x7FF812E9DA54 addq $0x8, %rsp 
0x7FF812E9DA58 popq %rbx 
0x7FF812E9DA59 popq %r14 
0x7FF812E9DA5B popq %r15 
0x7FF812E9DA5D popq %rbp 
0x7FF812E9DA5E retq 
0x7FF812E9DA5F nop 
