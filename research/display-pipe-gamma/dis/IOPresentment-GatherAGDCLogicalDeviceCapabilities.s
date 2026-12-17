__ZN25IOPresentmentCapabilities37__GatherAGDCLogicalDeviceCapabilitiesEv:
0x7FF812E9E81A pushq %rbp 
0x7FF812E9E81B movq %rsp, %rbp 
0x7FF812E9E81E pushq %r15 
0x7FF812E9E820 pushq %r14 
0x7FF812E9E822 pushq %r12 
0x7FF812E9E824 pushq %rbx 
0x7FF812E9E825 subq $0x30, %rsp 
0x7FF812E9E829 movq 0x20(%rdi), %r15 
0x7FF812E9E82D movl $0x808, %r14d 
0x7FF812E9E833 testq %r15, %r15 
0x7FF812E9E836 je 0x7ff812e9e9cc 
0x7FF812E9E83C movq %rdi, %rbx 
0x7FF812E9E83F movl $0x0, 0x19c78(%rdi) 
0x7FF812E9E849 cmpl $0x0, 0x10(%r15) 
0x7FF812E9E84E je 0x7ff812e9e9cc 
0x7FF812E9E854 leaq -0x28(%rbp), %r12 
0x7FF812E9E858 movq $0xb0, (%r12) 
0x7FF812E9E860 xorps %xmm0, %xmm0 
0x7FF812E9E863 movups %xmm0, 0x19b90(%rbx) 
0x7FF812E9E86A movups %xmm0, 0x19b80(%rbx) 
0x7FF812E9E871 movups %xmm0, 0x19b70(%rbx) 
0x7FF812E9E878 movups %xmm0, 0x19b60(%rbx) 
0x7FF812E9E87F movups %xmm0, 0x19b50(%rbx) 
0x7FF812E9E886 movups %xmm0, 0x19b40(%rbx) 
0x7FF812E9E88D movups %xmm0, 0x19b30(%rbx) 
0x7FF812E9E894 movups %xmm0, 0x19b20(%rbx) 
0x7FF812E9E89B movups %xmm0, 0x19b10(%rbx) 
0x7FF812E9E8A2 movups %xmm0, 0x19b00(%rbx) 
0x7FF812E9E8A9 leaq 0x2c(%rbx), %r14 
0x7FF812E9E8AD movl $0x3fc, %esi 
0x7FF812E9E8B2 movq %r14, %rdi 
0x7FF812E9E8B5 callq ___bzero 
0x7FF812E9E8BA movl 0x50(%r15), %eax 
0x7FF812E9E8BE movl %eax, 0x2c(%rbx) 
0x7FF812E9E8C1 movl 0x20(%r15), %edi 
0x7FF812E9E8C5 movq %r12, 0x18(%rsp) 
0x7FF812E9E8CA movq %r14, 0x10(%rsp) 
0x7FF812E9E8CF xorps %xmm0, %xmm0 
0x7FF812E9E8D2 movups %xmm0, (%rsp) 
0x7FF812E9E8D6 movl $0xb0, %r9d 
0x7FF812E9E8DC movl $0x921, %esi 
0x7FF812E9E8E1 xorl %edx, %edx 
0x7FF812E9E8E3 movq %r14, %r8 
0x7FF812E9E8E6 xorl %ecx, %ecx 
0x7FF812E9E8E8 callq _IOConnectCallMethod 
0x7FF812E9E8ED movl $0x80e, %r14d 
0x7FF812E9E8F3 testl %eax, %eax 
0x7FF812E9E8F5 jne 0x7ff812e9e9cc 
0x7FF812E9E8FB cmpq $0x0, -0x28(%rbp) 
0x7FF812E9E900 je 0x7ff812e9e9cc 
0x7FF812E9E906 movups 0x3c(%rbx), %xmm0 
0x7FF812E9E90A movups %xmm0, 0x19b0c(%rbx) 
0x7FF812E9E911 movq 0x4c(%rbx), %rax 
0x7FF812E9E915 movq %rax, 0x19b1c(%rbx) 
0x7FF812E9E91C movl 0x54(%rbx), %eax 
0x7FF812E9E91F movl %eax, 0x19b24(%rbx) 
0x7FF812E9E925 movups 0x58(%rbx), %xmm0 
0x7FF812E9E929 movups %xmm0, 0x19b28(%rbx) 
0x7FF812E9E930 movq 0x68(%rbx), %rax 
0x7FF812E9E934 movq %rax, 0x19b38(%rbx) 
0x7FF812E9E93B movups 0x70(%rbx), %xmm0 
0x7FF812E9E93F movups %xmm0, 0x19b40(%rbx) 
0x7FF812E9E946 movups 0x80(%rbx), %xmm0 
0x7FF812E9E94D movups %xmm0, 0x19b50(%rbx) 
0x7FF812E9E954 movups 0x90(%rbx), %xmm0 
0x7FF812E9E95B movups %xmm0, 0x19b60(%rbx) 
0x7FF812E9E962 movups 0xa0(%rbx), %xmm0 
0x7FF812E9E969 movups %xmm0, 0x19b70(%rbx) 
0x7FF812E9E970 movq 0xb0(%rbx), %rax 
0x7FF812E9E977 movq %rax, 0x19b80(%rbx) 
0x7FF812E9E97E movq 0xb8(%rbx), %rax 
0x7FF812E9E985 movq %rax, 0x19b88(%rbx) 
0x7FF812E9E98C movl 0xc0(%rbx), %eax 
0x7FF812E9E992 movl %eax, 0x19b90(%rbx) 
0x7FF812E9E998 movzwl 0xc4(%rbx), %eax 
0x7FF812E9E99F movw %ax, 0x19b94(%rbx) 
0x7FF812E9E9A6 movzwl 0xc6(%rbx), %eax 
0x7FF812E9E9AD movw %ax, 0x19b9a(%rbx) 
0x7FF812E9E9B4 xorl %r14d, %r14d 
0x7FF812E9E9B7 testb $0x1, 0x34(%rbx) 
0x7FF812E9E9BB je 0x7ff812e9e9cc 
0x7FF812E9E9BD movq 0xd0(%rbx), %rsi 
0x7FF812E9E9C4 movq %rbx, %rdi 
0x7FF812E9E9C7 callq __ZN25IOPresentmentCapabilities28__GatherAGDCLinkCapabilitiesE19AGDCStreamAddress_t 
0x7FF812E9E9CC movl %r14d, %eax 
0x7FF812E9E9CF addq $0x30, %rsp 
0x7FF812E9E9D3 popq %rbx 
0x7FF812E9E9D4 popq %r12 
0x7FF812E9E9D6 popq %r14 
0x7FF812E9E9D8 popq %r15 
0x7FF812E9E9DA popq %rbp 
0x7FF812E9E9DB retq 
