__ZN25IOPresentmentCapabilities20__gatherCapabilitiesEv:
0x7FF812E9C370 cmpq $0x0, 0x20(%rdi) 
0x7FF812E9C375 je 0x7ff812e9c46d 
0x7FF812E9C37B pushq %rbp 
0x7FF812E9C37C movq %rsp, %rbp 
0x7FF812E9C37F pushq %rbx 
0x7FF812E9C380 pushq %rax 
0x7FF812E9C381 movq %rdi, %rbx 
0x7FF812E9C384 movl $0x1, %ecx 
0x7FF812E9C389 xorl %eax, %eax 
0x7FF812E9C38B lock 
0x7FF812E9C38C cmpxchgq %rcx, 0x8(%rdi) 
0x7FF812E9C391 movl $0x81f, %eax 
0x7FF812E9C396 jne 0x7ff812e9c466 
0x7FF812E9C39C movb $0x0, 0x10(%rbx) 
0x7FF812E9C3A0 movq %rbx, %rdi 
0x7FF812E9C3A3 callq __ZN25IOPresentmentCapabilities37__GatherAGDCLogicalDeviceCapabilitiesEv 
0x7FF812E9C3A8 movl %eax, %ecx 
0x7FF812E9C3AA testl %eax, %eax 
0x7FF812E9C3AC jne 0x7ff812e9c447 
0x7FF812E9C3B2 movq %rbx, %rdi 
0x7FF812E9C3B5 callq __ZN25IOPresentmentCapabilities39__GatherAGDCDisplayPipelineCapabilitiesEv 
0x7FF812E9C3BA movl $0x42700000, 0x19c54(%rbx) 
0x7FF812E9C3C4 movl 0x19b40(%rbx), %esi 
0x7FF812E9C3CA movl 0x19b50(%rbx), %edx 
0x7FF812E9C3D0 movl 0x19b54(%rbx), %ecx 
0x7FF812E9C3D6 addl %edx, %ecx 
0x7FF812E9C3D8 xorps %xmm1, %xmm1 
0x7FF812E9C3DB cvtsi2ss %rcx, %xmm1 
0x7FF812E9C3E0 movl 0x19b44(%rbx), %ecx 
0x7FF812E9C3E6 addl %esi, %ecx 
0x7FF812E9C3E8 xorps %xmm0, %xmm0 
0x7FF812E9C3EB cvtsi2ss %rcx, %xmm0 
0x7FF812E9C3F0 movl %eax, %ecx 
0x7FF812E9C3F2 mulss %xmm1, %xmm0 
0x7FF812E9C3F6 ucomiss 0xe06b(%rip), %xmm0 ; 
0x7FF812E9C3FD jbe 0x7ff812e9c439 
0x7FF812E9C3FF movq 0x19b28(%rbx), %rax 
0x7FF812E9C406 testq %rax, %rax 
0x7FF812E9C409 js 0x7ff812e9c415 
0x7FF812E9C40B xorps %xmm1, %xmm1 
0x7FF812E9C40E cvtsi2ss %rax, %xmm1 
0x7FF812E9C413 jmp 0x7ff812e9c42d 
0x7FF812E9C415 movq %rax, %rdi 
0x7FF812E9C418 shrq %rdi 
0x7FF812E9C41B andl $0x1, %eax 
0x7FF812E9C41E orq %rdi, %rax 
0x7FF812E9C421 xorps %xmm1, %xmm1 
0x7FF812E9C424 cvtsi2ss %rax, %xmm1 
0x7FF812E9C429 addss %xmm1, %xmm1 
0x7FF812E9C42D divss %xmm0, %xmm1 
0x7FF812E9C431 movss %xmm1, 0x19c54(%rbx) 
0x7FF812E9C439 movq %rsi, 0x19c58(%rbx) 
0x7FF812E9C440 movq %rdx, 0x19c60(%rbx) 
0x7FF812E9C447 cmpb $0x0, 0x10(%rbx) 
0x7FF812E9C44B jne 0x7ff812e9c39c 
0x7FF812E9C451 xorl %edx, %edx 
0x7FF812E9C453 movl $0x1, %eax 
0x7FF812E9C458 lock 
0x7FF812E9C459 cmpxchgq %rdx, 0x8(%rbx) 
0x7FF812E9C45E movl $0x821, %eax 
0x7FF812E9C463 cmovel %ecx, %eax 
0x7FF812E9C466 addq $0x8, %rsp 
0x7FF812E9C46A popq %rbx 
0x7FF812E9C46B popq %rbp 
0x7FF812E9C46C retq 
0x7FF812E9C46D movl $0x808, %eax 
0x7FF812E9C472 retq 
0x7FF812E9C473 nop 
