__ZN36IOPresentmentCapabilitiesDisplayPipe34IOPresentmentCreateGammaDictionaryEjjP9__CFArray:
0x7FF812EA28E0 pushq %rbp 
0x7FF812EA28E1 movq %rsp, %rbp 
0x7FF812EA28E4 pushq %r15 
0x7FF812EA28E6 pushq %r14 
0x7FF812EA28E8 pushq %r13 
0x7FF812EA28EA pushq %r12 
0x7FF812EA28EC pushq %rbx 
0x7FF812EA28ED subq $0x68, %rsp 
0x7FF812EA28F1 movl %esi, -0x40(%rbp) 
0x7FF812EA28F4 movq $0x0, -0x38(%rbp) 
0x7FF812EA28FC cmpl $0x0, 0x1db4(%rdi) 
0x7FF812EA2903 je 0x7ff812ea2bdb 
0x7FF812EA2909 movq %rcx, %r14 
0x7FF812EA290C movq %rdi, %r12 
0x7FF812EA290F movl $0x1, %eax 
0x7FF812EA2914 movl %edx, -0x3c(%rbp) 
0x7FF812EA2917 movl %edx, %ecx 
0x7FF812EA2919 shll %cl, %eax 
0x7FF812EA291B cltq 
0x7FF812EA291D movq %rax, -0x88(%rbp) 
0x7FF812EA2924 movq 0x2d167a9d(%rip), %rax ; 
0x7FF812EA292B movq (%rax), %rax 
0x7FF812EA292E movq %rax, -0x30(%rbp) 
0x7FF812EA2932 leaq 0x2e7caf5f(%rip), %rax ; _kIOPresentmentNonAtomicApplicationPeriod
0x7FF812EA2939 movq (%rax), %rax 
0x7FF812EA293C movq %rax, -0x78(%rbp) 
0x7FF812EA2940 leaq 0x2e7cb041(%rip), %rax ; _kIOPresentmentType
0x7FF812EA2947 movq (%rax), %rax 
0x7FF812EA294A movq %rax, -0x70(%rbp) 
0x7FF812EA294E leaq 0x2e7cb063(%rip), %rax ; _kIOPresentmentFixedFormat
0x7FF812EA2955 movq (%rax), %rax 
0x7FF812EA2958 movq %rax, -0x68(%rbp) 
0x7FF812EA295C leaq 0x2e7cb02d(%rip), %rax ; _kIOPresentmentConfigurationID
0x7FF812EA2963 movq (%rax), %rax 
0x7FF812EA2966 movq %rax, -0x60(%rbp) 
0x7FF812EA296A leaq 0x2e7cb027(%rip), %rax ; _kIOPresentmentMinimumValue
0x7FF812EA2971 movq (%rax), %rax 
0x7FF812EA2974 movq %rax, -0x58(%rbp) 
0x7FF812EA2978 leaq 0x2e7cb021(%rip), %rax ; _kIOPresentmentMaximumValue
0x7FF812EA297F movq (%rax), %rax 
0x7FF812EA2982 movq %rax, -0x50(%rbp) 
0x7FF812EA2986 leaq 0x2e7cb01b(%rip), %rax ; _kIOPresentmentMaximumSize
0x7FF812EA298D movq (%rax), %rax 
0x7FF812EA2990 movq %rax, -0x48(%rbp) 
0x7FF812EA2994 xorl %ebx, %ebx 
0x7FF812EA2996 xorl %r13d, %r13d 
0x7FF812EA2999 xorl %r15d, %r15d 
0x7FF812EA299C movq %r14, -0x80(%rbp) 
0x7FF812EA29A0 testq %r15, %r15 
0x7FF812EA29A3 je 0x7ff812ea29ad 
0x7FF812EA29A5 movq %r15, %rdi 
0x7FF812EA29A8 callq _CFRelease 
0x7FF812EA29AD movq -0x88(%rbp), %rax 
0x7FF812EA29B4 testq %rax, 0x1dbc(%r12,%rbx) 
0x7FF812EA29BC je 0x7ff812ea2bb8 
0x7FF812EA29C2 movq %r12, %rdi 
0x7FF812EA29C5 movl -0x40(%rbp), %esi 
0x7FF812EA29C8 movl -0x3c(%rbp), %edx 
0x7FF812EA29CB xorl %ecx, %ecx 
0x7FF812EA29CD callq __ZN25IOPresentmentCapabilities34IOPresentmentCreateGammaDictionaryEjjP9__CFArray 
0x7FF812EA29D2 movq %rax, %r15 
0x7FF812EA29D5 movl $0x0, %eax 
0x7FF812EA29DA testq %r15, %r15 
0x7FF812EA29DD je 0x7ff812ea2bdd 
0x7FF812EA29E3 leaq (%r12,%rbx), %r14 
0x7FF812EA29E7 addq $0x1dc4, %r14 
0x7FF812EA29EE movl -0xc(%r14), %esi 
0x7FF812EA29F2 movq %r12, %rdi 
0x7FF812EA29F5 callq __ZNK25IOPresentmentCapabilities24AGDCFlagsToIOPresentmentE29AGDCExtendedCapabilityFlags_t 
0x7FF812EA29FA movq %r12, %rdi 
0x7FF812EA29FD movq %rax, %rsi 
0x7FF812EA2A00 movq %r15, %rdx 
0x7FF812EA2A03 callq __ZN25IOPresentmentCapabilities34IOPresentmentSetFlagsForDictionaryEyP14__CFDictionary 
0x7FF812EA2A08 movl $0xc, %esi 
0x7FF812EA2A0D movq -0x30(%rbp), %rdi 
0x7FF812EA2A11 movq %r14, %rdx 
0x7FF812EA2A14 callq _CFNumberCreate 
0x7FF812EA2A19 testq %rax, %rax 
0x7FF812EA2A1C je 0x7ff812ea2a38 
0x7FF812EA2A1E movq %rax, %r14 
0x7FF812EA2A21 movq %r15, %rdi 
0x7FF812EA2A24 movq -0x78(%rbp), %rsi 
0x7FF812EA2A28 movq %rax, %rdx 
0x7FF812EA2A2B callq _CFDictionarySetValue 
0x7FF812EA2A30 movq %r14, %rdi 
0x7FF812EA2A33 callq _CFRelease 
0x7FF812EA2A38 movl 0x1dc8(%r12,%rbx), %esi 
0x7FF812EA2A40 movq %r12, %rdi 
0x7FF812EA2A43 callq __ZNK25IOPresentmentCapabilities28AGDCGammaTypeToIOPresentmentE15AGDCGammaType_t 
0x7FF812EA2A48 movq %rax, -0x38(%rbp) 
0x7FF812EA2A4C movl $0x4, %esi 
0x7FF812EA2A51 movq -0x30(%rbp), %rdi 
0x7FF812EA2A55 leaq -0x38(%rbp), %rdx 
0x7FF812EA2A59 callq _CFNumberCreate 
0x7FF812EA2A5E testq %rax, %rax 
0x7FF812EA2A61 je 0x7ff812ea2a7d 
0x7FF812EA2A63 movq %rax, %r14 
0x7FF812EA2A66 movq %r15, %rdi 
0x7FF812EA2A69 movq -0x70(%rbp), %rsi 
0x7FF812EA2A6D movq %rax, %rdx 
0x7FF812EA2A70 callq _CFDictionarySetValue 
0x7FF812EA2A75 movq %r14, %rdi 
0x7FF812EA2A78 callq _CFRelease 
0x7FF812EA2A7D movl 0x1dcc(%r12,%rbx), %esi 
0x7FF812EA2A85 movq %r12, %rdi 
0x7FF812EA2A88 callq __ZNK25IOPresentmentCapabilities35AGDCGammaFixedFormatToIOPresentmentE22AGDCGammaFixedFormat_t 
0x7FF812EA2A8D movq %rax, -0x38(%rbp) 
0x7FF812EA2A91 movl $0x4, %esi 
0x7FF812EA2A96 movq -0x30(%rbp), %rdi 
0x7FF812EA2A9A leaq -0x38(%rbp), %rdx 
0x7FF812EA2A9E callq _CFNumberCreate 
0x7FF812EA2AA3 testq %rax, %rax 
0x7FF812EA2AA6 je 0x7ff812ea2ac2 
0x7FF812EA2AA8 movq %rax, %r14 
0x7FF812EA2AAB movq %r15, %rdi 
0x7FF812EA2AAE movq -0x68(%rbp), %rsi 
0x7FF812EA2AB2 movq %rax, %rdx 
0x7FF812EA2AB5 callq _CFDictionarySetValue 
0x7FF812EA2ABA movq %r14, %rdi 
0x7FF812EA2ABD callq _CFRelease 
0x7FF812EA2AC2 leaq (%r12,%rbx), %rdx 
0x7FF812EA2AC6 addq $0x1dd0, %rdx 
0x7FF812EA2ACD movl $0x4, %esi 
0x7FF812EA2AD2 movq -0x30(%rbp), %rdi 
0x7FF812EA2AD6 callq _CFNumberCreate 
0x7FF812EA2ADB testq %rax, %rax 
0x7FF812EA2ADE je 0x7ff812ea2afa 
0x7FF812EA2AE0 movq %rax, %r14 
0x7FF812EA2AE3 movq %r15, %rdi 
0x7FF812EA2AE6 movq -0x60(%rbp), %rsi 
0x7FF812EA2AEA movq %rax, %rdx 
0x7FF812EA2AED callq _CFDictionarySetValue 
0x7FF812EA2AF2 movq %r14, %rdi 
0x7FF812EA2AF5 callq _CFRelease 
0x7FF812EA2AFA leaq (%r12,%rbx), %rdx 
0x7FF812EA2AFE addq $0x1dd8, %rdx 
0x7FF812EA2B05 movl $0xc, %esi 
0x7FF812EA2B0A movq -0x30(%rbp), %rdi 
0x7FF812EA2B0E callq _CFNumberCreate 
0x7FF812EA2B13 testq %rax, %rax 
0x7FF812EA2B16 je 0x7ff812ea2b32 
0x7FF812EA2B18 movq %rax, %r14 
0x7FF812EA2B1B movq %r15, %rdi 
0x7FF812EA2B1E movq -0x58(%rbp), %rsi 
0x7FF812EA2B22 movq %rax, %rdx 
0x7FF812EA2B25 callq _CFDictionarySetValue 
0x7FF812EA2B2A movq %r14, %rdi 
0x7FF812EA2B2D callq _CFRelease 
0x7FF812EA2B32 leaq (%r12,%rbx), %rdx 
0x7FF812EA2B36 addq $0x1ddc, %rdx 
0x7FF812EA2B3D movl $0xc, %esi 
0x7FF812EA2B42 movq -0x30(%rbp), %rdi 
0x7FF812EA2B46 callq _CFNumberCreate 
0x7FF812EA2B4B testq %rax, %rax 
0x7FF812EA2B4E je 0x7ff812ea2b6a 
0x7FF812EA2B50 movq %rax, %r14 
0x7FF812EA2B53 movq %r15, %rdi 
0x7FF812EA2B56 movq -0x50(%rbp), %rsi 
0x7FF812EA2B5A movq %rax, %rdx 
0x7FF812EA2B5D callq _CFDictionarySetValue 
0x7FF812EA2B62 movq %r14, %rdi 
0x7FF812EA2B65 callq _CFRelease 
0x7FF812EA2B6A leaq (%r12,%rbx), %rdx 
0x7FF812EA2B6E addq $0x1de0, %rdx 
0x7FF812EA2B75 movl $0x4, %esi 
0x7FF812EA2B7A movq -0x30(%rbp), %rdi 
0x7FF812EA2B7E callq _CFNumberCreate 
0x7FF812EA2B83 testq %rax, %rax 
0x7FF812EA2B86 je 0x7ff812ea2ba2 
0x7FF812EA2B88 movq %rax, %r14 
0x7FF812EA2B8B movq %r15, %rdi 
0x7FF812EA2B8E movq -0x48(%rbp), %rsi 
0x7FF812EA2B92 movq %rax, %rdx 
0x7FF812EA2B95 callq _CFDictionarySetValue 
0x7FF812EA2B9A movq %r14, %rdi 
0x7FF812EA2B9D callq _CFRelease 
0x7FF812EA2BA2 movq -0x80(%rbp), %r14 
0x7FF812EA2BA6 testq %r14, %r14 
0x7FF812EA2BA9 je 0x7ff812ea2bbb 
0x7FF812EA2BAB movq %r14, %rdi 
0x7FF812EA2BAE movq %r15, %rsi 
0x7FF812EA2BB1 callq _CFArrayAppendValue 
0x7FF812EA2BB6 jmp 0x7ff812ea2bbb 
0x7FF812EA2BB8 xorl %r15d, %r15d 
0x7FF812EA2BBB incq %r13 
0x7FF812EA2BBE movl 0x1db4(%r12), %ecx 
0x7FF812EA2BC6 addq $0x32c, %rbx 
0x7FF812EA2BCD movq %r15, %rax 
0x7FF812EA2BD0 cmpq %rcx, %r13 
0x7FF812EA2BD3 jb 0x7ff812ea29a0 
0x7FF812EA2BD9 jmp 0x7ff812ea2bdd 
0x7FF812EA2BDB xorl %eax, %eax 
0x7FF812EA2BDD addq $0x68, %rsp 
0x7FF812EA2BE1 popq %rbx 
0x7FF812EA2BE2 popq %r12 
0x7FF812EA2BE4 popq %r13 
0x7FF812EA2BE6 popq %r14 
0x7FF812EA2BE8 popq %r15 
0x7FF812EA2BEA popq %rbp 
0x7FF812EA2BEB retq 
