__ZN13IOPresentment48IOPresentmentCapabilitiesStructureFromDictionaryEPKvP19sPipelineDictionary:
0x7FF812E94F1C pushq %rbp 
0x7FF812E94F1D movq %rsp, %rbp 
0x7FF812E94F20 pushq %r15 
0x7FF812E94F22 pushq %r14 
0x7FF812E94F24 pushq %r12 
0x7FF812E94F26 pushq %rbx 
0x7FF812E94F27 subq $0x20, %rsp 
0x7FF812E94F2B movq $0x0, -0x38(%rbp) 
0x7FF812E94F33 testq %rsi, %rsi 
0x7FF812E94F36 sete %al 
0x7FF812E94F39 testq %rdx, %rdx 
0x7FF812E94F3C sete %cl 
0x7FF812E94F3F movl $0x10, %r12d 
0x7FF812E94F45 orb %al, %cl 
0x7FF812E94F47 jne 0x7ff812e94fd6 
0x7FF812E94F4D movq %rdx, %r14 
0x7FF812E94F50 movq %rsi, %rbx 
0x7FF812E94F53 movq %rdi, %r15 
0x7FF812E94F56 movq %rsi, %rdi 
0x7FF812E94F59 callq _CFRetain 
0x7FF812E94F5E xorps %xmm0, %xmm0 
0x7FF812E94F61 movups %xmm0, (%r14) 
0x7FF812E94F65 movups %xmm0, 0x10(%r14) 
0x7FF812E94F6A movups %xmm0, 0x20(%r14) 
0x7FF812E94F6F movups %xmm0, 0x30(%r14) 
0x7FF812E94F74 movups %xmm0, 0x40(%r14) 
0x7FF812E94F79 movups %xmm0, 0x50(%r14) 
0x7FF812E94F7E movups %xmm0, 0x60(%r14) 
0x7FF812E94F83 movups %xmm0, 0x70(%r14) 
0x7FF812E94F88 movups %xmm0, 0x80(%r14) 
0x7FF812E94F90 movups %xmm0, 0x90(%r14) 
0x7FF812E94F98 movups %xmm0, 0xa0(%r14) 
0x7FF812E94FA0 movq $0x0, 0xb0(%r14) 
0x7FF812E94FAB leaq 0x8(%r14), %rdx 
0x7FF812E94FAF movq %rbx, %rsi 
0x7FF812E94FB2 callq __ZN13IOPresentment21__errorFromDictionaryEPKvP19sAPIErrorDictionary 
0x7FF812E94FB7 testl %eax, %eax 
0x7FF812E94FB9 jne 0x7ff812e94fcb 
0x7FF812E94FBB leaq 0x18(%r14), %rdx 
0x7FF812E94FBF movq %rbx, %rsi 
0x7FF812E94FC2 callq __ZN13IOPresentment24__endPointFromDictionaryEPKvP19sEndPointDictionary 
0x7FF812E94FC7 testl %eax, %eax 
0x7FF812E94FC9 je 0x7ff812e94fe6 
0x7FF812E94FCB movl %eax, %r12d 
0x7FF812E94FCE movq %rbx, %rdi 
0x7FF812E94FD1 callq _CFRelease 
0x7FF812E94FD6 movl %r12d, %eax 
0x7FF812E94FD9 addq $0x20, %rsp 
0x7FF812E94FDD popq %rbx 
0x7FF812E94FDE popq %r12 
0x7FF812E94FE0 popq %r14 
0x7FF812E94FE2 popq %r15 
0x7FF812E94FE4 popq %rbp 
0x7FF812E94FE5 retq 
0x7FF812E94FE6 leaq 0x2e7d98e3(%rip), %rsi ; 
0x7FF812E94FED leaq -0x38(%rbp), %rdx 
0x7FF812E94FF1 movq %rbx, %rdi 
0x7FF812E94FF4 callq _CFDictionaryGetValueIfPresent 
0x7FF812E94FF9 movl $0x2001, %r12d 
0x7FF812E94FFF cmpb $0x1, %al 
0x7FF812E95001 jne 0x7ff812e94fce 
0x7FF812E95003 movq -0x38(%rbp), %rdi 
0x7FF812E95007 movl $0x4, %esi 
0x7FF812E9500C movq %r14, %rdx 
0x7FF812E9500F callq _CFNumberGetValue 
0x7FF812E95014 leaq 0x88(%r14), %rdx 
0x7FF812E9501B movq %rbx, %rsi 
0x7FF812E9501E callq __ZN13IOPresentment28__inlineBufferFromDictionaryEPKvP23sInlineBufferDictionary 
0x7FF812E95023 testl %eax, %eax 
0x7FF812E95025 jne 0x7ff812e94fcb 
0x7FF812E95027 leaq 0xb0(%r14), %rdx 
0x7FF812E9502E addq $0xa8, %r14 
0x7FF812E95035 movq %r15, %rdi 
0x7FF812E95038 movq %rbx, %rsi 
0x7FF812E9503B movq %r14, %rcx 
0x7FF812E9503E callq __ZN13IOPresentment23__devicesFromDictionaryEPKvPP22sDeviceEntryDictionaryPy 
0x7FF812E95043 testl %eax, %eax 
0x7FF812E95045 jne 0x7ff812e94fcb 
0x7FF812E95047 movq 0x2d1c34d2(%rip), %rdi ; 
0x7FF812E9504E movl $0x1, %esi 
0x7FF812E95053 callq _os_log_type_enabled 
0x7FF812E95058 xorl %r12d, %r12d 
0x7FF812E9505B testb %al, %al 
0x7FF812E9505D je 0x7ff812e94fce 
0x7FF812E95063 leaq -0x30(%rbp), %r8 
0x7FF812E95067 movw $0x0, (%r8) 
0x7FF812E9506D leaq -0x6074(%rip), %rdi ; 
0x7FF812E95074 movq 0x2d1c34a5(%rip), %rsi ; 
0x7FF812E9507B leaq 0x1461e(%rip), %rcx ; string literal: "Info: Capabilities conversion successful\n"
0x7FF812E95082 movl $0x1, %edx 
0x7FF812E95087 movl $0x2, %r9d 
0x7FF812E9508D callq __os_log_impl 
0x7FF812E95092 jmp 0x7ff812e94fce 
0x7FF812E95097 nop 
