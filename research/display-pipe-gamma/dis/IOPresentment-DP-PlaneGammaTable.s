__ZN35IOPresentmentTransactionDisplayPipe26DisplayPipePlaneGammaTableEj:
0x7FF812E9BB7E pushq %rbp 
0x7FF812E9BB7F movq %rsp, %rbp 
0x7FF812E9BB82 pushq %r15 
0x7FF812E9BB84 pushq %r14 
0x7FF812E9BB86 pushq %r13 
0x7FF812E9BB88 pushq %r12 
0x7FF812E9BB8A pushq %rbx 
0x7FF812E9BB8B subq $0x18, %rsp 
0x7FF812E9BB8F cmpq $0x0, 0x78(%rdi) 
0x7FF812E9BB94 je 0x7ff812e9bcbd 
0x7FF812E9BB9A movl %esi, %r15d 
0x7FF812E9BB9D movq %rdi, %rbx 
0x7FF812E9BBA0 movzbl 0x69(%rdi), %eax 
0x7FF812E9BBA4 movl $0x10, %r14d 
0x7FF812E9BBAA cmpl %esi, %eax 
0x7FF812E9BBAC jbe 0x7ff812e9bcc3 
0x7FF812E9BBB2 movl $0x4, %edx 
0x7FF812E9BBB7 movl %r15d, %ecx 
0x7FF812E9BBBA shll %cl, %edx 
0x7FF812E9BBBC movl %edx, %eax 
0x7FF812E9BBBE notl %eax 
0x7FF812E9BBC0 cltq 
0x7FF812E9BBC2 andq %rax, 0x88(%rbx) 
0x7FF812E9BBC9 movl %r15d, %r12d 
0x7FF812E9BBCC movq 0x2b0(%rbx,%r12,8), %rax 
0x7FF812E9BBD4 xorl %r14d, %r14d 
0x7FF812E9BBD7 testq %rax, %rax 
0x7FF812E9BBDA je 0x7ff812e9bcc3 
0x7FF812E9BBE0 cmpl $0x0, 0x298(%rbx,%r12,4) 
0x7FF812E9BBE9 je 0x7ff812e9bcc3 
0x7FF812E9BBEF movl 0x4(%rax), %r13d 
0x7FF812E9BBF3 leal -0x1(%r13), %eax 
0x7FF812E9BBF7 movl $0x41, %r14d 
0x7FF812E9BBFD cmpl $0x7fff, %eax 
0x7FF812E9BC02 ja 0x7ff812e9bcc3 
0x7FF812E9BC08 movl %edx, -0x2c(%rbp) 
0x7FF812E9BC0B shlq $0x2, %r13 
0x7FF812E9BC0F movabsq $0x100004052888210, %rsi 
0x7FF812E9BC19 movq %r13, %rdi 
0x7FF812E9BC1C callq _malloc_type_malloc 
0x7FF812E9BC21 movq %rax, %r14 
0x7FF812E9BC24 movq %r13, %rdi 
0x7FF812E9BC27 movabsq $0x100004052888210, %rsi 
0x7FF812E9BC31 callq _malloc_type_malloc 
0x7FF812E9BC36 movq %rax, -0x38(%rbp) 
0x7FF812E9BC3A movq %r13, %rdi 
0x7FF812E9BC3D movabsq $0x100004052888210, %rsi 
0x7FF812E9BC47 callq _malloc_type_malloc 
0x7FF812E9BC4C movq -0x38(%rbp), %rcx 
0x7FF812E9BC50 movq %rax, %r13 
0x7FF812E9BC53 movq %r14, %rsi 
0x7FF812E9BC56 testq %r14, %r14 
0x7FF812E9BC59 setne %al 
0x7FF812E9BC5C testq %rcx, %rcx 
0x7FF812E9BC5F setne %dl 
0x7FF812E9BC62 andb %al, %dl 
0x7FF812E9BC64 testq %r13, %r13 
0x7FF812E9BC67 setne %al 
0x7FF812E9BC6A andb %dl, %al 
0x7FF812E9BC6C cmpb $0x1, %al 
0x7FF812E9BC6E jne 0x7ff812e9bcd5 
0x7FF812E9BC70 movq 0x2b0(%rbx,%r12,8), %rax 
0x7FF812E9BC78 movl 0x4(%rax), %r9d 
0x7FF812E9BC7C testq %r9, %r9 
0x7FF812E9BC7F je 0x7ff812e9bce8 
0x7FF812E9BC81 leaq (,%r9,4), %rdi 
0x7FF812E9BC89 xorl %edx, %edx 
0x7FF812E9BC8B movq %rsi, %r12 
0x7FF812E9BC8E movss 0x14(%rax,%rdx,4), %xmm0 
0x7FF812E9BC94 movss %xmm0, (%r12,%rdx) 
0x7FF812E9BC9A movss 0x18(%rax,%rdx,4), %xmm0 
0x7FF812E9BCA0 movss %xmm0, (%rcx,%rdx) 
0x7FF812E9BCA5 movss 0x1c(%rax,%rdx,4), %xmm0 
0x7FF812E9BCAB movss %xmm0, (%r13,%rdx) 
0x7FF812E9BCB2 addq $0x4, %rdx 
0x7FF812E9BCB6 cmpq %rdx, %rdi 
0x7FF812E9BCB9 jne 0x7ff812e9bc8e 
0x7FF812E9BCBB jmp 0x7ff812e9bcee 
0x7FF812E9BCBD movl $0x808, %r14d 
0x7FF812E9BCC3 movl %r14d, %eax 
0x7FF812E9BCC6 addq $0x18, %rsp 
0x7FF812E9BCCA popq %rbx 
0x7FF812E9BCCB popq %r12 
0x7FF812E9BCCD popq %r13 
0x7FF812E9BCCF popq %r14 
0x7FF812E9BCD1 popq %r15 
0x7FF812E9BCD3 popq %rbp 
0x7FF812E9BCD4 retq 
0x7FF812E9BCD5 movq %rcx, %r15 
0x7FF812E9BCD8 movl $0x20, %r14d 
0x7FF812E9BCDE testq %r13, %r13 
0x7FF812E9BCE1 movq %rsi, %r12 
0x7FF812E9BCE4 jne 0x7ff812e9bd2f 
0x7FF812E9BCE6 jmp 0x7ff812e9bd37 
0x7FF812E9BCE8 xorl %r9d, %r9d 
0x7FF812E9BCEB movq %rsi, %r12 
0x7FF812E9BCEE movq 0x78(%rbx), %rdi 
0x7FF812E9BCF2 movss 0xc(%rax), %xmm0 
0x7FF812E9BCF7 movss 0x10(%rax), %xmm1 
0x7FF812E9BCFC movl %r15d, %esi 
0x7FF812E9BCFF movq %r12, %rdx 
0x7FF812E9BD02 movq %rcx, %r15 
0x7FF812E9BD05 movq %r13, %r8 
0x7FF812E9BD08 callq _IOAccelDisplayPlaneGammaTable 
0x7FF812E9BD0D testl %eax, %eax 
0x7FF812E9BD0F je 0x7ff812e9bd21 
0x7FF812E9BD11 movl %eax, %r14d 
0x7FF812E9BD14 shll $0x16, %r14d 
0x7FF812E9BD18 orl $0x8f, %r14d 
0x7FF812E9BD1F jmp 0x7ff812e9bd2f 
0x7FF812E9BD21 movslq -0x2c(%rbp), %rax 
0x7FF812E9BD25 orq %rax, 0x88(%rbx) 
0x7FF812E9BD2C xorl %r14d, %r14d 
0x7FF812E9BD2F movq %r13, %rdi 
0x7FF812E9BD32 callq _free 
0x7FF812E9BD37 testq %r15, %r15 
0x7FF812E9BD3A je 0x7ff812e9bd44 
0x7FF812E9BD3C movq %r15, %rdi 
0x7FF812E9BD3F callq _free 
0x7FF812E9BD44 testq %r12, %r12 
0x7FF812E9BD47 je 0x7ff812e9bcc3 
0x7FF812E9BD4D movq %r12, %rdi 
0x7FF812E9BD50 callq _free 
0x7FF812E9BD55 jmp 0x7ff812e9bcc3 
