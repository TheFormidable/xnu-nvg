__ZN35IOPresentmentTransactionDisplayPipe43DisplayPipeTransactionSetPipePostGammaTableEv:
0x7FF812E9B8AC pushq %rbp 
0x7FF812E9B8AD movq %rsp, %rbp 
0x7FF812E9B8B0 pushq %r15 
0x7FF812E9B8B2 pushq %r14 
0x7FF812E9B8B4 pushq %r13 
0x7FF812E9B8B6 pushq %r12 
0x7FF812E9B8B8 pushq %rbx 
0x7FF812E9B8B9 pushq %rax 
0x7FF812E9B8BA cmpq $0x0, 0x78(%rdi) 
0x7FF812E9B8BF je 0x7ff812e9b9a4 
0x7FF812E9B8C5 movq %rdi, %r14 
0x7FF812E9B8C8 andb $0x7f, 0x88(%rdi) 
0x7FF812E9B8CF movq 0x1b0(%rdi), %rax 
0x7FF812E9B8D6 xorl %r13d, %r13d 
0x7FF812E9B8D9 testq %rax, %rax 
0x7FF812E9B8DC je 0x7ff812e9b9aa 
0x7FF812E9B8E2 cmpl $0x0, 0x1a8(%r14) 
0x7FF812E9B8EA je 0x7ff812e9b9aa 
0x7FF812E9B8F0 movl 0x4(%rax), %r12d 
0x7FF812E9B8F4 leal -0x1(%r12), %eax 
0x7FF812E9B8F9 movl $0x41, %r13d 
0x7FF812E9B8FF cmpl $0x7fff, %eax 
0x7FF812E9B904 ja 0x7ff812e9b9aa 
0x7FF812E9B90A shlq $0x2, %r12 
0x7FF812E9B90E movabsq $0x100004052888210, %r13 
0x7FF812E9B918 movq %r12, %rdi 
0x7FF812E9B91B movq %r13, %rsi 
0x7FF812E9B91E callq _malloc_type_malloc 
0x7FF812E9B923 movq %rax, %rbx 
0x7FF812E9B926 movq %r12, %rdi 
0x7FF812E9B929 movq %r13, %rsi 
0x7FF812E9B92C callq _malloc_type_malloc 
0x7FF812E9B931 movq %rax, %r15 
0x7FF812E9B934 movq %r12, %rdi 
0x7FF812E9B937 movq %r13, %rsi 
0x7FF812E9B93A callq _malloc_type_malloc 
0x7FF812E9B93F movq %rax, %r12 
0x7FF812E9B942 testq %rbx, %rbx 
0x7FF812E9B945 setne %al 
0x7FF812E9B948 testq %r15, %r15 
0x7FF812E9B94B setne %cl 
0x7FF812E9B94E andb %al, %cl 
0x7FF812E9B950 testq %r12, %r12 
0x7FF812E9B953 setne %al 
0x7FF812E9B956 andb %cl, %al 
0x7FF812E9B958 cmpb $0x1, %al 
0x7FF812E9B95A jne 0x7ff812e9b9bc 
0x7FF812E9B95C movq 0x1b0(%r14), %rax 
0x7FF812E9B963 movl 0x4(%rax), %r8d 
0x7FF812E9B967 testq %r8, %r8 
0x7FF812E9B96A je 0x7ff812e9b9c9 
0x7FF812E9B96C leaq (,%r8,4), %rcx 
0x7FF812E9B974 xorl %edx, %edx 
0x7FF812E9B976 movss 0x14(%rax,%rdx,4), %xmm0 
0x7FF812E9B97C movss %xmm0, (%rbx,%rdx) 
0x7FF812E9B981 movss 0x18(%rax,%rdx,4), %xmm0 
0x7FF812E9B987 movss %xmm0, (%r15,%rdx) 
0x7FF812E9B98D movss 0x1c(%rax,%rdx,4), %xmm0 
0x7FF812E9B993 movss %xmm0, (%r12,%rdx) 
0x7FF812E9B999 addq $0x4, %rdx 
0x7FF812E9B99D cmpq %rdx, %rcx 
0x7FF812E9B9A0 jne 0x7ff812e9b976 
0x7FF812E9B9A2 jmp 0x7ff812e9b9cc 
0x7FF812E9B9A4 movl $0x808, %r13d 
0x7FF812E9B9AA movl %r13d, %eax 
0x7FF812E9B9AD addq $0x8, %rsp 
0x7FF812E9B9B1 popq %rbx 
0x7FF812E9B9B2 popq %r12 
0x7FF812E9B9B4 popq %r13 
0x7FF812E9B9B6 popq %r14 
0x7FF812E9B9B8 popq %r15 
0x7FF812E9B9BA popq %rbp 
0x7FF812E9B9BB retq 
0x7FF812E9B9BC movl $0x20, %r13d 
0x7FF812E9B9C2 testq %r12, %r12 
0x7FF812E9B9C5 jne 0x7ff812e9ba07 
0x7FF812E9B9C7 jmp 0x7ff812e9ba0f 
0x7FF812E9B9C9 xorl %r8d, %r8d 
0x7FF812E9B9CC movq 0x78(%r14), %rdi 
0x7FF812E9B9D0 movss 0xc(%rax), %xmm0 
0x7FF812E9B9D5 movss 0x10(%rax), %xmm1 
0x7FF812E9B9DA movq %rbx, %rsi 
0x7FF812E9B9DD movq %r15, %rdx 
0x7FF812E9B9E0 movq %r12, %rcx 
0x7FF812E9B9E3 callq _IOAccelDisplayPipeTransactionSetPipePostGammaTable 
0x7FF812E9B9E8 testl %eax, %eax 
0x7FF812E9B9EA je 0x7ff812e9b9fc 
0x7FF812E9B9EC movl %eax, %r13d 
0x7FF812E9B9EF shll $0x16, %r13d 
0x7FF812E9B9F3 orl $0x8f, %r13d 
0x7FF812E9B9FA jmp 0x7ff812e9ba07 
0x7FF812E9B9FC orb $-0x80, 0x88(%r14) 
0x7FF812E9BA04 xorl %r13d, %r13d 
0x7FF812E9BA07 movq %r12, %rdi 
0x7FF812E9BA0A callq _free 
0x7FF812E9BA0F testq %r15, %r15 
0x7FF812E9BA12 je 0x7ff812e9ba1c 
0x7FF812E9BA14 movq %r15, %rdi 
0x7FF812E9BA17 callq _free 
0x7FF812E9BA1C testq %rbx, %rbx 
0x7FF812E9BA1F je 0x7ff812e9b9aa 
0x7FF812E9BA21 movq %rbx, %rdi 
0x7FF812E9BA24 callq _free 
0x7FF812E9BA29 jmp 0x7ff812e9b9aa 
