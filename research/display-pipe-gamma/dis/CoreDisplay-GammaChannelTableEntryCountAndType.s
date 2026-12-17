__ZNK11CoreDisplay15IOPCapabilities34GammaChannelTableEntryCountAndTypeEv:
0x7FF80405DDD8 pushq %rbp 
0x7FF80405DDD9 movq %rsp, %rbp 
0x7FF80405DDDC pushq %r15 
0x7FF80405DDDE pushq %r14 
0x7FF80405DDE0 pushq %rbx 
0x7FF80405DDE1 pushq %rax 
0x7FF80405DDE2 movq %rdi, %r14 
0x7FF80405DDE5 leaq 0x10(%rdi), %rbx 
0x7FF80405DDE9 movq %rbx, %rdi 
0x7FF80405DDEC callq __ZNSt3__118shared_timed_mutex11lock_sharedEv 
0x7FF80405DDF1 movq 0x8(%r14), %rax 
0x7FF80405DDF5 testq %rax, %rax 
0x7FF80405DDF8 je 0x7ff80405dfa3 
0x7FF80405DDFE movq 0xb0(%rax), %rax 
0x7FF80405DE05 movq 0x90(%rax), %rcx 
0x7FF80405DE0C movq 0x88(%rcx), %rax 
0x7FF80405DE13 testq %rax, %rax 
0x7FF80405DE16 je 0x7ff80405dfb1 
0x7FF80405DE1C movq 0x90(%rcx), %rcx 
0x7FF80405DE23 addq $0x30, %rcx 
0x7FF80405DE27 movl $0x10, %r15d 
0x7FF80405DE2D xorl %edx, %edx 
0x7FF80405DE2F xorl %r14d, %r14d 
0x7FF80405DE32 movq -0x20(%rcx), %rdi 
0x7FF80405DE36 movq (%rcx), %rsi 
0x7FF80405DE39 btl $0x9, %edi 
0x7FF80405DE3D jae 0x7ff80405de59 
0x7FF80405DE3F cmpq $0x10, %rdx 
0x7FF80405DE43 jb 0x7ff80405deec 
0x7FF80405DE49 movl %r15d, %r8d 
0x7FF80405DE4C andl $0x3c08, %r8d 
0x7FF80405DE53 jne 0x7ff80405deec 
0x7FF80405DE59 btl $0x8, %edi 
0x7FF80405DE5D jae 0x7ff80405de79 
0x7FF80405DE5F cmpq $0xc, %rdx 
0x7FF80405DE63 jb 0x7ff80405df0d 
0x7FF80405DE69 movl %r15d, %r8d 
0x7FF80405DE6C andl $0x3c08, %r8d 
0x7FF80405DE73 jne 0x7ff80405df0d 
0x7FF80405DE79 testb %dil, %dil 
0x7FF80405DE7C jns 0x7ff80405de98 
0x7FF80405DE7E cmpq $0xa, %rdx 
0x7FF80405DE82 jb 0x7ff80405df2e 
0x7FF80405DE88 movl %r15d, %r8d 
0x7FF80405DE8B andl $0x3c08, %r8d 
0x7FF80405DE92 jne 0x7ff80405df2e 
0x7FF80405DE98 testb $0x40, %dil 
0x7FF80405DE9C je 0x7ff80405deb8 
0x7FF80405DE9E cmpq $0x8, %rdx 
0x7FF80405DEA2 jb 0x7ff80405df67 
0x7FF80405DEA8 movl %r15d, %r8d 
0x7FF80405DEAB andl $0x3c08, %r8d 
0x7FF80405DEB2 jne 0x7ff80405df67 
0x7FF80405DEB8 testb $0x10, %dil 
0x7FF80405DEBC je 0x7ff80405ded8 
0x7FF80405DEBE cmpq $0x8, %rdx 
0x7FF80405DEC2 jb 0x7ff80405df67 
0x7FF80405DEC8 movl %r15d, %r8d 
0x7FF80405DECB andl $0x3c08, %r8d 
0x7FF80405DED2 jne 0x7ff80405df67 
0x7FF80405DED8 movl %edi, %r8d 
0x7FF80405DEDB shrl $0xd, %r8d 
0x7FF80405DEDF cmpq $0x10, %rdx 
0x7FF80405DEE3 setb %r9b 
0x7FF80405DEE7 testb %r9b, %r8b 
0x7FF80405DEEA je 0x7ff80405def9 
0x7FF80405DEEC movq %rdi, %r15 
0x7FF80405DEEF movq %rsi, %r14 
0x7FF80405DEF2 movl $0x10, %edx 
0x7FF80405DEF7 jmp 0x7ff80405df72 
0x7FF80405DEF9 movl %edi, %r8d 
0x7FF80405DEFC shrl $0xc, %r8d 
0x7FF80405DF00 cmpq $0xc, %rdx 
0x7FF80405DF04 setb %r9b 
0x7FF80405DF08 testb %r9b, %r8b 
0x7FF80405DF0B je 0x7ff80405df1a 
0x7FF80405DF0D movq %rdi, %r15 
0x7FF80405DF10 movq %rsi, %r14 
0x7FF80405DF13 movl $0xc, %edx 
0x7FF80405DF18 jmp 0x7ff80405df72 
0x7FF80405DF1A movl %edi, %r8d 
0x7FF80405DF1D shrl $0xb, %r8d 
0x7FF80405DF21 cmpq $0xa, %rdx 
0x7FF80405DF25 setb %r9b 
0x7FF80405DF29 testb %r9b, %r8b 
0x7FF80405DF2C je 0x7ff80405df3b 
0x7FF80405DF2E movq %rdi, %r15 
0x7FF80405DF31 movq %rsi, %r14 
0x7FF80405DF34 movl $0xa, %edx 
0x7FF80405DF39 jmp 0x7ff80405df72 
0x7FF80405DF3B movl %edi, %r8d 
0x7FF80405DF3E shrl $0xa, %r8d 
0x7FF80405DF42 cmpq $0x8, %rdx 
0x7FF80405DF46 setb %r9b 
0x7FF80405DF4A testb %r9b, %r8b 
0x7FF80405DF4D jne 0x7ff80405df67 
0x7FF80405DF4F cmpq $0x8, %rdx 
0x7FF80405DF53 setb %r8b 
0x7FF80405DF57 movl %edi, %r9d 
0x7FF80405DF5A shrb $0x3, %r9b 
0x7FF80405DF5E andb %r8b, %r9b 
0x7FF80405DF61 cmpb $0x1, %r9b 
0x7FF80405DF65 jne 0x7ff80405df72 
0x7FF80405DF67 movq %rdi, %r15 
0x7FF80405DF6A movq %rsi, %r14 
0x7FF80405DF6D movl $0x8, %edx 
0x7FF80405DF72 addq $0x38, %rcx 
0x7FF80405DF76 decq %rax 
0x7FF80405DF79 jne 0x7ff80405de32 
0x7FF80405DF7F testq %r14, %r14 
0x7FF80405DF82 jne 0x7ff80405dfd1 
0x7FF80405DF84 xorl %r14d, %r14d 
0x7FF80405DF87 leaq 0xf6541(%rip), %rdi ; string literal: "std::tuple<uint32_t, uint64_t> CoreDisplay::IOPCapabilities::GammaChannelTableEntryCountAndType() const"
0x7FF80405DF8E leaq 0xf65da(%rip), %rdx ; string literal: "Attempting to get 3-channel gamma table capabilities from plane with no 3-channel gamma table support"
0x7FF80405DF95 movl $0x2d8, %esi 
0x7FF80405DF9A xorl %eax, %eax 
0x7FF80405DF9C callq __ZN11CoreDisplay6Logger5ErrorEPKciS2_z 
0x7FF80405DFA1 jmp 0x7ff80405dfce 
0x7FF80405DFA3 leaq 0xf634c(%rip), %rdx ; string literal: "Attempting to get capabilities when none exist"
0x7FF80405DFAA movl $0x285, %esi 
0x7FF80405DFAF jmp 0x7ff80405dfbd 
0x7FF80405DFB1 leaq 0xf657f(%rip), %rdx ; string literal: "Attempting to get capabilities from plane with no gamma"
0x7FF80405DFB8 movl $0x28a, %esi 
0x7FF80405DFBD xorl %r14d, %r14d 
0x7FF80405DFC0 leaq 0xf6508(%rip), %rdi ; string literal: "std::tuple<uint32_t, uint64_t> CoreDisplay::IOPCapabilities::GammaChannelTableEntryCountAndType() const"
0x7FF80405DFC7 xorl %eax, %eax 
0x7FF80405DFC9 callq __ZN11CoreDisplay6Logger5ErrorEPKciS2_z 
0x7FF80405DFCE xorl %r15d, %r15d 
0x7FF80405DFD1 movq %rbx, %rdi 
0x7FF80405DFD4 callq __ZNSt3__118shared_timed_mutex13unlock_sharedEv 
0x7FF80405DFD9 movl %r14d, %eax 
0x7FF80405DFDC movq %r15, %rdx 
0x7FF80405DFDF addq $0x8, %rsp 
0x7FF80405DFE3 popq %rbx 
0x7FF80405DFE4 popq %r14 
0x7FF80405DFE6 popq %r15 
0x7FF80405DFE8 popq %rbp 
0x7FF80405DFE9 retq 
0x7FF80405DFEA jmp 0x7ff80405dfec 
0x7FF80405DFEC movq %rax, %r14 
0x7FF80405DFEF movq %rbx, %rdi 
0x7FF80405DFF2 movl $0x1, %esi 
0x7FF80405DFF7 callq __ZNSt3__111shared_lockINS_18shared_timed_mutexEED2B8ne190102Ev 
0x7FF80405DFFC movq %r14, %rdi 
0x7FF80405DFFF callq __Unwind_Resume 
0x7FF80405E004 movq %rax, %rdi 
0x7FF80405E007 callq ___clang_call_terminate 
