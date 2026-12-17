__ZN35IOPresentmentTransactionDisplayPipe16SetPipeGammaDataEP19sIOPresentmentGamma:
0x7FF812E9AF1E pushq %rbp 
0x7FF812E9AF1F movq %rsp, %rbp 
0x7FF812E9AF22 pushq %r15 
0x7FF812E9AF24 pushq %r14 
0x7FF812E9AF26 pushq %rbx 
0x7FF812E9AF27 pushq %rax 
0x7FF812E9AF28 movq %rdi, %rbx 
0x7FF812E9AF2B testq %rsi, %rsi 
0x7FF812E9AF2E je 0x7ff812e9af66 
0x7FF812E9AF30 movq %rsi, %r14 
0x7FF812E9AF33 movl 0x20(%rsi), %r15d 
0x7FF812E9AF37 testl %r15d, %r15d 
0x7FF812E9AF3A je 0x7ff812e9b05e 
0x7FF812E9AF40 shll $0x4, %r15d 
0x7FF812E9AF44 addl $0x14, %r15d 
0x7FF812E9AF48 cmpl 0x1a8(%rbx), %r15d 
0x7FF812E9AF4F jne 0x7ff812e9afa4 
0x7FF812E9AF51 movq 0x1b0(%rbx), %rax 
0x7FF812E9AF58 testq %rax, %rax 
0x7FF812E9AF5B jne 0x7ff812e9b007 
0x7FF812E9AF61 jmp 0x7ff812e9b04f 
0x7FF812E9AF66 andb $-0x11, 0x70(%rbx) 
0x7FF812E9AF6A movq $0x0, 0x1a0(%rbx) 
0x7FF812E9AF75 movq 0x1b0(%rbx), %rdi 
0x7FF812E9AF7C testq %rdi, %rdi 
0x7FF812E9AF7F je 0x7ff812e9b05e 
0x7FF812E9AF85 callq _free 
0x7FF812E9AF8A movq $0x0, 0x1b0(%rbx) 
0x7FF812E9AF95 movl $0x0, 0x1a8(%rbx) 
0x7FF812E9AF9F jmp 0x7ff812e9b05e 
0x7FF812E9AFA4 andb $-0x11, 0x70(%rbx) 
0x7FF812E9AFA8 movq $0x0, 0x1a0(%rbx) 
0x7FF812E9AFB3 movq 0x1b0(%rbx), %rdi 
0x7FF812E9AFBA testq %rdi, %rdi 
0x7FF812E9AFBD je 0x7ff812e9afd9 
0x7FF812E9AFBF callq _free 
0x7FF812E9AFC4 movq $0x0, 0x1b0(%rbx) 
0x7FF812E9AFCF movl $0x0, 0x1a8(%rbx) 
0x7FF812E9AFD9 cmpl $0x20000, %r15d 
0x7FF812E9AFE0 ja 0x7ff812e9b04f 
0x7FF812E9AFE2 movl %r15d, %edi 
0x7FF812E9AFE5 movabsq $0x1000040a86a77d5, %rsi 
0x7FF812E9AFEF callq _malloc_type_malloc 
0x7FF812E9AFF4 movq %rax, 0x1b0(%rbx) 
0x7FF812E9AFFB testq %rax, %rax 
0x7FF812E9AFFE je 0x7ff812e9b04f 
0x7FF812E9B000 movl %r15d, 0x1a8(%rbx) 
0x7FF812E9B007 movl $0x0, (%rax) 
0x7FF812E9B00D movl 0x20(%r14), %ecx 
0x7FF812E9B011 movl %ecx, 0x4(%rax) 
0x7FF812E9B014 testq %rcx, %rcx 
0x7FF812E9B017 je 0x7ff812e9b033 
0x7FF812E9B019 shlq $0x4, %rcx 
0x7FF812E9B01D xorl %edx, %edx 
0x7FF812E9B01F movups 0x24(%r14,%rdx), %xmm0 
0x7FF812E9B025 movups %xmm0, 0x14(%rax,%rdx) 
0x7FF812E9B02A addq $0x10, %rdx 
0x7FF812E9B02E cmpq %rdx, %rcx 
0x7FF812E9B031 jne 0x7ff812e9b01f 
0x7FF812E9B033 movq (%r14), %rax 
0x7FF812E9B036 xorl %ecx, %ecx 
0x7FF812E9B038 cmpq $0x2001, %rax 
0x7FF812E9B03E cmovbq %rax, %rcx 
0x7FF812E9B042 movq %rcx, 0x1a0(%rbx) 
0x7FF812E9B049 orb $0x10, 0x70(%rbx) 
0x7FF812E9B04D jmp 0x7ff812e9b05e 
0x7FF812E9B04F andb $-0x11, 0x70(%rbx) 
0x7FF812E9B053 movq $0x0, 0x1a0(%rbx) 
0x7FF812E9B05E addq $0x8, %rsp 
0x7FF812E9B062 popq %rbx 
0x7FF812E9B063 popq %r14 
0x7FF812E9B065 popq %r15 
0x7FF812E9B067 popq %rbp 
0x7FF812E9B068 retq 
0x7FF812E9B069 nop 
