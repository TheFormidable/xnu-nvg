__ZN36IOPresentmentCapabilitiesDisplayPipe34IOPresentmentCreatePlaneDictionaryEjjP9__CFArray:
0x7FF812EA1CA4 pushq %rbp 
0x7FF812EA1CA5 movq %rsp, %rbp 
0x7FF812EA1CA8 pushq %r15 
0x7FF812EA1CAA pushq %r14 
0x7FF812EA1CAC pushq %r13 
0x7FF812EA1CAE pushq %r12 
0x7FF812EA1CB0 pushq %rbx 
0x7FF812EA1CB1 subq $0x38, %rsp 
0x7FF812EA1CB5 movq %rcx, %r12 
0x7FF812EA1CB8 movl %edx, %r15d 
0x7FF812EA1CBB movq %rdi, %r13 
0x7FF812EA1CBE xorl %ebx, %ebx 
0x7FF812EA1CC0 movq %rbx, -0x50(%rbp) 
0x7FF812EA1CC4 movq %rbx, -0x60(%rbp) 
0x7FF812EA1CC8 movq %rbx, -0x48(%rbp) 
0x7FF812EA1CCC movq %rbx, -0x40(%rbp) 
0x7FF812EA1CD0 movl %esi, -0x2c(%rbp) 
0x7FF812EA1CD3 xorl %ecx, %ecx 
0x7FF812EA1CD5 callq __ZN25IOPresentmentCapabilities34IOPresentmentCreatePlaneDictionaryEjjP9__CFArray 
0x7FF812EA1CDA testq %rax, %rax 
0x7FF812EA1CDD je 0x7ff812ea2103 
0x7FF812EA1CE3 movq %rax, %r14 
0x7FF812EA1CE6 movq %r12, -0x58(%rbp) 
0x7FF812EA1CEA cmpb $0x1, 0x434(%r13) 
0x7FF812EA1CF2 jne 0x7ff812ea20f9 
0x7FF812EA1CF8 cmpl %r15d, 0x69f8(%r13) 
0x7FF812EA1CFF jbe 0x7ff812ea1d58 
0x7FF812EA1D01 movl %r15d, %eax 
0x7FF812EA1D04 imulq $0x32c, %rax, %rax 
0x7FF812EA1D0B leaq (%rax,%r13), %r12 
0x7FF812EA1D0F addq $0x69fc, %r12 
0x7FF812EA1D16 movq 0x1c(%r12), %rdx 
0x7FF812EA1D1B testq %rdx, %rdx 
0x7FF812EA1D1E je 0x7ff812ea1d62 
0x7FF812EA1D20 decq %rdx 
0x7FF812EA1D23 cmpq $0xb, %rdx 
0x7FF812EA1D27 movl $0xb, %ecx 
0x7FF812EA1D2C cmovbq %rdx, %rcx 
0x7FF812EA1D30 shll $0x5, %ecx 
0x7FF812EA1D33 addq $0x20, %rcx 
0x7FF812EA1D37 leaq (%rax,%r13), %rdx 
0x7FF812EA1D3B addq $0x6a30, %rdx 
0x7FF812EA1D42 xorl %edi, %edi 
0x7FF812EA1D44 xorl %esi, %esi 
0x7FF812EA1D46 movl (%rdx,%rdi), %r8d 
0x7FF812EA1D4A orq %r8, %rsi 
0x7FF812EA1D4D addq $0x20, %rdi 
0x7FF812EA1D51 cmpq %rdi, %rcx 
0x7FF812EA1D54 jne 0x7ff812ea1d46 
0x7FF812EA1D56 jmp 0x7ff812ea1d64 
0x7FF812EA1D58 xorl %ebx, %ebx 
0x7FF812EA1D5A xorl %r12d, %r12d 
0x7FF812EA1D5D jmp 0x7ff812ea1df1 
0x7FF812EA1D62 xorl %esi, %esi 
0x7FF812EA1D64 movq 0x1a4(%r12), %rcx 
0x7FF812EA1D6C testq %rcx, %rcx 
0x7FF812EA1D6F movl %r15d, -0x38(%rbp) 
0x7FF812EA1D73 je 0x7ff812ea1da0 
0x7FF812EA1D75 addq %r13, %rax 
0x7FF812EA1D78 addq $0x6bb8, %rax 
0x7FF812EA1D7E xorl %edx, %edx 
0x7FF812EA1D80 movq %rsi, %rdi 
0x7FF812EA1D83 movq %rdx, %r8 
0x7FF812EA1D86 movl (%rax), %esi 
0x7FF812EA1D88 orq %rdi, %rsi 
0x7FF812EA1D8B incq %rdx 
0x7FF812EA1D8E cmpq $0xa, %r8 
0x7FF812EA1D92 ja 0x7ff812ea1d9d 
0x7FF812EA1D94 addq $0x20, %rax 
0x7FF812EA1D98 cmpq %rdx, %rcx 
0x7FF812EA1D9B ja 0x7ff812ea1d80 
0x7FF812EA1D9D movl %edx, -0x34(%rbp) 
0x7FF812EA1DA0 movq %r13, %rdi 
0x7FF812EA1DA3 callq __ZNK25IOPresentmentCapabilities34AGDCPixelFormatTypeToIOPresentmentEy 
0x7FF812EA1DA8 movq %rax, %rbx 
0x7FF812EA1DAB movq %rax, -0x40(%rbp) 
0x7FF812EA1DAF movq %r12, %r15 
0x7FF812EA1DB2 movl (%r12), %esi 
0x7FF812EA1DB6 movq %r13, %rdi 
0x7FF812EA1DB9 callq __ZNK25IOPresentmentCapabilities24AGDCFlagsToIOPresentmentE29AGDCExtendedCapabilityFlags_t 
0x7FF812EA1DBE movq %rax, %r12 
0x7FF812EA1DC1 movl 0x19c7c(%r13), %eax 
0x7FF812EA1DC8 cmpl $0x8086, %eax 
0x7FF812EA1DCD je 0x7ff812ea1dd6 
0x7FF812EA1DCF cmpl $0x106b, %eax 
0x7FF812EA1DD4 jne 0x7ff812ea1ddd 
0x7FF812EA1DD6 orq $0x400000, %r12 
0x7FF812EA1DDD movl 0x4(%r15), %esi 
0x7FF812EA1DE1 movq %r13, %rdi 
0x7FF812EA1DE4 callq __ZNK25IOPresentmentCapabilities28AGDCBlendTypeToIOPresentmentE20AGDCPlaneBlendType_t 
0x7FF812EA1DE9 movq %rax, -0x50(%rbp) 
0x7FF812EA1DED movl -0x38(%rbp), %r15d 
0x7FF812EA1DF1 movq %r13, %rdi 
0x7FF812EA1DF4 movq %rbx, %rsi 
0x7FF812EA1DF7 callq __ZNK25IOPresentmentCapabilities22SupportsYUVPixelFormatEy 
0x7FF812EA1DFC movb %al, -0x2e(%rbp) 
0x7FF812EA1DFF movq %r13, %rdi 
0x7FF812EA1E02 movq %rbx, %rsi 
0x7FF812EA1E05 callq __ZNK25IOPresentmentCapabilities22SupportsBGRPixelFormatEy 
0x7FF812EA1E0A testq %rbx, %rbx 
0x7FF812EA1E0D je 0x7ff812ea20f9 
0x7FF812EA1E13 movb %al, -0x2d(%rbp) 
0x7FF812EA1E16 movq %r13, %rdi 
0x7FF812EA1E19 movq %r12, %rsi 
0x7FF812EA1E1C movq %r14, %rdx 
0x7FF812EA1E1F callq __ZN25IOPresentmentCapabilities34IOPresentmentSetFlagsForDictionaryEyP14__CFDictionary 
0x7FF812EA1E24 movq 0x2d16859d(%rip), %rax ; 
0x7FF812EA1E2B movq (%rax), %rbx 
0x7FF812EA1E2E leaq -0x40(%rbp), %rdx 
0x7FF812EA1E32 movl $0x4, %esi 
0x7FF812EA1E37 movq %rbx, %rdi 
0x7FF812EA1E3A callq _CFNumberCreate 
0x7FF812EA1E3F testq %rax, %rax 
0x7FF812EA1E42 je 0x7ff812ea1e64 
0x7FF812EA1E44 movq %rax, %r12 
0x7FF812EA1E47 leaq 0x2e7cb94a(%rip), %rax ; _kIOPresentmentPixelFormats
0x7FF812EA1E4E movq (%rax), %rsi 
0x7FF812EA1E51 movq %r14, %rdi 
0x7FF812EA1E54 movq %r12, %rdx 
0x7FF812EA1E57 callq _CFDictionarySetValue 
0x7FF812EA1E5C movq %r12, %rdi 
0x7FF812EA1E5F callq _CFRelease 
0x7FF812EA1E64 leaq -0x50(%rbp), %rdx 
0x7FF812EA1E68 movl $0x4, %esi 
0x7FF812EA1E6D movq %rbx, %rdi 
0x7FF812EA1E70 callq _CFNumberCreate 
0x7FF812EA1E75 testq %rax, %rax 
0x7FF812EA1E78 je 0x7ff812ea1e9a 
0x7FF812EA1E7A movq %rax, %r12 
0x7FF812EA1E7D leaq 0x2e7cbadc(%rip), %rax ; _kIOPresentmentBlendType
0x7FF812EA1E84 movq (%rax), %rsi 
0x7FF812EA1E87 movq %r14, %rdi 
0x7FF812EA1E8A movq %r12, %rdx 
0x7FF812EA1E8D callq _CFDictionarySetValue 
0x7FF812EA1E92 movq %r12, %rdi 
0x7FF812EA1E95 callq _CFRelease 
0x7FF812EA1E9A leaq -0x60(%rbp), %r12 
0x7FF812EA1E9E leaq -0x48(%rbp), %rdx 
0x7FF812EA1EA2 movq %r13, %rdi 
0x7FF812EA1EA5 movq %r12, %rsi 
0x7FF812EA1EA8 callq __ZN25IOPresentmentCapabilities41IOPresentmentGetCurrentEndPointDimensionsEPmS0_ 
0x7FF812EA1EAD movl (%r12), %eax 
0x7FF812EA1EB1 leaq -0x34(%rbp), %rdx 
0x7FF812EA1EB5 movl %eax, (%rdx) 
0x7FF812EA1EB7 movl $0x3, %esi 
0x7FF812EA1EBC movq %rbx, %rdi 
0x7FF812EA1EBF callq _CFNumberCreate 
0x7FF812EA1EC4 testq %rax, %rax 
0x7FF812EA1EC7 je 0x7ff812ea1ee9 
0x7FF812EA1EC9 movq %rax, %r12 
0x7FF812EA1ECC leaq 0x2e7cb9e5(%rip), %rax ; _kIOPresentmentWidth
0x7FF812EA1ED3 movq (%rax), %rsi 
0x7FF812EA1ED6 movq %r14, %rdi 
0x7FF812EA1ED9 movq %r12, %rdx 
0x7FF812EA1EDC callq _CFDictionarySetValue 
0x7FF812EA1EE1 movq %r12, %rdi 
0x7FF812EA1EE4 callq _CFRelease 
0x7FF812EA1EE9 movl -0x48(%rbp), %eax 
0x7FF812EA1EEC leaq -0x34(%rbp), %rdx 
0x7FF812EA1EF0 movl %eax, (%rdx) 
0x7FF812EA1EF2 movl $0x3, %esi 
0x7FF812EA1EF7 movq %rbx, %rdi 
0x7FF812EA1EFA callq _CFNumberCreate 
0x7FF812EA1EFF testq %rax, %rax 
0x7FF812EA1F02 je 0x7ff812ea1f24 
0x7FF812EA1F04 movq %rax, %r12 
0x7FF812EA1F07 leaq 0x2e7cb9b2(%rip), %rax ; _kIOPresentmentHeight
0x7FF812EA1F0E movq (%rax), %rsi 
0x7FF812EA1F11 movq %r14, %rdi 
0x7FF812EA1F14 movq %r12, %rdx 
0x7FF812EA1F17 callq _CFDictionarySetValue 
0x7FF812EA1F1C movq %r12, %rdi 
0x7FF812EA1F1F callq _CFRelease 
0x7FF812EA1F24 cmpb $0x1, 0x438(%r13) 
0x7FF812EA1F2C jne 0x7ff812ea1f7c 
0x7FF812EA1F2E movl $0x1, %eax 
0x7FF812EA1F33 movl %r15d, %ecx 
0x7FF812EA1F36 shll %cl, %eax 
0x7FF812EA1F38 cltq 
0x7FF812EA1F3A testq %rax, 0xcfb0(%r13) 
0x7FF812EA1F41 je 0x7ff812ea1f7c 
0x7FF812EA1F43 leaq 0xcfb8(%r13), %rdx 
0x7FF812EA1F4A movl $0x3, %esi 
0x7FF812EA1F4F movq %rbx, %rdi 
0x7FF812EA1F52 callq _CFNumberCreate 
0x7FF812EA1F57 testq %rax, %rax 
0x7FF812EA1F5A je 0x7ff812ea1f7c 
0x7FF812EA1F5C movq %rax, %rbx 
0x7FF812EA1F5F leaq 0x2e7cba02(%rip), %rax ; _kIOPresentmentClosedCaptionRegions
0x7FF812EA1F66 movq (%rax), %rsi 
0x7FF812EA1F69 movq %r14, %rdi 
0x7FF812EA1F6C movq %rbx, %rdx 
0x7FF812EA1F6F callq _CFDictionarySetValue 
0x7FF812EA1F74 movq %rbx, %rdi 
0x7FF812EA1F77 callq _CFRelease 
0x7FF812EA1F7C movq (%r13), %rax 
0x7FF812EA1F80 movzbl -0x2d(%rbp), %ecx 
0x7FF812EA1F84 movzbl -0x2e(%rbp), %r8d 
0x7FF812EA1F89 movq %r13, %rdi 
0x7FF812EA1F8C movl -0x2c(%rbp), %esi 
0x7FF812EA1F8F movl %r15d, %edx 
0x7FF812EA1F92 xorl %r9d, %r9d 
0x7FF812EA1F95 callq *0x98(%rax) 
0x7FF812EA1F9B testq %rax, %rax 
0x7FF812EA1F9E movq -0x58(%rbp), %r12 
0x7FF812EA1FA2 je 0x7ff812ea1fc4 
0x7FF812EA1FA4 movq %rax, %rbx 
0x7FF812EA1FA7 leaq 0x2e7cb9c2(%rip), %rax ; _kIOPresentmentPlaneScalerDictionary
0x7FF812EA1FAE movq (%rax), %rsi 
0x7FF812EA1FB1 movq %r14, %rdi 
0x7FF812EA1FB4 movq %rbx, %rdx 
0x7FF812EA1FB7 callq _CFDictionarySetValue 
0x7FF812EA1FBC movq %rbx, %rdi 
0x7FF812EA1FBF callq _CFRelease 
0x7FF812EA1FC4 cmpb $0x1, 0x432(%r13) 
0x7FF812EA1FCC jne 0x7ff812ea2023 
0x7FF812EA1FCE movq %r13, %rdi 
0x7FF812EA1FD1 movl -0x2c(%rbp), %esi 
0x7FF812EA1FD4 movl %r15d, %edx 
0x7FF812EA1FD7 xorl %ecx, %ecx 
0x7FF812EA1FD9 callq __ZN25IOPresentmentCapabilities37IOPresentmentCreateLinearizationArrayEjjP14__CFDictionary 
0x7FF812EA1FDE testq %rax, %rax 
0x7FF812EA1FE1 je 0x7ff812ea2023 
0x7FF812EA1FE3 movq %rax, %rbx 
0x7FF812EA1FE6 movq (%r13), %rax 
0x7FF812EA1FEA movq %r13, %rdi 
0x7FF812EA1FED movl -0x2c(%rbp), %esi 
0x7FF812EA1FF0 movl %r15d, %edx 
0x7FF812EA1FF3 movq %rbx, %rcx 
0x7FF812EA1FF6 callq *0x68(%rax) 
0x7FF812EA1FF9 testq %rax, %rax 
0x7FF812EA1FFC je 0x7ff812ea201b 
0x7FF812EA1FFE movq %rax, %rdi 
0x7FF812EA2001 callq _CFRelease 
0x7FF812EA2006 leaq 0x2e7cb96b(%rip), %rax ; _kIOPresentmentLinearizationArray
0x7FF812EA200D movq (%rax), %rsi 
0x7FF812EA2010 movq %r14, %rdi 
0x7FF812EA2013 movq %rbx, %rdx 
0x7FF812EA2016 callq _CFDictionarySetValue 
0x7FF812EA201B movq %rbx, %rdi 
0x7FF812EA201E callq _CFRelease 
0x7FF812EA2023 cmpb $0x1, 0x430(%r13) 
0x7FF812EA202B jne 0x7ff812ea2082 
0x7FF812EA202D movq %r13, %rdi 
0x7FF812EA2030 movl -0x2c(%rbp), %esi 
0x7FF812EA2033 movl %r15d, %edx 
0x7FF812EA2036 xorl %ecx, %ecx 
0x7FF812EA2038 callq __ZN25IOPresentmentCapabilities27IOPresentmentCreateCSCArrayEjjP14__CFDictionary 
0x7FF812EA203D testq %rax, %rax 
0x7FF812EA2040 je 0x7ff812ea2082 
0x7FF812EA2042 movq %rax, %rbx 
0x7FF812EA2045 movq (%r13), %rax 
0x7FF812EA2049 movq %r13, %rdi 
0x7FF812EA204C movl -0x2c(%rbp), %esi 
0x7FF812EA204F movl %r15d, %edx 
0x7FF812EA2052 movq %rbx, %rcx 
0x7FF812EA2055 callq *0x78(%rax) 
0x7FF812EA2058 testq %rax, %rax 
0x7FF812EA205B je 0x7ff812ea207a 
0x7FF812EA205D movq %rax, %rdi 
0x7FF812EA2060 callq _CFRelease 
0x7FF812EA2065 leaq 0x2e7cb954(%rip), %rax ; _kIOPresentmentCSCArray
0x7FF812EA206C movq (%rax), %rsi 
0x7FF812EA206F movq %r14, %rdi 
0x7FF812EA2072 movq %rbx, %rdx 
0x7FF812EA2075 callq _CFDictionarySetValue 
0x7FF812EA207A movq %rbx, %rdi 
0x7FF812EA207D callq _CFRelease 
0x7FF812EA2082 cmpb $0x1, 0x431(%r13) 
0x7FF812EA208A jne 0x7ff812ea20e4 
0x7FF812EA208C movq %r13, %rdi 
0x7FF812EA208F movl -0x2c(%rbp), %esi 
0x7FF812EA2092 movl %r15d, %edx 
0x7FF812EA2095 xorl %ecx, %ecx 
0x7FF812EA2097 callq __ZN25IOPresentmentCapabilities29IOPresentmentCreateGammaArrayEjjP14__CFDictionary 
0x7FF812EA209C testq %rax, %rax 
0x7FF812EA209F je 0x7ff812ea20e4 
0x7FF812EA20A1 movq %rax, %rbx 
0x7FF812EA20A4 movq (%r13), %rax 
0x7FF812EA20A8 movq %r13, %rdi 
0x7FF812EA20AB movl -0x2c(%rbp), %esi 
0x7FF812EA20AE movl %r15d, %edx 
0x7FF812EA20B1 movq %rbx, %rcx 
0x7FF812EA20B4 callq *0x88(%rax) 
0x7FF812EA20BA testq %rax, %rax 
0x7FF812EA20BD je 0x7ff812ea20dc 
0x7FF812EA20BF movq %rax, %rdi 
0x7FF812EA20C2 callq _CFRelease 
0x7FF812EA20C7 leaq 0x2e7cb8e2(%rip), %rax ; _kIOPresentmentGammaArray
0x7FF812EA20CE movq (%rax), %rsi 
0x7FF812EA20D1 movq %r14, %rdi 
0x7FF812EA20D4 movq %rbx, %rdx 
0x7FF812EA20D7 callq _CFDictionarySetValue 
0x7FF812EA20DC movq %rbx, %rdi 
0x7FF812EA20DF callq _CFRelease 
0x7FF812EA20E4 testq %r12, %r12 
0x7FF812EA20E7 je 0x7ff812ea20f4 
0x7FF812EA20E9 movq %r12, %rdi 
0x7FF812EA20EC movq %r14, %rsi 
0x7FF812EA20EF callq _CFArrayAppendValue 
0x7FF812EA20F4 movq %r14, %rbx 
0x7FF812EA20F7 jmp 0x7ff812ea2103 
0x7FF812EA20F9 movq %r14, %rdi 
0x7FF812EA20FC callq _CFRelease 
0x7FF812EA2101 xorl %ebx, %ebx 
0x7FF812EA2103 movq %rbx, %rax 
0x7FF812EA2106 addq $0x38, %rsp 
0x7FF812EA210A popq %rbx 
0x7FF812EA210B popq %r12 
0x7FF812EA210D popq %r13 
0x7FF812EA210F popq %r14 
0x7FF812EA2111 popq %r15 
0x7FF812EA2113 popq %rbp 
0x7FF812EA2114 retq 
0x7FF812EA2115 nop 
