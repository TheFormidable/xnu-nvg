__ZN25IOPresentmentCapabilities39__GatherAGDCDisplayPipelineCapabilitiesEv:
0x7FF812E9E9DC pushq %rbp 
0x7FF812E9E9DD movq %rsp, %rbp 
0x7FF812E9E9E0 pushq %r15 
0x7FF812E9E9E2 pushq %r14 
0x7FF812E9E9E4 pushq %r12 
0x7FF812E9E9E6 pushq %rbx 
0x7FF812E9E9E7 subq $0x20, %rsp 
0x7FF812E9E9EB movq 0x20(%rdi), %r12 
0x7FF812E9E9EF movl $0x808, %r14d 
0x7FF812E9E9F5 testq %r12, %r12 
0x7FF812E9E9F8 je 0x7ff812e9fad9 
0x7FF812E9E9FE cmpl $0x0, 0x10(%r12) 
0x7FF812E9EA04 je 0x7ff812e9fad9 
0x7FF812E9EA0A movq %rdi, %rbx 
0x7FF812E9EA0D leaq -0x38(%rbp), %r14 
0x7FF812E9EA11 movq $0x196c, (%r14) 
0x7FF812E9EA18 leaq 0x69f0(%rdi), %r15 
0x7FF812E9EA1F movl $0x196c, %esi 
0x7FF812E9EA24 movq %r15, %rdi 
0x7FF812E9EA27 callq ___bzero 
0x7FF812E9EA2C movl 0x50(%r12), %eax 
0x7FF812E9EA31 movl %eax, 0x69f0(%rbx) 
0x7FF812E9EA37 movabsq $0x800000010, %rax 
0x7FF812E9EA41 movq %rax, 0x69f4(%rbx) 
0x7FF812E9EA48 movl 0x20(%r12), %edi 
0x7FF812E9EA4D movl $0x196c, %ecx 
0x7FF812E9EA52 movl $0x711, %esi 
0x7FF812E9EA57 movq %r15, %rdx 
0x7FF812E9EA5A movq %r15, %r8 
0x7FF812E9EA5D movq %r14, %r9 
0x7FF812E9EA60 callq _IOConnectCallStructMethod 
0x7FF812E9EA65 testl %eax, %eax 
0x7FF812E9EA67 jne 0x7ff812e9eb1c 
0x7FF812E9EA6D cmpq $0x0, -0x38(%rbp) 
0x7FF812E9EA72 je 0x7ff812e9eb1c 
0x7FF812E9EA78 movq 0x2d1b9aa1(%rip), %rdi ; 
0x7FF812E9EA7F movl $0x1, %esi 
0x7FF812E9EA84 callq _os_log_type_enabled 
0x7FF812E9EA89 testb %al, %al 
0x7FF812E9EA8B je 0x7ff812e9eabc 
0x7FF812E9EA8D leaq -0x30(%rbp), %r8 
0x7FF812E9EA91 movw $0x0, (%r8) 
0x7FF812E9EA97 leaq -0xfa9e(%rip), %rdi ; 
0x7FF812E9EA9E movq 0x2d1b9a7b(%rip), %rsi ; 
0x7FF812E9EAA5 leaq 0xb3a4(%rip), %rcx ; string literal: "Info: AGDC Plane Scaler successful\n"
0x7FF812E9EAAC movl $0x1, %edx 
0x7FF812E9EAB1 movl $0x2, %r9d 
0x7FF812E9EAB7 callq __os_log_impl 
0x7FF812E9EABC cmpl $0x9, 0x69f8(%rbx) 
0x7FF812E9EAC3 jb 0x7ff812e9eb13 
0x7FF812E9EAC5 movq 0x2d1b9a54(%rip), %rdi ; 
0x7FF812E9EACC movl $0x1, %esi 
0x7FF812E9EAD1 callq _os_log_type_enabled 
0x7FF812E9EAD6 testb %al, %al 
0x7FF812E9EAD8 je 0x7ff812e9eb09 
0x7FF812E9EADA leaq -0x30(%rbp), %r8 
0x7FF812E9EADE movw $0x0, (%r8) 
0x7FF812E9EAE4 leaq -0xfaeb(%rip), %rdi ; 
0x7FF812E9EAEB movq 0x2d1b9a2e(%rip), %rsi ; 
0x7FF812E9EAF2 leaq 0xb387(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9EAF9 movl $0x1, %edx 
0x7FF812E9EAFE movl $0x2, %r9d 
0x7FF812E9EB04 callq __os_log_impl 
0x7FF812E9EB09 movl $0x8, 0x69f8(%rbx) 
0x7FF812E9EB13 movb $0x1, 0x434(%rbx) 
0x7FF812E9EB1A jmp 0x7ff812e9eb2f 
0x7FF812E9EB1C movl $0x2006, %r14d 
0x7FF812E9EB22 testb $0x1, 0x434(%rbx) 
0x7FF812E9EB29 je 0x7ff812e9fad9 
0x7FF812E9EB2F movl 0x69f8(%rbx), %eax 
0x7FF812E9EB35 testl %eax, %eax 
0x7FF812E9EB37 je 0x7ff812e9fad3 
0x7FF812E9EB3D movl %eax, 0x42c(%rbx) 
0x7FF812E9EB43 leaq -0x38(%rbp), %r14 
0x7FF812E9EB47 movq $0x196c, (%r14) 
0x7FF812E9EB4E leaq 0x5084(%rbx), %r15 
0x7FF812E9EB55 movl $0x196c, %esi 
0x7FF812E9EB5A movq %r15, %rdi 
0x7FF812E9EB5D callq ___bzero 
0x7FF812E9EB62 movq 0x20(%rbx), %rax 
0x7FF812E9EB66 movl 0x50(%rax), %ecx 
0x7FF812E9EB69 movl %ecx, 0x5084(%rbx) 
0x7FF812E9EB6F movabsq $0x800000008, %rcx 
0x7FF812E9EB79 movq %rcx, 0x5088(%rbx) 
0x7FF812E9EB80 movl 0x20(%rax), %edi 
0x7FF812E9EB83 movl $0x196c, %ecx 
0x7FF812E9EB88 movl $0x711, %esi 
0x7FF812E9EB8D movq %r15, %rdx 
0x7FF812E9EB90 movq %r15, %r8 
0x7FF812E9EB93 movq %r14, %r9 
0x7FF812E9EB96 callq _IOConnectCallStructMethod 
0x7FF812E9EB9B testl %eax, %eax 
0x7FF812E9EB9D jne 0x7ff812e9ec50 
0x7FF812E9EBA3 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9EBA8 je 0x7ff812e9ec50 
0x7FF812E9EBAE movq 0x2d1b996b(%rip), %rdi ; 
0x7FF812E9EBB5 movl $0x1, %esi 
0x7FF812E9EBBA callq _os_log_type_enabled 
0x7FF812E9EBBF testb %al, %al 
0x7FF812E9EBC1 je 0x7ff812e9ebf2 
0x7FF812E9EBC3 leaq -0x30(%rbp), %r8 
0x7FF812E9EBC7 movw $0x0, (%r8) 
0x7FF812E9EBCD leaq -0xfbd4(%rip), %rdi ; 
0x7FF812E9EBD4 movq 0x2d1b9945(%rip), %rsi ; 
0x7FF812E9EBDB leaq 0xb2be(%rip), %rcx ; string literal: "Info: AGDC Pipeline Scaler successful\n"
0x7FF812E9EBE2 movl $0x1, %edx 
0x7FF812E9EBE7 movl $0x2, %r9d 
0x7FF812E9EBED callq __os_log_impl 
0x7FF812E9EBF2 cmpl $0x9, 0x508c(%rbx) 
0x7FF812E9EBF9 jb 0x7ff812e9ec49 
0x7FF812E9EBFB movq 0x2d1b991e(%rip), %rdi ; 
0x7FF812E9EC02 movl $0x1, %esi 
0x7FF812E9EC07 callq _os_log_type_enabled 
0x7FF812E9EC0C testb %al, %al 
0x7FF812E9EC0E je 0x7ff812e9ec3f 
0x7FF812E9EC10 leaq -0x30(%rbp), %r8 
0x7FF812E9EC14 movw $0x0, (%r8) 
0x7FF812E9EC1A leaq -0xfc21(%rip), %rdi ; 
0x7FF812E9EC21 movq 0x2d1b98f8(%rip), %rsi ; 
0x7FF812E9EC28 leaq 0xb251(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9EC2F movl $0x1, %edx 
0x7FF812E9EC34 movl $0x2, %r9d 
0x7FF812E9EC3A callq __os_log_impl 
0x7FF812E9EC3F movl $0x8, 0x508c(%rbx) 
0x7FF812E9EC49 movb $0x1, 0x433(%rbx) 
0x7FF812E9EC50 movq $0x196c, (%r14) 
0x7FF812E9EC57 leaq 0x3718(%rbx), %r15 
0x7FF812E9EC5E movl $0x196c, %esi 
0x7FF812E9EC63 movq %r15, %rdi 
0x7FF812E9EC66 callq ___bzero 
0x7FF812E9EC6B movq 0x20(%rbx), %rax 
0x7FF812E9EC6F movl 0x50(%rax), %ecx 
0x7FF812E9EC72 movl %ecx, 0x3718(%rbx) 
0x7FF812E9EC78 movabsq $0x800000004, %rcx 
0x7FF812E9EC82 movq %rcx, 0x371c(%rbx) 
0x7FF812E9EC89 movl 0x20(%rax), %edi 
0x7FF812E9EC8C movl $0x196c, %ecx 
0x7FF812E9EC91 movl $0x711, %esi 
0x7FF812E9EC96 movq %r15, %rdx 
0x7FF812E9EC99 movq %r15, %r8 
0x7FF812E9EC9C movq %r14, %r9 
0x7FF812E9EC9F callq _IOConnectCallStructMethod 
0x7FF812E9ECA4 testl %eax, %eax 
0x7FF812E9ECA6 jne 0x7ff812e9ed59 
0x7FF812E9ECAC cmpq $0x0, -0x38(%rbp) 
0x7FF812E9ECB1 je 0x7ff812e9ed59 
0x7FF812E9ECB7 movq 0x2d1b9862(%rip), %rdi ; 
0x7FF812E9ECBE movl $0x1, %esi 
0x7FF812E9ECC3 callq _os_log_type_enabled 
0x7FF812E9ECC8 testb %al, %al 
0x7FF812E9ECCA je 0x7ff812e9ecfb 
0x7FF812E9ECCC leaq -0x30(%rbp), %r8 
0x7FF812E9ECD0 movw $0x0, (%r8) 
0x7FF812E9ECD6 leaq -0xfcdd(%rip), %rdi ; 
0x7FF812E9ECDD movq 0x2d1b983c(%rip), %rsi ; 
0x7FF812E9ECE4 leaq 0xb1e5(%rip), %rcx ; string literal: "Info: AGDC Linearization successful\n"
0x7FF812E9ECEB movl $0x1, %edx 
0x7FF812E9ECF0 movl $0x2, %r9d 
0x7FF812E9ECF6 callq __os_log_impl 
0x7FF812E9ECFB cmpl $0x9, 0x3720(%rbx) 
0x7FF812E9ED02 jb 0x7ff812e9ed52 
0x7FF812E9ED04 movq 0x2d1b9815(%rip), %rdi ; 
0x7FF812E9ED0B movl $0x1, %esi 
0x7FF812E9ED10 callq _os_log_type_enabled 
0x7FF812E9ED15 testb %al, %al 
0x7FF812E9ED17 je 0x7ff812e9ed48 
0x7FF812E9ED19 leaq -0x30(%rbp), %r8 
0x7FF812E9ED1D movw $0x0, (%r8) 
0x7FF812E9ED23 leaq -0xfd2a(%rip), %rdi ; 
0x7FF812E9ED2A movq 0x2d1b97ef(%rip), %rsi ; 
0x7FF812E9ED31 leaq 0xb148(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9ED38 movl $0x1, %edx 
0x7FF812E9ED3D movl $0x2, %r9d 
0x7FF812E9ED43 callq __os_log_impl 
0x7FF812E9ED48 movl $0x8, 0x3720(%rbx) 
0x7FF812E9ED52 movb $0x1, 0x432(%rbx) 
0x7FF812E9ED59 movq $0x196c, (%r14) 
0x7FF812E9ED60 leaq 0x1dac(%rbx), %r15 
0x7FF812E9ED67 movl $0x196c, %esi 
0x7FF812E9ED6C movq %r15, %rdi 
0x7FF812E9ED6F callq ___bzero 
0x7FF812E9ED74 movq 0x20(%rbx), %rax 
0x7FF812E9ED78 movl 0x50(%rax), %ecx 
0x7FF812E9ED7B movl %ecx, 0x1dac(%rbx) 
0x7FF812E9ED81 movabsq $0x800000002, %rcx 
0x7FF812E9ED8B movq %rcx, 0x1db0(%rbx) 
0x7FF812E9ED92 movl 0x20(%rax), %edi 
0x7FF812E9ED95 movl $0x196c, %ecx 
0x7FF812E9ED9A movl $0x711, %esi 
0x7FF812E9ED9F movq %r15, %rdx 
0x7FF812E9EDA2 movq %r15, %r8 
0x7FF812E9EDA5 movq %r14, %r9 
0x7FF812E9EDA8 callq _IOConnectCallStructMethod 
0x7FF812E9EDAD testl %eax, %eax 
0x7FF812E9EDAF jne 0x7ff812e9ee62 
0x7FF812E9EDB5 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9EDBA je 0x7ff812e9ee62 
0x7FF812E9EDC0 movq 0x2d1b9759(%rip), %rdi ; 
0x7FF812E9EDC7 movl $0x1, %esi 
0x7FF812E9EDCC callq _os_log_type_enabled 
0x7FF812E9EDD1 testb %al, %al 
0x7FF812E9EDD3 je 0x7ff812e9ee04 
0x7FF812E9EDD5 leaq -0x30(%rbp), %r8 
0x7FF812E9EDD9 movw $0x0, (%r8) 
0x7FF812E9EDDF leaq -0xfde6(%rip), %rdi ; 
0x7FF812E9EDE6 movq 0x2d1b9733(%rip), %rsi ; 
0x7FF812E9EDED leaq 0xb10c(%rip), %rcx ; string literal: "Info: AGDC Gamma successful\n"
0x7FF812E9EDF4 movl $0x1, %edx 
0x7FF812E9EDF9 movl $0x2, %r9d 
0x7FF812E9EDFF callq __os_log_impl 
0x7FF812E9EE04 cmpl $0x9, 0x1db4(%rbx) 
0x7FF812E9EE0B jb 0x7ff812e9ee5b 
0x7FF812E9EE0D movq 0x2d1b970c(%rip), %rdi ; 
0x7FF812E9EE14 movl $0x1, %esi 
0x7FF812E9EE19 callq _os_log_type_enabled 
0x7FF812E9EE1E testb %al, %al 
0x7FF812E9EE20 je 0x7ff812e9ee51 
0x7FF812E9EE22 leaq -0x30(%rbp), %r8 
0x7FF812E9EE26 movw $0x0, (%r8) 
0x7FF812E9EE2C leaq -0xfe33(%rip), %rdi ; 
0x7FF812E9EE33 movq 0x2d1b96e6(%rip), %rsi ; 
0x7FF812E9EE3A leaq 0xb03f(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9EE41 movl $0x1, %edx 
0x7FF812E9EE46 movl $0x2, %r9d 
0x7FF812E9EE4C callq __os_log_impl 
0x7FF812E9EE51 movl $0x8, 0x1db4(%rbx) 
0x7FF812E9EE5B movb $0x1, 0x431(%rbx) 
0x7FF812E9EE62 movq $0x196c, (%r14) 
0x7FF812E9EE69 leaq 0x440(%rbx), %r15 
0x7FF812E9EE70 movl $0x196c, %esi 
0x7FF812E9EE75 movq %r15, %rdi 
0x7FF812E9EE78 callq ___bzero 
0x7FF812E9EE7D movq 0x20(%rbx), %rax 
0x7FF812E9EE81 movl 0x50(%rax), %ecx 
0x7FF812E9EE84 movl %ecx, 0x440(%rbx) 
0x7FF812E9EE8A movabsq $0x800000001, %rcx 
0x7FF812E9EE94 movq %rcx, 0x444(%rbx) 
0x7FF812E9EE9B movl 0x20(%rax), %edi 
0x7FF812E9EE9E movl $0x196c, %ecx 
0x7FF812E9EEA3 movl $0x711, %esi 
0x7FF812E9EEA8 movq %r15, %rdx 
0x7FF812E9EEAB movq %r15, %r8 
0x7FF812E9EEAE movq %r14, %r9 
0x7FF812E9EEB1 callq _IOConnectCallStructMethod 
0x7FF812E9EEB6 testl %eax, %eax 
0x7FF812E9EEB8 jne 0x7ff812e9ef6b 
0x7FF812E9EEBE cmpq $0x0, -0x38(%rbp) 
0x7FF812E9EEC3 je 0x7ff812e9ef6b 
0x7FF812E9EEC9 movq 0x2d1b9650(%rip), %rdi ; 
0x7FF812E9EED0 movl $0x1, %esi 
0x7FF812E9EED5 callq _os_log_type_enabled 
0x7FF812E9EEDA testb %al, %al 
0x7FF812E9EEDC je 0x7ff812e9ef0d 
0x7FF812E9EEDE leaq -0x30(%rbp), %r8 
0x7FF812E9EEE2 movw $0x0, (%r8) 
0x7FF812E9EEE8 leaq -0xfeef(%rip), %rdi ; 
0x7FF812E9EEEF movq 0x2d1b962a(%rip), %rsi ; 
0x7FF812E9EEF6 leaq 0xb023(%rip), %rcx ; string literal: "Info: AGDC CSC successful\n"
0x7FF812E9EEFD movl $0x1, %edx 
0x7FF812E9EF02 movl $0x2, %r9d 
0x7FF812E9EF08 callq __os_log_impl 
0x7FF812E9EF0D cmpl $0x9, 0x448(%rbx) 
0x7FF812E9EF14 jb 0x7ff812e9ef64 
0x7FF812E9EF16 movq 0x2d1b9603(%rip), %rdi ; 
0x7FF812E9EF1D movl $0x1, %esi 
0x7FF812E9EF22 callq _os_log_type_enabled 
0x7FF812E9EF27 testb %al, %al 
0x7FF812E9EF29 je 0x7ff812e9ef5a 
0x7FF812E9EF2B leaq -0x30(%rbp), %r8 
0x7FF812E9EF2F movw $0x0, (%r8) 
0x7FF812E9EF35 leaq -0xff3c(%rip), %rdi ; 
0x7FF812E9EF3C movq 0x2d1b95dd(%rip), %rsi ; 
0x7FF812E9EF43 leaq 0xaf36(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9EF4A movl $0x1, %edx 
0x7FF812E9EF4F movl $0x2, %r9d 
0x7FF812E9EF55 callq __os_log_impl 
0x7FF812E9EF5A movl $0x8, 0x448(%rbx) 
0x7FF812E9EF64 movb $0x1, 0x430(%rbx) 
0x7FF812E9EF6B movq $0x196c, (%r14) 
0x7FF812E9EF72 leaq 0x9cc8(%rbx), %r15 
0x7FF812E9EF79 movl $0x196c, %esi 
0x7FF812E9EF7E movq %r15, %rdi 
0x7FF812E9EF81 callq ___bzero 
0x7FF812E9EF86 movq 0x20(%rbx), %rax 
0x7FF812E9EF8A movl 0x50(%rax), %ecx 
0x7FF812E9EF8D movl %ecx, 0x9cc8(%rbx) 
0x7FF812E9EF93 movabsq $0x800000040, %rcx 
0x7FF812E9EF9D movq %rcx, 0x9ccc(%rbx) 
0x7FF812E9EFA4 movl 0x20(%rax), %edi 
0x7FF812E9EFA7 movl $0x196c, %ecx 
0x7FF812E9EFAC movl $0x711, %esi 
0x7FF812E9EFB1 movq %r15, %rdx 
0x7FF812E9EFB4 movq %r15, %r8 
0x7FF812E9EFB7 movq %r14, %r9 
0x7FF812E9EFBA callq _IOConnectCallStructMethod 
0x7FF812E9EFBF testl %eax, %eax 
0x7FF812E9EFC1 jne 0x7ff812e9f074 
0x7FF812E9EFC7 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9EFCC je 0x7ff812e9f074 
0x7FF812E9EFD2 movq 0x2d1b9547(%rip), %rdi ; 
0x7FF812E9EFD9 movl $0x1, %esi 
0x7FF812E9EFDE callq _os_log_type_enabled 
0x7FF812E9EFE3 testb %al, %al 
0x7FF812E9EFE5 je 0x7ff812e9f016 
0x7FF812E9EFE7 leaq -0x30(%rbp), %r8 
0x7FF812E9EFEB movw $0x0, (%r8) 
0x7FF812E9EFF1 leaq -0xfff8(%rip), %rdi ; 
0x7FF812E9EFF8 movq 0x2d1b9521(%rip), %rsi ; 
0x7FF812E9EFFF leaq 0xaf3a(%rip), %rcx ; string literal: "Info: AGDC IB successful\n"
0x7FF812E9F006 movl $0x1, %edx 
0x7FF812E9F00B movl $0x2, %r9d 
0x7FF812E9F011 callq __os_log_impl 
0x7FF812E9F016 cmpl $0x9, 0x9cd0(%rbx) 
0x7FF812E9F01D jb 0x7ff812e9f06d 
0x7FF812E9F01F movq 0x2d1b94fa(%rip), %rdi ; 
0x7FF812E9F026 movl $0x1, %esi 
0x7FF812E9F02B callq _os_log_type_enabled 
0x7FF812E9F030 testb %al, %al 
0x7FF812E9F032 je 0x7ff812e9f063 
0x7FF812E9F034 leaq -0x30(%rbp), %r8 
0x7FF812E9F038 movw $0x0, (%r8) 
0x7FF812E9F03E leaq -0x10045(%rip), %rdi ; 
0x7FF812E9F045 movq 0x2d1b94d4(%rip), %rsi ; 
0x7FF812E9F04C leaq 0xae2d(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F053 movl $0x1, %edx 
0x7FF812E9F058 movl $0x2, %r9d 
0x7FF812E9F05E callq __os_log_impl 
0x7FF812E9F063 movl $0x8, 0x9cd0(%rbx) 
0x7FF812E9F06D movb $0x1, 0x436(%rbx) 
0x7FF812E9F074 movq $0x196c, (%r14) 
0x7FF812E9F07B leaq 0x835c(%rbx), %r15 
0x7FF812E9F082 movl $0x196c, %esi 
0x7FF812E9F087 movq %r15, %rdi 
0x7FF812E9F08A callq ___bzero 
0x7FF812E9F08F movq 0x20(%rbx), %rax 
0x7FF812E9F093 movl 0x50(%rax), %ecx 
0x7FF812E9F096 movl %ecx, 0x835c(%rbx) 
0x7FF812E9F09C movabsq $0x800000020, %rcx 
0x7FF812E9F0A6 movq %rcx, 0x8360(%rbx) 
0x7FF812E9F0AD movl 0x20(%rax), %edi 
0x7FF812E9F0B0 movl $0x196c, %ecx 
0x7FF812E9F0B5 movl $0x711, %esi 
0x7FF812E9F0BA movq %r15, %rdx 
0x7FF812E9F0BD movq %r15, %r8 
0x7FF812E9F0C0 movq %r14, %r9 
0x7FF812E9F0C3 callq _IOConnectCallStructMethod 
0x7FF812E9F0C8 testl %eax, %eax 
0x7FF812E9F0CA jne 0x7ff812e9f17d 
0x7FF812E9F0D0 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F0D5 je 0x7ff812e9f17d 
0x7FF812E9F0DB movq 0x2d1b943e(%rip), %rdi ; 
0x7FF812E9F0E2 movl $0x1, %esi 
0x7FF812E9F0E7 callq _os_log_type_enabled 
0x7FF812E9F0EC testb %al, %al 
0x7FF812E9F0EE je 0x7ff812e9f11f 
0x7FF812E9F0F0 leaq -0x30(%rbp), %r8 
0x7FF812E9F0F4 movw $0x0, (%r8) 
0x7FF812E9F0FA leaq -0x10101(%rip), %rdi ; 
0x7FF812E9F101 movq 0x2d1b9418(%rip), %rsi ; 
0x7FF812E9F108 leaq 0xae51(%rip), %rcx ; string literal: "Info: AGDC Rotation successful\n"
0x7FF812E9F10F movl $0x1, %edx 
0x7FF812E9F114 movl $0x2, %r9d 
0x7FF812E9F11A callq __os_log_impl 
0x7FF812E9F11F cmpl $0x9, 0x8364(%rbx) 
0x7FF812E9F126 jb 0x7ff812e9f176 
0x7FF812E9F128 movq 0x2d1b93f1(%rip), %rdi ; 
0x7FF812E9F12F movl $0x1, %esi 
0x7FF812E9F134 callq _os_log_type_enabled 
0x7FF812E9F139 testb %al, %al 
0x7FF812E9F13B je 0x7ff812e9f16c 
0x7FF812E9F13D leaq -0x30(%rbp), %r8 
0x7FF812E9F141 movw $0x0, (%r8) 
0x7FF812E9F147 leaq -0x1014e(%rip), %rdi ; 
0x7FF812E9F14E movq 0x2d1b93cb(%rip), %rsi ; 
0x7FF812E9F155 leaq 0xad24(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F15C movl $0x1, %edx 
0x7FF812E9F161 movl $0x2, %r9d 
0x7FF812E9F167 callq __os_log_impl 
0x7FF812E9F16C movl $0x8, 0x8364(%rbx) 
0x7FF812E9F176 movb $0x1, 0x435(%rbx) 
0x7FF812E9F17D movq $0x196c, (%r14) 
0x7FF812E9F184 leaq 0xe90c(%rbx), %r15 
0x7FF812E9F18B movl $0x196c, %esi 
0x7FF812E9F190 movq %r15, %rdi 
0x7FF812E9F193 callq ___bzero 
0x7FF812E9F198 movq 0x20(%rbx), %rax 
0x7FF812E9F19C movl 0x50(%rax), %ecx 
0x7FF812E9F19F movl %ecx, 0xe90c(%rbx) 
0x7FF812E9F1A5 movabsq $0x800000200, %rcx 
0x7FF812E9F1AF movq %rcx, 0xe910(%rbx) 
0x7FF812E9F1B6 movl 0x20(%rax), %edi 
0x7FF812E9F1B9 movl $0x196c, %ecx 
0x7FF812E9F1BE movl $0x711, %esi 
0x7FF812E9F1C3 movq %r15, %rdx 
0x7FF812E9F1C6 movq %r15, %r8 
0x7FF812E9F1C9 movq %r14, %r9 
0x7FF812E9F1CC callq _IOConnectCallStructMethod 
0x7FF812E9F1D1 testl %eax, %eax 
0x7FF812E9F1D3 jne 0x7ff812e9f286 
0x7FF812E9F1D9 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F1DE je 0x7ff812e9f286 
0x7FF812E9F1E4 movq 0x2d1b9335(%rip), %rdi ; 
0x7FF812E9F1EB movl $0x1, %esi 
0x7FF812E9F1F0 callq _os_log_type_enabled 
0x7FF812E9F1F5 testb %al, %al 
0x7FF812E9F1F7 je 0x7ff812e9f228 
0x7FF812E9F1F9 leaq -0x30(%rbp), %r8 
0x7FF812E9F1FD movw $0x0, (%r8) 
0x7FF812E9F203 leaq -0x1020a(%rip), %rdi ; 
0x7FF812E9F20A movq 0x2d1b930f(%rip), %rsi ; 
0x7FF812E9F211 leaq 0xad68(%rip), %rcx ; string literal: "Info: AGDC Mirror successful\n"
0x7FF812E9F218 movl $0x1, %edx 
0x7FF812E9F21D movl $0x2, %r9d 
0x7FF812E9F223 callq __os_log_impl 
0x7FF812E9F228 cmpl $0x9, 0xe914(%rbx) 
0x7FF812E9F22F jb 0x7ff812e9f27f 
0x7FF812E9F231 movq 0x2d1b92e8(%rip), %rdi ; 
0x7FF812E9F238 movl $0x1, %esi 
0x7FF812E9F23D callq _os_log_type_enabled 
0x7FF812E9F242 testb %al, %al 
0x7FF812E9F244 je 0x7ff812e9f275 
0x7FF812E9F246 leaq -0x30(%rbp), %r8 
0x7FF812E9F24A movw $0x0, (%r8) 
0x7FF812E9F250 leaq -0x10257(%rip), %rdi ; 
0x7FF812E9F257 movq 0x2d1b92c2(%rip), %rsi ; 
0x7FF812E9F25E leaq 0xac1b(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F265 movl $0x1, %edx 
0x7FF812E9F26A movl $0x2, %r9d 
0x7FF812E9F270 callq __os_log_impl 
0x7FF812E9F275 movl $0x8, 0xe914(%rbx) 
0x7FF812E9F27F movb $0x1, 0x439(%rbx) 
0x7FF812E9F286 movq $0x196c, (%r14) 
0x7FF812E9F28D leaq 0xb634(%rbx), %r15 
0x7FF812E9F294 movl $0x196c, %esi 
0x7FF812E9F299 movq %r15, %rdi 
0x7FF812E9F29C callq ___bzero 
0x7FF812E9F2A1 movq 0x20(%rbx), %rax 
0x7FF812E9F2A5 movl 0x50(%rax), %ecx 
0x7FF812E9F2A8 movl %ecx, 0xb634(%rbx) 
0x7FF812E9F2AE movabsq $0x800000080, %rcx 
0x7FF812E9F2B8 movq %rcx, 0xb638(%rbx) 
0x7FF812E9F2BF movl 0x20(%rax), %edi 
0x7FF812E9F2C2 movl $0x196c, %ecx 
0x7FF812E9F2C7 movl $0x711, %esi 
0x7FF812E9F2CC movq %r15, %rdx 
0x7FF812E9F2CF movq %r15, %r8 
0x7FF812E9F2D2 movq %r14, %r9 
0x7FF812E9F2D5 callq _IOConnectCallStructMethod 
0x7FF812E9F2DA testl %eax, %eax 
0x7FF812E9F2DC jne 0x7ff812e9f38f 
0x7FF812E9F2E2 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F2E7 je 0x7ff812e9f38f 
0x7FF812E9F2ED movq 0x2d1b922c(%rip), %rdi ; 
0x7FF812E9F2F4 movl $0x1, %esi 
0x7FF812E9F2F9 callq _os_log_type_enabled 
0x7FF812E9F2FE testb %al, %al 
0x7FF812E9F300 je 0x7ff812e9f331 
0x7FF812E9F302 leaq -0x30(%rbp), %r8 
0x7FF812E9F306 movw $0x0, (%r8) 
0x7FF812E9F30C leaq -0x10313(%rip), %rdi ; 
0x7FF812E9F313 movq 0x2d1b9206(%rip), %rsi ; 
0x7FF812E9F31A leaq 0xac7f(%rip), %rcx ; string literal: "Info: AGDC Queue successful\n"
0x7FF812E9F321 movl $0x1, %edx 
0x7FF812E9F326 movl $0x2, %r9d 
0x7FF812E9F32C callq __os_log_impl 
0x7FF812E9F331 cmpl $0x9, 0xb63c(%rbx) 
0x7FF812E9F338 jb 0x7ff812e9f388 
0x7FF812E9F33A movq 0x2d1b91df(%rip), %rdi ; 
0x7FF812E9F341 movl $0x1, %esi 
0x7FF812E9F346 callq _os_log_type_enabled 
0x7FF812E9F34B testb %al, %al 
0x7FF812E9F34D je 0x7ff812e9f37e 
0x7FF812E9F34F leaq -0x30(%rbp), %r8 
0x7FF812E9F353 movw $0x0, (%r8) 
0x7FF812E9F359 leaq -0x10360(%rip), %rdi ; 
0x7FF812E9F360 movq 0x2d1b91b9(%rip), %rsi ; 
0x7FF812E9F367 leaq 0xab12(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F36E movl $0x1, %edx 
0x7FF812E9F373 movl $0x2, %r9d 
0x7FF812E9F379 callq __os_log_impl 
0x7FF812E9F37E movl $0x8, 0xb63c(%rbx) 
0x7FF812E9F388 movb $0x1, 0x437(%rbx) 
0x7FF812E9F38F movq $0x196c, (%r14) 
0x7FF812E9F396 leaq 0xcfa0(%rbx), %r15 
0x7FF812E9F39D movl $0x196c, %esi 
0x7FF812E9F3A2 movq %r15, %rdi 
0x7FF812E9F3A5 callq ___bzero 
0x7FF812E9F3AA movq 0x20(%rbx), %rax 
0x7FF812E9F3AE movl 0x50(%rax), %ecx 
0x7FF812E9F3B1 movl %ecx, 0xcfa0(%rbx) 
0x7FF812E9F3B7 movabsq $0x800000100, %rcx 
0x7FF812E9F3C1 movq %rcx, 0xcfa4(%rbx) 
0x7FF812E9F3C8 movl 0x20(%rax), %edi 
0x7FF812E9F3CB movl $0x196c, %ecx 
0x7FF812E9F3D0 movl $0x711, %esi 
0x7FF812E9F3D5 movq %r15, %rdx 
0x7FF812E9F3D8 movq %r15, %r8 
0x7FF812E9F3DB movq %r14, %r9 
0x7FF812E9F3DE callq _IOConnectCallStructMethod 
0x7FF812E9F3E3 testl %eax, %eax 
0x7FF812E9F3E5 jne 0x7ff812e9f498 
0x7FF812E9F3EB cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F3F0 je 0x7ff812e9f498 
0x7FF812E9F3F6 movq 0x2d1b9123(%rip), %rdi ; 
0x7FF812E9F3FD movl $0x1, %esi 
0x7FF812E9F402 callq _os_log_type_enabled 
0x7FF812E9F407 testb %al, %al 
0x7FF812E9F409 je 0x7ff812e9f43a 
0x7FF812E9F40B leaq -0x30(%rbp), %r8 
0x7FF812E9F40F movw $0x0, (%r8) 
0x7FF812E9F415 leaq -0x1041c(%rip), %rdi ; 
0x7FF812E9F41C movq 0x2d1b90fd(%rip), %rsi ; 
0x7FF812E9F423 leaq 0xab76(%rip), %rcx ; string literal: "Info: AGDC Queue successful\n"
0x7FF812E9F42A movl $0x1, %edx 
0x7FF812E9F42F movl $0x2, %r9d 
0x7FF812E9F435 callq __os_log_impl 
0x7FF812E9F43A cmpl $0x9, 0xcfa8(%rbx) 
0x7FF812E9F441 jb 0x7ff812e9f491 
0x7FF812E9F443 movq 0x2d1b90d6(%rip), %rdi ; 
0x7FF812E9F44A movl $0x1, %esi 
0x7FF812E9F44F callq _os_log_type_enabled 
0x7FF812E9F454 testb %al, %al 
0x7FF812E9F456 je 0x7ff812e9f487 
0x7FF812E9F458 leaq -0x30(%rbp), %r8 
0x7FF812E9F45C movw $0x0, (%r8) 
0x7FF812E9F462 leaq -0x10469(%rip), %rdi ; 
0x7FF812E9F469 movq 0x2d1b90b0(%rip), %rsi ; 
0x7FF812E9F470 leaq 0xaa09(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F477 movl $0x1, %edx 
0x7FF812E9F47C movl $0x2, %r9d 
0x7FF812E9F482 callq __os_log_impl 
0x7FF812E9F487 movl $0x8, 0xcfa8(%rbx) 
0x7FF812E9F491 movb $0x1, 0x438(%rbx) 
0x7FF812E9F498 movq $0x196c, (%r14) 
0x7FF812E9F49F leaq 0x10278(%rbx), %r15 
0x7FF812E9F4A6 movl $0x196c, %esi 
0x7FF812E9F4AB movq %r15, %rdi 
0x7FF812E9F4AE callq ___bzero 
0x7FF812E9F4B3 movq 0x20(%rbx), %rax 
0x7FF812E9F4B7 movl 0x50(%rax), %ecx 
0x7FF812E9F4BA movl %ecx, 0x10278(%rbx) 
0x7FF812E9F4C0 movabsq $0x800000400, %rcx 
0x7FF812E9F4CA movq %rcx, 0x1027c(%rbx) 
0x7FF812E9F4D1 movl 0x20(%rax), %edi 
0x7FF812E9F4D4 movl $0x196c, %ecx 
0x7FF812E9F4D9 movl $0x711, %esi 
0x7FF812E9F4DE movq %r15, %rdx 
0x7FF812E9F4E1 movq %r15, %r8 
0x7FF812E9F4E4 movq %r14, %r9 
0x7FF812E9F4E7 callq _IOConnectCallStructMethod 
0x7FF812E9F4EC testl %eax, %eax 
0x7FF812E9F4EE jne 0x7ff812e9f5a1 
0x7FF812E9F4F4 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F4F9 je 0x7ff812e9f5a1 
0x7FF812E9F4FF movq 0x2d1b901a(%rip), %rdi ; 
0x7FF812E9F506 movl $0x1, %esi 
0x7FF812E9F50B callq _os_log_type_enabled 
0x7FF812E9F510 testb %al, %al 
0x7FF812E9F512 je 0x7ff812e9f543 
0x7FF812E9F514 leaq -0x30(%rbp), %r8 
0x7FF812E9F518 movw $0x0, (%r8) 
0x7FF812E9F51E leaq -0x10525(%rip), %rdi ; 
0x7FF812E9F525 movq 0x2d1b8ff4(%rip), %rsi ; 
0x7FF812E9F52C leaq 0xaa8d(%rip), %rcx ; string literal: "Info: AGDC Format Convert successful\n"
0x7FF812E9F533 movl $0x1, %edx 
0x7FF812E9F538 movl $0x2, %r9d 
0x7FF812E9F53E callq __os_log_impl 
0x7FF812E9F543 cmpl $0x9, 0x10280(%rbx) 
0x7FF812E9F54A jb 0x7ff812e9f59a 
0x7FF812E9F54C movq 0x2d1b8fcd(%rip), %rdi ; 
0x7FF812E9F553 movl $0x1, %esi 
0x7FF812E9F558 callq _os_log_type_enabled 
0x7FF812E9F55D testb %al, %al 
0x7FF812E9F55F je 0x7ff812e9f590 
0x7FF812E9F561 leaq -0x30(%rbp), %r8 
0x7FF812E9F565 movw $0x0, (%r8) 
0x7FF812E9F56B leaq -0x10572(%rip), %rdi ; 
0x7FF812E9F572 movq 0x2d1b8fa7(%rip), %rsi ; 
0x7FF812E9F579 leaq 0xa900(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F580 movl $0x1, %edx 
0x7FF812E9F585 movl $0x2, %r9d 
0x7FF812E9F58B callq __os_log_impl 
0x7FF812E9F590 movl $0x8, 0x10280(%rbx) 
0x7FF812E9F59A movb $0x1, 0x43a(%rbx) 
0x7FF812E9F5A1 movq $0x196c, (%r14) 
0x7FF812E9F5A8 leaq 0x11be4(%rbx), %r15 
0x7FF812E9F5AF movl $0x196c, %esi 
0x7FF812E9F5B4 movq %r15, %rdi 
0x7FF812E9F5B7 callq ___bzero 
0x7FF812E9F5BC movq 0x20(%rbx), %rax 
0x7FF812E9F5C0 movl 0x50(%rax), %ecx 
0x7FF812E9F5C3 movl %ecx, 0x11be4(%rbx) 
0x7FF812E9F5C9 movabsq $0x800000800, %rcx 
0x7FF812E9F5D3 movq %rcx, 0x11be8(%rbx) 
0x7FF812E9F5DA movl 0x20(%rax), %edi 
0x7FF812E9F5DD movl $0x196c, %ecx 
0x7FF812E9F5E2 movl $0x711, %esi 
0x7FF812E9F5E7 movq %r15, %rdx 
0x7FF812E9F5EA movq %r15, %r8 
0x7FF812E9F5ED movq %r14, %r9 
0x7FF812E9F5F0 callq _IOConnectCallStructMethod 
0x7FF812E9F5F5 testl %eax, %eax 
0x7FF812E9F5F7 jne 0x7ff812e9f6aa 
0x7FF812E9F5FD cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F602 je 0x7ff812e9f6aa 
0x7FF812E9F608 movq 0x2d1b8f11(%rip), %rdi ; 
0x7FF812E9F60F movl $0x1, %esi 
0x7FF812E9F614 callq _os_log_type_enabled 
0x7FF812E9F619 testb %al, %al 
0x7FF812E9F61B je 0x7ff812e9f64c 
0x7FF812E9F61D leaq -0x30(%rbp), %r8 
0x7FF812E9F621 movw $0x0, (%r8) 
0x7FF812E9F627 leaq -0x1062e(%rip), %rdi ; 
0x7FF812E9F62E movq 0x2d1b8eeb(%rip), %rsi ; 
0x7FF812E9F635 leaq 0xa9b4(%rip), %rcx ; string literal: "Info: AGDC HDRScaler successful\n"
0x7FF812E9F63C movl $0x1, %edx 
0x7FF812E9F641 movl $0x2, %r9d 
0x7FF812E9F647 callq __os_log_impl 
0x7FF812E9F64C cmpl $0x9, 0x11bec(%rbx) 
0x7FF812E9F653 jb 0x7ff812e9f6a3 
0x7FF812E9F655 movq 0x2d1b8ec4(%rip), %rdi ; 
0x7FF812E9F65C movl $0x1, %esi 
0x7FF812E9F661 callq _os_log_type_enabled 
0x7FF812E9F666 testb %al, %al 
0x7FF812E9F668 je 0x7ff812e9f699 
0x7FF812E9F66A leaq -0x30(%rbp), %r8 
0x7FF812E9F66E movw $0x0, (%r8) 
0x7FF812E9F674 leaq -0x1067b(%rip), %rdi ; 
0x7FF812E9F67B movq 0x2d1b8e9e(%rip), %rsi ; 
0x7FF812E9F682 leaq 0xa7f7(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F689 movl $0x1, %edx 
0x7FF812E9F68E movl $0x2, %r9d 
0x7FF812E9F694 callq __os_log_impl 
0x7FF812E9F699 movl $0x8, 0x11bec(%rbx) 
0x7FF812E9F6A3 movb $0x1, 0x43b(%rbx) 
0x7FF812E9F6AA movq $0x196c, (%r14) 
0x7FF812E9F6B1 leaq 0x13550(%rbx), %r15 
0x7FF812E9F6B8 movl $0x196c, %esi 
0x7FF812E9F6BD movq %r15, %rdi 
0x7FF812E9F6C0 callq ___bzero 
0x7FF812E9F6C5 movq 0x20(%rbx), %rax 
0x7FF812E9F6C9 movl 0x50(%rax), %ecx 
0x7FF812E9F6CC movl %ecx, 0x13550(%rbx) 
0x7FF812E9F6D2 movabsq $0x800001000, %rcx 
0x7FF812E9F6DC movq %rcx, 0x13554(%rbx) 
0x7FF812E9F6E3 movl 0x20(%rax), %edi 
0x7FF812E9F6E6 movl $0x196c, %ecx 
0x7FF812E9F6EB movl $0x711, %esi 
0x7FF812E9F6F0 movq %r15, %rdx 
0x7FF812E9F6F3 movq %r15, %r8 
0x7FF812E9F6F6 movq %r14, %r9 
0x7FF812E9F6F9 callq _IOConnectCallStructMethod 
0x7FF812E9F6FE testl %eax, %eax 
0x7FF812E9F700 jne 0x7ff812e9f7b3 
0x7FF812E9F706 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F70B je 0x7ff812e9f7b3 
0x7FF812E9F711 movq 0x2d1b8e08(%rip), %rdi ; 
0x7FF812E9F718 movl $0x1, %esi 
0x7FF812E9F71D callq _os_log_type_enabled 
0x7FF812E9F722 testb %al, %al 
0x7FF812E9F724 je 0x7ff812e9f755 
0x7FF812E9F726 leaq -0x30(%rbp), %r8 
0x7FF812E9F72A movw $0x0, (%r8) 
0x7FF812E9F730 leaq -0x10737(%rip), %rdi ; 
0x7FF812E9F737 movq 0x2d1b8de2(%rip), %rsi ; 
0x7FF812E9F73E leaq 0xa8db(%rip), %rcx ; string literal: "Info: AGDC PlaneCSC successful\n"
0x7FF812E9F745 movl $0x1, %edx 
0x7FF812E9F74A movl $0x2, %r9d 
0x7FF812E9F750 callq __os_log_impl 
0x7FF812E9F755 cmpl $0x9, 0x13558(%rbx) 
0x7FF812E9F75C jb 0x7ff812e9f7ac 
0x7FF812E9F75E movq 0x2d1b8dbb(%rip), %rdi ; 
0x7FF812E9F765 movl $0x1, %esi 
0x7FF812E9F76A callq _os_log_type_enabled 
0x7FF812E9F76F testb %al, %al 
0x7FF812E9F771 je 0x7ff812e9f7a2 
0x7FF812E9F773 leaq -0x30(%rbp), %r8 
0x7FF812E9F777 movw $0x0, (%r8) 
0x7FF812E9F77D leaq -0x10784(%rip), %rdi ; 
0x7FF812E9F784 movq 0x2d1b8d95(%rip), %rsi ; 
0x7FF812E9F78B leaq 0xa6ee(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F792 movl $0x1, %edx 
0x7FF812E9F797 movl $0x2, %r9d 
0x7FF812E9F79D callq __os_log_impl 
0x7FF812E9F7A2 movl $0x8, 0x13558(%rbx) 
0x7FF812E9F7AC movb $0x1, 0x43c(%rbx) 
0x7FF812E9F7B3 movq $0x196c, (%r14) 
0x7FF812E9F7BA leaq 0x14ebc(%rbx), %r15 
0x7FF812E9F7C1 movl $0x196c, %esi 
0x7FF812E9F7C6 movq %r15, %rdi 
0x7FF812E9F7C9 callq ___bzero 
0x7FF812E9F7CE movq 0x20(%rbx), %rax 
0x7FF812E9F7D2 movl 0x50(%rax), %ecx 
0x7FF812E9F7D5 movl %ecx, 0x14ebc(%rbx) 
0x7FF812E9F7DB movabsq $0x800002000, %rcx 
0x7FF812E9F7E5 movq %rcx, 0x14ec0(%rbx) 
0x7FF812E9F7EC movl 0x20(%rax), %edi 
0x7FF812E9F7EF movl $0x196c, %ecx 
0x7FF812E9F7F4 movl $0x711, %esi 
0x7FF812E9F7F9 movq %r15, %rdx 
0x7FF812E9F7FC movq %r15, %r8 
0x7FF812E9F7FF movq %r14, %r9 
0x7FF812E9F802 callq _IOConnectCallStructMethod 
0x7FF812E9F807 testl %eax, %eax 
0x7FF812E9F809 jne 0x7ff812e9f8bc 
0x7FF812E9F80F cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F814 je 0x7ff812e9f8bc 
0x7FF812E9F81A movq 0x2d1b8cff(%rip), %rdi ; 
0x7FF812E9F821 movl $0x1, %esi 
0x7FF812E9F826 callq _os_log_type_enabled 
0x7FF812E9F82B testb %al, %al 
0x7FF812E9F82D je 0x7ff812e9f85e 
0x7FF812E9F82F leaq -0x30(%rbp), %r8 
0x7FF812E9F833 movw $0x0, (%r8) 
0x7FF812E9F839 leaq -0x10840(%rip), %rdi ; 
0x7FF812E9F840 movq 0x2d1b8cd9(%rip), %rsi ; 
0x7FF812E9F847 leaq 0xa7f2(%rip), %rcx ; string literal: "Info: AGDC 3DLUT successful\n"
0x7FF812E9F84E movl $0x1, %edx 
0x7FF812E9F853 movl $0x2, %r9d 
0x7FF812E9F859 callq __os_log_impl 
0x7FF812E9F85E cmpl $0x9, 0x14ec4(%rbx) 
0x7FF812E9F865 jb 0x7ff812e9f8b5 
0x7FF812E9F867 movq 0x2d1b8cb2(%rip), %rdi ; 
0x7FF812E9F86E movl $0x1, %esi 
0x7FF812E9F873 callq _os_log_type_enabled 
0x7FF812E9F878 testb %al, %al 
0x7FF812E9F87A je 0x7ff812e9f8ab 
0x7FF812E9F87C leaq -0x30(%rbp), %r8 
0x7FF812E9F880 movw $0x0, (%r8) 
0x7FF812E9F886 leaq -0x1088d(%rip), %rdi ; 
0x7FF812E9F88D movq 0x2d1b8c8c(%rip), %rsi ; 
0x7FF812E9F894 leaq 0xa5e5(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F89B movl $0x1, %edx 
0x7FF812E9F8A0 movl $0x2, %r9d 
0x7FF812E9F8A6 callq __os_log_impl 
0x7FF812E9F8AB movl $0x8, 0x14ec4(%rbx) 
0x7FF812E9F8B5 movb $0x1, 0x43d(%rbx) 
0x7FF812E9F8BC movq $0x196c, (%r14) 
0x7FF812E9F8C3 leaq 0x16828(%rbx), %r15 
0x7FF812E9F8CA movl $0x196c, %esi 
0x7FF812E9F8CF movq %r15, %rdi 
0x7FF812E9F8D2 callq ___bzero 
0x7FF812E9F8D7 movq 0x20(%rbx), %rax 
0x7FF812E9F8DB movl 0x50(%rax), %ecx 
0x7FF812E9F8DE movl %ecx, 0x16828(%rbx) 
0x7FF812E9F8E4 movabsq $0x800004000, %rcx 
0x7FF812E9F8EE movq %rcx, 0x1682c(%rbx) 
0x7FF812E9F8F5 movl 0x20(%rax), %edi 
0x7FF812E9F8F8 movl $0x196c, %ecx 
0x7FF812E9F8FD movl $0x711, %esi 
0x7FF812E9F902 movq %r15, %rdx 
0x7FF812E9F905 movq %r15, %r8 
0x7FF812E9F908 movq %r14, %r9 
0x7FF812E9F90B callq _IOConnectCallStructMethod 
0x7FF812E9F910 testl %eax, %eax 
0x7FF812E9F912 jne 0x7ff812e9f9c5 
0x7FF812E9F918 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9F91D je 0x7ff812e9f9c5 
0x7FF812E9F923 movq 0x2d1b8bf6(%rip), %rdi ; 
0x7FF812E9F92A movl $0x1, %esi 
0x7FF812E9F92F callq _os_log_type_enabled 
0x7FF812E9F934 testb %al, %al 
0x7FF812E9F936 je 0x7ff812e9f967 
0x7FF812E9F938 leaq -0x30(%rbp), %r8 
0x7FF812E9F93C movw $0x0, (%r8) 
0x7FF812E9F942 leaq -0x10949(%rip), %rdi ; 
0x7FF812E9F949 movq 0x2d1b8bd0(%rip), %rsi ; 
0x7FF812E9F950 leaq 0xa709(%rip), %rcx ; string literal: "Info: AGDC PixelProcessing successful\n"
0x7FF812E9F957 movl $0x1, %edx 
0x7FF812E9F95C movl $0x2, %r9d 
0x7FF812E9F962 callq __os_log_impl 
0x7FF812E9F967 cmpl $0x9, 0x16830(%rbx) 
0x7FF812E9F96E jb 0x7ff812e9f9be 
0x7FF812E9F970 movq 0x2d1b8ba9(%rip), %rdi ; 
0x7FF812E9F977 movl $0x1, %esi 
0x7FF812E9F97C callq _os_log_type_enabled 
0x7FF812E9F981 testb %al, %al 
0x7FF812E9F983 je 0x7ff812e9f9b4 
0x7FF812E9F985 leaq -0x30(%rbp), %r8 
0x7FF812E9F989 movw $0x0, (%r8) 
0x7FF812E9F98F leaq -0x10996(%rip), %rdi ; 
0x7FF812E9F996 movq 0x2d1b8b83(%rip), %rsi ; 
0x7FF812E9F99D leaq 0xa4dc(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9F9A4 movl $0x1, %edx 
0x7FF812E9F9A9 movl $0x2, %r9d 
0x7FF812E9F9AF callq __os_log_impl 
0x7FF812E9F9B4 movl $0x8, 0x16830(%rbx) 
0x7FF812E9F9BE movb $0x1, 0x43e(%rbx) 
0x7FF812E9F9C5 movq $0x196c, (%r14) 
0x7FF812E9F9CC leaq 0x18194(%rbx), %r15 
0x7FF812E9F9D3 movl $0x196c, %esi 
0x7FF812E9F9D8 movq %r15, %rdi 
0x7FF812E9F9DB callq ___bzero 
0x7FF812E9F9E0 movq 0x20(%rbx), %rax 
0x7FF812E9F9E4 movl 0x50(%rax), %ecx 
0x7FF812E9F9E7 movl %ecx, 0x18194(%rbx) 
0x7FF812E9F9ED movabsq $0x800008000, %rcx 
0x7FF812E9F9F7 movq %rcx, 0x18198(%rbx) 
0x7FF812E9F9FE movl 0x20(%rax), %edi 
0x7FF812E9FA01 movl $0x196c, %ecx 
0x7FF812E9FA06 movl $0x711, %esi 
0x7FF812E9FA0B movq %r15, %rdx 
0x7FF812E9FA0E movq %r15, %r8 
0x7FF812E9FA11 movq %r14, %r9 
0x7FF812E9FA14 callq _IOConnectCallStructMethod 
0x7FF812E9FA19 xorl %r14d, %r14d 
0x7FF812E9FA1C testl %eax, %eax 
0x7FF812E9FA1E jne 0x7ff812e9fad9 
0x7FF812E9FA24 cmpq $0x0, -0x38(%rbp) 
0x7FF812E9FA29 je 0x7ff812e9fad9 
0x7FF812E9FA2F movq 0x2d1b8aea(%rip), %rdi ; 
0x7FF812E9FA36 movl $0x1, %esi 
0x7FF812E9FA3B callq _os_log_type_enabled 
0x7FF812E9FA40 testb %al, %al 
0x7FF812E9FA42 je 0x7ff812e9fa73 
0x7FF812E9FA44 leaq -0x30(%rbp), %r8 
0x7FF812E9FA48 movw $0x0, (%r8) 
0x7FF812E9FA4E leaq -0x10a55(%rip), %rdi ; 
0x7FF812E9FA55 movq 0x2d1b8ac4(%rip), %rsi ; 
0x7FF812E9FA5C leaq 0xa62d(%rip), %rcx ; string literal: "Info: AGDC Cursor successful\n"
0x7FF812E9FA63 movl $0x1, %edx 
0x7FF812E9FA68 movl $0x2, %r9d 
0x7FF812E9FA6E callq __os_log_impl 
0x7FF812E9FA73 cmpl $0x9, 0x1819c(%rbx) 
0x7FF812E9FA7A jb 0x7ff812e9faca 
0x7FF812E9FA7C movq 0x2d1b8a9d(%rip), %rdi ; 
0x7FF812E9FA83 movl $0x1, %esi 
0x7FF812E9FA88 callq _os_log_type_enabled 
0x7FF812E9FA8D testb %al, %al 
0x7FF812E9FA8F je 0x7ff812e9fac0 
0x7FF812E9FA91 leaq -0x30(%rbp), %r8 
0x7FF812E9FA95 movw $0x0, (%r8) 
0x7FF812E9FA9B leaq -0x10aa2(%rip), %rdi ; 
0x7FF812E9FAA2 movq 0x2d1b8a77(%rip), %rsi ; 
0x7FF812E9FAA9 leaq 0xa3d0(%rip), %rcx ; string literal: "Warning: Incorrect entry count\n"
0x7FF812E9FAB0 movl $0x1, %edx 
0x7FF812E9FAB5 movl $0x2, %r9d 
0x7FF812E9FABB callq __os_log_impl 
0x7FF812E9FAC0 movl $0x8, 0x1819c(%rbx) 
0x7FF812E9FACA movb $0x1, 0x43f(%rbx) 
0x7FF812E9FAD1 jmp 0x7ff812e9fad9 
0x7FF812E9FAD3 movl $0x2006, %r14d 
0x7FF812E9FAD9 movl %r14d, %eax 
0x7FF812E9FADC addq $0x20, %rsp 
0x7FF812E9FAE0 popq %rbx 
0x7FF812E9FAE1 popq %r12 
0x7FF812E9FAE3 popq %r14 
0x7FF812E9FAE5 popq %r15 
0x7FF812E9FAE7 popq %rbp 
0x7FF812E9FAE8 retq 
0x7FF812E9FAE9 nop 
