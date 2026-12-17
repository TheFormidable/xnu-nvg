__ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy:
0x7FF812E930B8 pushq %rbp 
0x7FF812E930B9 movq %rsp, %rbp 
0x7FF812E930BC pushq %r15 
0x7FF812E930BE pushq %r14 
0x7FF812E930C0 pushq %r13 
0x7FF812E930C2 pushq %r12 
0x7FF812E930C4 pushq %rbx 
0x7FF812E930C5 subq $0xc8, %rsp 
0x7FF812E930CC movq %rsi, %r12 
0x7FF812E930CF movq %rdi, %r15 
0x7FF812E930D2 movq 0x2d1c16ef(%rip), %rax ; 
0x7FF812E930D9 movq (%rax), %rax 
0x7FF812E930DC movq %rax, -0x30(%rbp) 
0x7FF812E930E0 xorps %xmm0, %xmm0 
0x7FF812E930E3 movaps %xmm0, -0xb0(%rbp) 
0x7FF812E930EA movaps %xmm0, -0xc0(%rbp) 
0x7FF812E930F1 movaps %xmm0, -0xd0(%rbp) 
0x7FF812E930F8 movq $0x0, -0xa0(%rbp) 
0x7FF812E93103 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93108 movq (%rax), %rcx 
0x7FF812E9310B movq %rax, %rdi 
0x7FF812E9310E callq *0x20(%rcx) 
0x7FF812E93111 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93116 movq (%rax), %r10 
0x7FF812E93119 leaq 0x15089(%rip), %rsi ; string literal: "%#llx %#llx"
0x7FF812E93120 leaq 0x1508e(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93127 movl $0xccb, %ecx 
0x7FF812E9312C movq %rax, %rdi 
0x7FF812E9312F movq %r15, %r8 
0x7FF812E93132 movq %r12, %r9 
0x7FF812E93135 xorl %eax, %eax 
0x7FF812E93137 callq *(%r10) 
0x7FF812E9313A cmpq %r12, %r15 
0x7FF812E9313D jne 0x7ff812e93188 
0x7FF812E9313F movq 0x2d1c53da(%rip), %rdi ; 
0x7FF812E93146 movl $0x10, %esi 
0x7FF812E9314B callq _os_log_type_enabled 
0x7FF812E93150 testb %al, %al 
0x7FF812E93152 je 0x7ff812e93159 
0x7FF812E93154 callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.11 
0x7FF812E93159 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E9315E movq (%rax), %r10 
0x7FF812E93161 leaq 0x15148(%rip), %rsi ; string literal: "bad arg: %#llx %#llx"
0x7FF812E93168 leaq 0x15046(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E9316F movl $0xdd0, %ecx 
0x7FF812E93174 movq %rax, %rdi 
0x7FF812E93177 movq %r15, %r8 
0x7FF812E9317A movq %r15, %r9 
0x7FF812E9317D xorl %eax, %eax 
0x7FF812E9317F callq *0x10(%r10) 
0x7FF812E93183 jmp 0x7ff812e938f7 
0x7FF812E93188 movq 0x2d177249(%rip), %rax ; 
0x7FF812E9318F movq (%rax), %rbx 
0x7FF812E93192 movq 0x3107e09f(%rip), %rsi ; __ZL20kIOPresentmentTypeID
0x7FF812E93199 testq %rsi, %rsi 
0x7FF812E9319C jne 0x7ff812e931b8 
0x7FF812E9319E leaq 0x3107dfd3(%rip), %rdi ; __ZZ22IOPresentmentGetTypeIDvE4once
0x7FF812E931A5 leaq -0x24bf(%rip), %rsi ; __ZL28ioPresentmentClassInitializev
0x7FF812E931AC callq _pthread_once 
0x7FF812E931B1 movq 0x3107e080(%rip), %rsi ; __ZL20kIOPresentmentTypeID
0x7FF812E931B8 movl $0x98, %edx 
0x7FF812E931BD movq %rbx, %rdi 
0x7FF812E931C0 xorl %ecx, %ecx 
0x7FF812E931C2 callq __CFRuntimeCreateInstance 
0x7FF812E931C7 testq %rax, %rax 
0x7FF812E931CA je 0x7ff812e932f6 
0x7FF812E931D0 movq %rax, %rbx 
0x7FF812E931D3 leaq 0x98(%rax), %r14 
0x7FF812E931DA movq %r14, %rdi 
0x7FF812E931DD callq __ZL33ioPresentmentCreateAssociationMapPP23sioPresentmentDeviceMap 
0x7FF812E931E2 movq %rax, 0x90(%rbx) 
0x7FF812E931E9 testq %rax, %rax 
0x7FF812E931EC je 0x7ff812e93339 
0x7FF812E931F2 movq (%r14), %rdi 
0x7FF812E931F5 leaq -0xd0(%rbp), %rsi 
0x7FF812E931FC movl $0x1, %edx 
0x7FF812E93201 movq %r15, %rcx 
0x7FF812E93204 movq %r12, %r8 
0x7FF812E93207 callq __ZL18ioPresentmentMatchPK23sioPresentmentDeviceMapP31sIOPresentmentAssociationStructbyy 
0x7FF812E9320C testb %al, %al 
0x7FF812E9320E jne 0x7ff812e9322f 
0x7FF812E93210 movq (%r14), %rdi 
0x7FF812E93213 leaq -0xd0(%rbp), %rsi 
0x7FF812E9321A xorl %edx, %edx 
0x7FF812E9321C movq %r15, %rcx 
0x7FF812E9321F movq %r12, %r8 
0x7FF812E93222 callq __ZL18ioPresentmentMatchPK23sioPresentmentDeviceMapP31sIOPresentmentAssociationStructbyy 
0x7FF812E93227 testb %al, %al 
0x7FF812E93229 je 0x7ff812e933cd 
0x7FF812E9322F movaps -0xd0(%rbp), %xmm1 
0x7FF812E93236 movl -0xd0(%rbp), %edi 
0x7FF812E9323C movups %xmm1, 0x10(%rbx) 
0x7FF812E93240 movq -0xc0(%rbp), %rax 
0x7FF812E93247 movq %rax, 0x30(%rbx) 
0x7FF812E9324B movups -0xb8(%rbp), %xmm0 
0x7FF812E93252 movups %xmm0, 0x40(%rbx) 
0x7FF812E93256 movq -0xa8(%rbp), %rax 
0x7FF812E9325D movq %rax, 0x38(%rbx) 
0x7FF812E93261 movq -0xa0(%rbp), %rax 
0x7FF812E93268 movq %rax, 0x50(%rbx) 
0x7FF812E9326C movabsq $0x300050001, %rax 
0x7FF812E93276 movq %rax, 0x58(%rbx) 
0x7FF812E9327A movq $0x0, -0x60(%rbp) 
0x7FF812E93282 movq $0x2c, -0x90(%rbp) 
0x7FF812E9328D movq $0xc, -0x88(%rbp) 
0x7FF812E93298 movb $0x0, -0x61(%rbp) 
0x7FF812E9329C movl $0x1, 0x60(%rbx) 
0x7FF812E932A3 testl %edi, %edi 
0x7FF812E932A5 je 0x7ff812e9337c 
0x7FF812E932AB movq 0x2d1c345e(%rip), %rax ; 
0x7FF812E932B2 movl (%rax), %esi 
0x7FF812E932B4 leaq 0x20(%rbx), %r15 
0x7FF812E932B8 movl $0x2, %edx 
0x7FF812E932BD movq %r15, %rcx 
0x7FF812E932C0 callq _IOServiceOpen 
0x7FF812E932C5 movl %eax, %r12d 
0x7FF812E932C8 testl %eax, %eax 
0x7FF812E932CA je 0x7ff812e93440 
0x7FF812E932D0 movq 0x2d1c5249(%rip), %rdi ; 
0x7FF812E932D7 movl $0x10, %esi 
0x7FF812E932DC callq _os_log_type_enabled 
0x7FF812E932E1 testb %al, %al 
0x7FF812E932E3 je 0x7ff812e93510 
0x7FF812E932E9 movl %r12d, %edi 
0x7FF812E932EC callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.1 
0x7FF812E932F1 jmp 0x7ff812e93510 
0x7FF812E932F6 movq 0x2d1c5223(%rip), %rdi ; 
0x7FF812E932FD movl $0x10, %esi 
0x7FF812E93302 callq _os_log_type_enabled 
0x7FF812E93307 testb %al, %al 
0x7FF812E93309 je 0x7ff812e93310 
0x7FF812E9330B callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.10 
0x7FF812E93310 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93315 movq (%rax), %r8 
0x7FF812E93318 leaq 0x14f87(%rip), %rsi ; string literal: "ioPAR err"
0x7FF812E9331F leaq 0x14e8f(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93326 movl $0xdc9, %ecx 
0x7FF812E9332B movq %rax, %rdi 
0x7FF812E9332E xorl %eax, %eax 
0x7FF812E93330 callq *0x10(%r8) 
0x7FF812E93334 jmp 0x7ff812e938f7 
0x7FF812E93339 movq 0x2d1c51e0(%rip), %rdi ; 
0x7FF812E93340 movl $0x10, %esi 
0x7FF812E93345 callq _os_log_type_enabled 
0x7FF812E9334A testb %al, %al 
0x7FF812E9334C je 0x7ff812e93353 
0x7FF812E9334E callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.9 
0x7FF812E93353 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93358 movq (%rax), %r8 
0x7FF812E9335B leaq 0x14f35(%rip), %rsi ; string literal: "ioPCAM: no map"
0x7FF812E93362 leaq 0x14e4c(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93369 movl $0xd90, %ecx 
0x7FF812E9336E movq %rax, %rdi 
0x7FF812E93371 xorl %eax, %eax 
0x7FF812E93373 callq *0x10(%r8) 
0x7FF812E93377 jmp 0x7ff812e937df 
0x7FF812E9337C movaps %xmm1, -0x80(%rbp) 
0x7FF812E93380 movq 0x2d1c5199(%rip), %rdi ; 
0x7FF812E93387 movl $0x1, %esi 
0x7FF812E9338C callq _os_log_type_enabled 
0x7FF812E93391 testb %al, %al 
0x7FF812E93393 je 0x7ff812e934e1 
0x7FF812E93399 leaq -0x40(%rbp), %r8 
0x7FF812E9339D movw $0x0, (%r8) 
0x7FF812E933A3 leaq -0x43aa(%rip), %rdi ; 
0x7FF812E933AA movq 0x2d1c516f(%rip), %rsi ; 
0x7FF812E933B1 leaq 0x16798(%rip), %rcx ; string literal: "Info: ADGC node not present for this device.\n"
0x7FF812E933B8 movl $0x1, %edx 
0x7FF812E933BD movl $0x2, %r9d 
0x7FF812E933C3 callq __os_log_impl 
0x7FF812E933C8 jmp 0x7ff812e9357a 
0x7FF812E933CD movq 0x2d1c514c(%rip), %rdi ; 
0x7FF812E933D4 movl $0x1, %esi 
0x7FF812E933D9 callq _os_log_type_enabled 
0x7FF812E933DE testb %al, %al 
0x7FF812E933E0 je 0x7ff812e93411 
0x7FF812E933E2 leaq -0x60(%rbp), %r8 
0x7FF812E933E6 movw $0x0, (%r8) 
0x7FF812E933EC leaq -0x43f3(%rip), %rdi ; 
0x7FF812E933F3 movq 0x2d1c5126(%rip), %rsi ; 
0x7FF812E933FA leaq 0x1610f(%rip), %rcx ; string literal: "Info: No matching objects found in map.\n"
0x7FF812E93401 movl $0x1, %edx 
0x7FF812E93406 movl $0x2, %r9d 
0x7FF812E9340C callq __os_log_impl 
0x7FF812E93411 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93416 movq (%rax), %r10 
0x7FF812E93419 leaq 0x14db6(%rip), %rsi ; string literal: "no match %#llx %#llx"
0x7FF812E93420 leaq 0x14d8e(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93427 movl $0xcdf, %ecx 
0x7FF812E9342C movq %rax, %rdi 
0x7FF812E9342F movq %r15, %r8 
0x7FF812E93432 movq %r12, %r9 
0x7FF812E93435 xorl %eax, %eax 
0x7FF812E93437 callq *0x10(%r10) 
0x7FF812E9343B jmp 0x7ff812e937df 
0x7FF812E93440 movl 0x20(%rbx), %edi 
0x7FF812E93443 leaq 0x64(%rbx), %rax 
0x7FF812E93447 leaq -0x90(%rbp), %rcx 
0x7FF812E9344E movq %rcx, 0x18(%rsp) 
0x7FF812E93453 movq %rax, 0x10(%rsp) 
0x7FF812E93458 xorps %xmm0, %xmm0 
0x7FF812E9345B movups %xmm0, (%rsp) 
0x7FF812E9345F movl $0x1, %esi 
0x7FF812E93464 xorl %edx, %edx 
0x7FF812E93466 xorl %ecx, %ecx 
0x7FF812E93468 xorl %r8d, %r8d 
0x7FF812E9346B xorl %r9d, %r9d 
0x7FF812E9346E callq _IOConnectCallMethod 
0x7FF812E93473 movl %eax, %r12d 
0x7FF812E93476 testl %eax, %eax 
0x7FF812E93478 jne 0x7ff812e934f3 
0x7FF812E9347A cmpq $0x0, -0x90(%rbp) 
0x7FF812E93482 je 0x7ff812e934f3 
0x7FF812E93484 movl 0x8c(%rbx), %eax 
0x7FF812E9348A decl %eax 
0x7FF812E9348C cmpl $0x2, %eax 
0x7FF812E9348F jae 0x7ff812e93510 
0x7FF812E93491 movq 0x2d1c5088(%rip), %rdi ; 
0x7FF812E93498 movl $0x1, %esi 
0x7FF812E9349D callq _os_log_type_enabled 
0x7FF812E934A2 movb $0x1, %r12b 
0x7FF812E934A5 testb %al, %al 
0x7FF812E934A7 je 0x7ff812e9357d 
0x7FF812E934AD leaq -0x40(%rbp), %r8 
0x7FF812E934B1 movw $0x0, (%r8) 
0x7FF812E934B7 leaq -0x44be(%rip), %rdi ; 
0x7FF812E934BE movq 0x2d1c505b(%rip), %rsi ; 
0x7FF812E934C5 leaq 0x16654(%rip), %rcx ; string literal: "Info: Valid ADGC node found for this device.\n"
0x7FF812E934CC movl $0x1, %edx 
0x7FF812E934D1 movl $0x2, %r9d 
0x7FF812E934D7 callq __os_log_impl 
0x7FF812E934DC jmp 0x7ff812e9357d 
0x7FF812E934E1 movaps -0x80(%rbp), %xmm0 
0x7FF812E934E5 extractps $0x3, %xmm0, %edi 
0x7FF812E934EB xorl %r12d, %r12d 
0x7FF812E934EE jmp 0x7ff812e93590 
0x7FF812E934F3 movq 0x2d1c5026(%rip), %rdi ; 
0x7FF812E934FA movl $0x10, %esi 
0x7FF812E934FF callq _os_log_type_enabled 
0x7FF812E93504 testb %al, %al 
0x7FF812E93506 je 0x7ff812e93510 
0x7FF812E93508 movl %r12d, %edi 
0x7FF812E9350B callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.2 
0x7FF812E93510 movl (%r15), %edi 
0x7FF812E93513 testl %edi, %edi 
0x7FF812E93515 je 0x7ff812e93573 
0x7FF812E93517 callq _IOServiceClose 
0x7FF812E9351C movl %eax, %r12d 
0x7FF812E9351F testl %eax, %eax 
0x7FF812E93521 je 0x7ff812e9356c 
0x7FF812E93523 movq 0x2d1c4ff6(%rip), %rdi ; 
0x7FF812E9352A movl $0x1, %esi 
0x7FF812E9352F callq _os_log_type_enabled 
0x7FF812E93534 testb %al, %al 
0x7FF812E93536 je 0x7ff812e9356c 
0x7FF812E93538 leaq -0x40(%rbp), %r8 
0x7FF812E9353C movl $0x4000100, (%r8) 
0x7FF812E93543 movl %r12d, 0x4(%r8) 
0x7FF812E93547 leaq -0x454e(%rip), %rdi ; 
0x7FF812E9354E movq 0x2d1c4fcb(%rip), %rsi ; 
0x7FF812E93555 leaq 0x160e4(%rip), %rcx ; string literal: "Warning: Unable to close service. (%#x)\n"
0x7FF812E9355C movl $0x1, %edx 
0x7FF812E93561 movl $0x8, %r9d 
0x7FF812E93567 callq __os_log_impl 
0x7FF812E9356C movl $0x0, (%r15) 
0x7FF812E93573 movl $0x0, 0x10(%rbx) 
0x7FF812E9357A xorl %r12d, %r12d 
0x7FF812E9357D movl $0xffffffff, %r15d 
0x7FF812E93583 cmpl $0x1, 0x60(%rbx) 
0x7FF812E93587 jne 0x7ff812e93773 
0x7FF812E9358D movl 0x1c(%rbx), %edi 
0x7FF812E93590 testl %edi, %edi 
0x7FF812E93592 je 0x7ff812e93639 
0x7FF812E93598 movq 0x2d1c3171(%rip), %rax ; 
0x7FF812E9359F movl (%rax), %esi 
0x7FF812E935A1 leaq 0x24(%rbx), %r15 
0x7FF812E935A5 movl $0x20, %edx 
0x7FF812E935AA movq %r15, %rcx 
0x7FF812E935AD callq _IOServiceOpen 
0x7FF812E935B2 testl %eax, %eax 
0x7FF812E935B4 je 0x7ff812e935d2 
0x7FF812E935B6 movq 0x2d1c4f63(%rip), %rdi ; 
0x7FF812E935BD movl $0x10, %esi 
0x7FF812E935C2 callq _os_log_type_enabled 
0x7FF812E935C7 testb %al, %al 
0x7FF812E935C9 je 0x7ff812e93639 
0x7FF812E935CB callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.3 
0x7FF812E935D0 jmp 0x7ff812e93639 
0x7FF812E935D2 leaq 0x58(%rbx), %rax 
0x7FF812E935D6 movl (%r15), %edi 
0x7FF812E935D9 leaq -0x88(%rbp), %rcx 
0x7FF812E935E0 movq %rcx, 0x18(%rsp) 
0x7FF812E935E5 movq %rax, 0x10(%rsp) 
0x7FF812E935EA xorps %xmm0, %xmm0 
0x7FF812E935ED movups %xmm0, (%rsp) 
0x7FF812E935F1 movl $0x1, %esi 
0x7FF812E935F6 xorl %edx, %edx 
0x7FF812E935F8 xorl %ecx, %ecx 
0x7FF812E935FA xorl %r8d, %r8d 
0x7FF812E935FD xorl %r9d, %r9d 
0x7FF812E93600 callq _IOConnectCallMethod 
0x7FF812E93605 testl %eax, %eax 
0x7FF812E93607 jne 0x7ff812e9361f 
0x7FF812E93609 cmpq $0x0, -0x88(%rbp) 
0x7FF812E93611 je 0x7ff812e9361f 
0x7FF812E93613 movl $0x1, 0x60(%rbx) 
0x7FF812E9361A xorl %r13d, %r13d 
0x7FF812E9361D jmp 0x7ff812e9364f 
0x7FF812E9361F movq 0x2d1c4efa(%rip), %rdi ; 
0x7FF812E93626 movl $0x10, %esi 
0x7FF812E9362B callq _os_log_type_enabled 
0x7FF812E93630 testb %al, %al 
0x7FF812E93632 je 0x7ff812e93639 
0x7FF812E93634 callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.4 
0x7FF812E93639 movl $0xffffffff, %r13d 
0x7FF812E9363F cmpl $0x1, 0x60(%rbx) 
0x7FF812E93643 movl $0xffffffff, %r15d 
0x7FF812E93649 jne 0x7ff812e93773 
0x7FF812E9364F movl $0x8ff, %r15d 
0x7FF812E93655 testb %r12b, %r12b 
0x7FF812E93658 je 0x7ff812e93773 
0x7FF812E9365E movzwl 0x88(%rbx), %edi 
0x7FF812E93665 callq __ZL31ioPresentmentValidatePlatformIDt 
0x7FF812E9366A testb %al, %al 
0x7FF812E9366C je 0x7ff812e93767 
0x7FF812E93672 movl 0x14(%rbx), %edi 
0x7FF812E93675 testl %edi, %edi 
0x7FF812E93677 je 0x7ff812e93727 
0x7FF812E9367D movl 0x50(%rbx), %esi 
0x7FF812E93680 callq __ZN24IOPresentmentDisplayPipe31IOPresentmentDisplayPipeConnectEjy 
0x7FF812E93685 movq %rax, %r12 
0x7FF812E93688 testq %rax, %rax 
0x7FF812E9368B je 0x7ff812e9372f 
0x7FF812E93691 movq %r12, %rdi 
0x7FF812E93694 callq __ZN24IOPresentmentDisplayPipe40IOPresentmentDisplayPipeCopyCapabilitiesEP20__IOAccelDisplayPipe 
0x7FF812E93699 movq %rax, %r15 
0x7FF812E9369C movq %r12, %rdi 
0x7FF812E9369F callq __ZN24IOPresentmentDisplayPipe31IOPresentmentDisplayPipeReleaseEP20__IOAccelDisplayPipe 
0x7FF812E936A4 testq %r15, %r15 
0x7FF812E936A7 je 0x7ff812e93751 
0x7FF812E936AD leaq 0x2e7dc05c(%rip), %rsi ; 
0x7FF812E936B4 leaq -0x60(%rbp), %rdx 
0x7FF812E936B8 movq %r15, %rdi 
0x7FF812E936BB callq _CFDictionaryGetValueIfPresent 
0x7FF812E936C0 movl $0x2001, %r13d 
0x7FF812E936C6 cmpb $0x1, %al 
0x7FF812E936C8 jne 0x7ff812e9375f 
0x7FF812E936CE movq -0x60(%rbp), %rdi 
0x7FF812E936D2 leaq -0x61(%rbp), %rdx 
0x7FF812E936D6 movl $0x1, %esi 
0x7FF812E936DB callq _CFNumberGetValue 
0x7FF812E936E0 cmpb $0x0, -0x61(%rbp) 
0x7FF812E936E4 jle 0x7ff812e93759 
0x7FF812E936E6 leaq 0x2e7dc043(%rip), %rsi ; 
0x7FF812E936ED leaq -0x60(%rbp), %rdx 
0x7FF812E936F1 movq %r15, %rdi 
0x7FF812E936F4 callq _CFDictionaryGetValueIfPresent 
0x7FF812E936F9 cmpb $0x1, %al 
0x7FF812E936FB jne 0x7ff812e9375f 
0x7FF812E936FD movq -0x60(%rbp), %rdi 
0x7FF812E93701 leaq -0x61(%rbp), %rdx 
0x7FF812E93705 movl $0x1, %esi 
0x7FF812E9370A callq _CFNumberGetValue 
0x7FF812E9370F cmpb $0x0, -0x61(%rbp) 
0x7FF812E93713 movl $0x2005, %r13d 
0x7FF812E93719 jle 0x7ff812e9375f 
0x7FF812E9371B movl $0x400, 0x60(%rbx) 
0x7FF812E93722 xorl %r13d, %r13d 
0x7FF812E93725 jmp 0x7ff812e9375f 
0x7FF812E93727 movl $0x815, %r15d 
0x7FF812E9372D jmp 0x7ff812e93773 
0x7FF812E9372F movq 0x2d1c4dea(%rip), %rdi ; 
0x7FF812E93736 movl $0x10, %esi 
0x7FF812E9373B callq _os_log_type_enabled 
0x7FF812E93740 movl $0x2002, %r15d 
0x7FF812E93746 testb %al, %al 
0x7FF812E93748 je 0x7ff812e93773 
0x7FF812E9374A callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.7 
0x7FF812E9374F jmp 0x7ff812e93773 
0x7FF812E93751 movl $0x2002, %r15d 
0x7FF812E93757 jmp 0x7ff812e93773 
0x7FF812E93759 movl $0x2005, %r13d 
0x7FF812E9375F movq %r15, %rdi 
0x7FF812E93762 callq _CFRelease 
0x7FF812E93767 movl %r13d, %r15d 
0x7FF812E9376A testl %r13d, %r13d 
0x7FF812E9376D je 0x7ff812e9396d 
0x7FF812E93773 movq 0x2d1c4da6(%rip), %rdi ; 
0x7FF812E9377A movl $0x10, %esi 
0x7FF812E9377F callq _os_log_type_enabled 
0x7FF812E93784 testb %al, %al 
0x7FF812E93786 je 0x7ff812e93790 
0x7FF812E93788 movl %r15d, %edi 
0x7FF812E9378B callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.8 
0x7FF812E93790 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93795 movq (%rax), %r9 
0x7FF812E93798 leaq 0x14a8e(%rip), %rsi ; string literal: "iface %#x"
0x7FF812E9379F leaq 0x14a0f(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E937A6 movl $0xd4f, %ecx 
0x7FF812E937AB movq %rax, %rdi 
0x7FF812E937AE movl %r15d, %r8d 
0x7FF812E937B1 xorl %eax, %eax 
0x7FF812E937B3 callq *0x10(%r9) 
0x7FF812E937B7 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E937BC movl 0x60(%rbx), %r8d 
0x7FF812E937C0 movq (%rax), %r9 
0x7FF812E937C3 leaq 0x14a63(%rip), %rsi ; string literal: "iface %#x"
0x7FF812E937CA leaq 0x149e4(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E937D1 movl $0xd8a, %ecx 
0x7FF812E937D6 movq %rax, %rdi 
0x7FF812E937D9 xorl %eax, %eax 
0x7FF812E937DB callq *0x10(%r9) 
0x7FF812E937DF cmpq $0x0, 0xa0(%rbx) 
0x7FF812E937E7 jne 0x7ff812e938ef 
0x7FF812E937ED movl 0x24(%rbx), %edi 
0x7FF812E937F0 testl %edi, %edi 
0x7FF812E937F2 je 0x7ff812e93850 
0x7FF812E937F4 callq _IOServiceClose 
0x7FF812E937F9 movl %eax, %r15d 
0x7FF812E937FC testl %eax, %eax 
0x7FF812E937FE je 0x7ff812e93849 
0x7FF812E93800 movq 0x2d1c4d19(%rip), %rdi ; 
0x7FF812E93807 movl $0x1, %esi 
0x7FF812E9380C callq _os_log_type_enabled 
0x7FF812E93811 testb %al, %al 
0x7FF812E93813 je 0x7ff812e93849 
0x7FF812E93815 leaq -0x60(%rbp), %r8 
0x7FF812E93819 movl $0x4000100, (%r8) 
0x7FF812E93820 movl %r15d, 0x4(%r8) 
0x7FF812E93824 leaq -0x482b(%rip), %rdi ; 
0x7FF812E9382B movq 0x2d1c4cee(%rip), %rsi ; 
0x7FF812E93832 leaq 0x15e07(%rip), %rcx ; string literal: "Warning: Unable to close service. (%#x)\n"
0x7FF812E93839 movl $0x1, %edx 
0x7FF812E9383E movl $0x8, %r9d 
0x7FF812E93844 callq __os_log_impl 
0x7FF812E93849 movl $0x0, 0x24(%rbx) 
0x7FF812E93850 movl 0x20(%rbx), %edi 
0x7FF812E93853 testl %edi, %edi 
0x7FF812E93855 je 0x7ff812e938b3 
0x7FF812E93857 callq _IOServiceClose 
0x7FF812E9385C movl %eax, %r15d 
0x7FF812E9385F testl %eax, %eax 
0x7FF812E93861 je 0x7ff812e938ac 
0x7FF812E93863 movq 0x2d1c4cb6(%rip), %rdi ; 
0x7FF812E9386A movl $0x1, %esi 
0x7FF812E9386F callq _os_log_type_enabled 
0x7FF812E93874 testb %al, %al 
0x7FF812E93876 je 0x7ff812e938ac 
0x7FF812E93878 leaq -0x60(%rbp), %r8 
0x7FF812E9387C movl $0x4000100, (%r8) 
0x7FF812E93883 movl %r15d, 0x4(%r8) 
0x7FF812E93887 leaq -0x488e(%rip), %rdi ; 
0x7FF812E9388E movq 0x2d1c4c8b(%rip), %rsi ; 
0x7FF812E93895 leaq 0x15da4(%rip), %rcx ; string literal: "Warning: Unable to close service. (%#x)\n"
0x7FF812E9389C movl $0x1, %edx 
0x7FF812E938A1 movl $0x8, %r9d 
0x7FF812E938A7 callq __os_log_impl 
0x7FF812E938AC movl $0x0, 0x20(%rbx) 
0x7FF812E938B3 movq 0x90(%rbx), %rdi 
0x7FF812E938BA testq %rdi, %rdi 
0x7FF812E938BD je 0x7ff812e938e0 
0x7FF812E938BF callq _CFArrayRemoveAllValues 
0x7FF812E938C4 movq 0x90(%rbx), %rdi 
0x7FF812E938CB callq _CFRelease 
0x7FF812E938D0 movq %rbx, %rax 
0x7FF812E938D3 addq $0x90, %rax 
0x7FF812E938D9 movq $0x0, (%rax) 
0x7FF812E938E0 movq (%r14), %rdi 
0x7FF812E938E3 callq __ZL16releaseDeviceMapP23sioPresentmentDeviceMap 
0x7FF812E938E8 movq $0x0, (%r14) 
0x7FF812E938EF movq %rbx, %rdi 
0x7FF812E938F2 callq _CFRelease 
0x7FF812E938F7 cmpq $-0x1, 0x3107d979(%rip) ; __ZZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE9onceToken
0x7FF812E938FF jne 0x7ff812e93b71 
0x7FF812E93905 xorl %r15d, %r15d 
0x7FF812E93908 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E9390D movq (%rax), %rcx 
0x7FF812E93910 movq %rax, %rdi 
0x7FF812E93913 callq *0x28(%rcx) 
0x7FF812E93916 movb 0x3107d99c(%rip), %al ; __ZGVZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E9391C testb %al, %al 
0x7FF812E9391E je 0x7ff812e93c0e 
0x7FF812E93924 testb $0x1, 0x3107d975(%rip) ; __ZZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E9392B je 0x7ff812e93936 
0x7FF812E9392D movq 0x3107d97c(%rip), %rax ; 
0x7FF812E93934 jmp 0x7ff812e9393d 
0x7FF812E93936 leaq 0x3107d964(%rip), %rax ; 
0x7FF812E9393D movq %rax, 0x3107d8d4(%rip) ; 
0x7FF812E93944 movq 0x2d1c0e7d(%rip), %rax ; 
0x7FF812E9394B movq (%rax), %rax 
0x7FF812E9394E cmpq -0x30(%rbp), %rax 
0x7FF812E93952 jne 0x7ff812e93c88 
0x7FF812E93958 movq %r15, %rax 
0x7FF812E9395B addq $0xc8, %rsp 
0x7FF812E93962 popq %rbx 
0x7FF812E93963 popq %r12 
0x7FF812E93965 popq %r13 
0x7FF812E93967 popq %r14 
0x7FF812E93969 popq %r15 
0x7FF812E9396B popq %rbp 
0x7FF812E9396C retq 
0x7FF812E9396D movl 0x60(%rbx), %eax 
0x7FF812E93970 cmpl $0x400, %eax 
0x7FF812E93975 je 0x7ff812e939c3 
0x7FF812E93977 cmpl $0x1, %eax 
0x7FF812E9397A jne 0x7ff812e93a9e 
0x7FF812E93980 movq 0x2d1c4b99(%rip), %rdi ; 
0x7FF812E93987 movl $0x10, %esi 
0x7FF812E9398C callq _os_log_type_enabled 
0x7FF812E93991 testb %al, %al 
0x7FF812E93993 je 0x7ff812e9399a 
0x7FF812E93995 callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.5 
0x7FF812E9399A callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E9399F movq (%rax), %r8 
0x7FF812E939A2 leaq 0x14842(%rip), %rsi ; string literal: "kPresentmentModuleType_Unknown"
0x7FF812E939A9 leaq 0x14805(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E939B0 movl $0xd41, %ecx 
0x7FF812E939B5 movq %rax, %rdi 
0x7FF812E939B8 xorl %eax, %eax 
0x7FF812E939BA callq *0x10(%r8) 
0x7FF812E939BE jmp 0x7ff812e937b7 
0x7FF812E939C3 movabsq $0x10a1c4027f34522, %rsi 
0x7FF812E939CD movl $0x198, %edi 
0x7FF812E939D2 callq __ZnwmSt19__type_descriptor_t 
0x7FF812E939D7 movq %rax, %r15 
0x7FF812E939DA movl $0x198, %esi 
0x7FF812E939DF movq %rax, %rdi 
0x7FF812E939E2 callq ___bzero 
0x7FF812E939E7 movl $0x32aaaba7, %eax 
0x7FF812E939EC movq %rax, 0x28(%r15) 
0x7FF812E939F0 xorps %xmm0, %xmm0 
0x7FF812E939F3 movups %xmm0, 0x30(%r15) 
0x7FF812E939F8 movups %xmm0, 0x40(%r15) 
0x7FF812E939FD movups %xmm0, 0x50(%r15) 
0x7FF812E93A02 xorl %ecx, %ecx 
0x7FF812E93A04 movq %rcx, 0x60(%r15) 
0x7FF812E93A08 leaq 0x2e7da911(%rip), %rdx ; __ZTV24IOPresentmentDisplayPipe
0x7FF812E93A0F addq $0x10, %rdx 
0x7FF812E93A13 movq %rdx, (%r15) 
0x7FF812E93A16 movq %rax, 0xb0(%r15) 
0x7FF812E93A1D movups %xmm0, 0xb8(%r15) 
0x7FF812E93A25 movups %xmm0, 0xc8(%r15) 
0x7FF812E93A2D movups %xmm0, 0xd8(%r15) 
0x7FF812E93A35 movq %rcx, 0xe8(%r15) 
0x7FF812E93A3C movq %r15, 0xa0(%rbx) 
0x7FF812E93A43 movq %r15, %rdi 
0x7FF812E93A46 movq %rbx, %rsi 
0x7FF812E93A49 callq __ZN24IOPresentmentDisplayPipe18_IOPresentmentInitEP15__IOPresentment 
0x7FF812E93A4E movl %eax, %r12d 
0x7FF812E93A51 testl %eax, %eax 
0x7FF812E93A53 je 0x7ff812e93ac7 
0x7FF812E93A55 movq 0x2d1c4ac4(%rip), %rdi ; 
0x7FF812E93A5C movl $0x10, %esi 
0x7FF812E93A61 callq _os_log_type_enabled 
0x7FF812E93A66 testb %al, %al 
0x7FF812E93A68 je 0x7ff812e93a72 
0x7FF812E93A6A movl %r12d, %edi 
0x7FF812E93A6D callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.6 
0x7FF812E93A72 callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93A77 movq (%rax), %r9 
0x7FF812E93A7A leaq 0x1480c(%rip), %rsi ; string literal: "_IOPI %#x"
0x7FF812E93A81 leaq 0x1472d(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93A88 movl $0xd85, %ecx 
0x7FF812E93A8D movq %rax, %rdi 
0x7FF812E93A90 movl %r12d, %r8d 
0x7FF812E93A93 xorl %eax, %eax 
0x7FF812E93A95 callq *0x10(%r9) 
0x7FF812E93A99 jmp 0x7ff812e937df 
0x7FF812E93A9E callq __ZN23IOPresentmentFailTracer4instEv 
0x7FF812E93AA3 movq (%rax), %r8 
0x7FF812E93AA6 leaq 0x1475d(%rip), %rsi ; string literal: "kPresentmentModuleType Unsupported"
0x7FF812E93AAD leaq 0x14701(%rip), %rdx ; string literal: "IOPresentmentCreateForRegistryID"
0x7FF812E93AB4 movl $0xd47, %ecx 
0x7FF812E93AB9 movq %rax, %rdi 
0x7FF812E93ABC xorl %eax, %eax 
0x7FF812E93ABE callq *0x10(%r8) 
0x7FF812E93AC2 jmp 0x7ff812e937b7 
0x7FF812E93AC7 callq _CFAbsoluteTimeGetCurrent 
0x7FF812E93ACC movq 0x2d1768f5(%rip), %rax ; 
0x7FF812E93AD3 movq (%rax), %r13 
0x7FF812E93AD6 movq %r13, %rdi 
0x7FF812E93AD9 callq _CFDateCreate 
0x7FF812E93ADE movq %rax, %r14 
0x7FF812E93AE1 testq %rax, %rax 
0x7FF812E93AE4 je 0x7ff812e93b94 
0x7FF812E93AEA callq _CFLocaleCopyCurrent 
0x7FF812E93AEF movq %rax, %r12 
0x7FF812E93AF2 testq %rax, %rax 
0x7FF812E93AF5 je 0x7ff812e93b8c 
0x7FF812E93AFB movl $0x1, %edx 
0x7FF812E93B00 movl $0x1, %ecx 
0x7FF812E93B05 movq %r13, %rdi 
0x7FF812E93B08 movq %r12, %rsi 
0x7FF812E93B0B callq _CFDateFormatterCreate 
0x7FF812E93B10 movq %rax, -0x80(%rbp) 
0x7FF812E93B14 movq -0x80(%rbp), %rsi 
0x7FF812E93B18 testq %rsi, %rsi 
0x7FF812E93B1B je 0x7ff812e93b84 
0x7FF812E93B1D movq %r13, %rdi 
0x7FF812E93B20 movq %r14, %rdx 
0x7FF812E93B23 callq _CFDateFormatterCreateStringWithDate 
0x7FF812E93B28 movq %rax, %r13 
0x7FF812E93B2B testq %rax, %rax 
0x7FF812E93B2E je 0x7ff812e93b7b 
0x7FF812E93B30 movq %r13, %rdi 
0x7FF812E93B33 movl $0x8000100, %esi 
0x7FF812E93B38 callq _CFStringGetCStringPtr 
0x7FF812E93B3D leaq 0x146f3(%rip), %rdi ; string literal: "IOPresentment_Date: %s\n"
0x7FF812E93B44 movq %rax, %rsi 
0x7FF812E93B47 xorl %eax, %eax 
0x7FF812E93B49 callq _IOSurfaceLog 
0x7FF812E93B4E movq %r13, %rdi 
0x7FF812E93B51 callq _CFRelease 
0x7FF812E93B56 movq -0x80(%rbp), %rdi 
0x7FF812E93B5A callq _CFRelease 
0x7FF812E93B5F movq %r12, %rdi 
0x7FF812E93B62 callq _CFRelease 
0x7FF812E93B67 movq %r14, %rdi 
0x7FF812E93B6A callq _CFRelease 
0x7FF812E93B6F jmp 0x7ff812e93ba2 
0x7FF812E93B71 callq __ZN13IOPresentment32IOPresentmentCreateForRegistryIDEyy.cold.12 
0x7FF812E93B76 jmp 0x7ff812e93905 
0x7FF812E93B7B movq -0x80(%rbp), %rdi 
0x7FF812E93B7F callq _CFRelease 
0x7FF812E93B84 movq %r12, %rdi 
0x7FF812E93B87 callq _CFRelease 
0x7FF812E93B8C movq %r14, %rdi 
0x7FF812E93B8F callq _CFRelease 
0x7FF812E93B94 leaq 0x146b4(%rip), %rdi ; string literal: "IOPresentment_Date: Unable to determine.\n"
0x7FF812E93B9B xorl %eax, %eax 
0x7FF812E93B9D callq _IOSurfaceLog 
0x7FF812E93BA2 movl 0x60(%rbx), %edx 
0x7FF812E93BA5 movl 0x88(%rbx), %esi 
0x7FF812E93BAB leaq 0x146c7(%rip), %rdi ; string literal: "IOP: 0x%08x:0x%08x\n"
0x7FF812E93BB2 xorl %eax, %eax 
0x7FF812E93BB4 callq _IOSurfaceLog 
0x7FF812E93BB9 movq 0x2d1c4960(%rip), %rdi ; 
0x7FF812E93BC0 movl $0x1, %esi 
0x7FF812E93BC5 callq _os_log_type_enabled 
0x7FF812E93BCA testb %al, %al 
0x7FF812E93BCC je 0x7ff812e93908 
0x7FF812E93BD2 movl 0x60(%rbx), %eax 
0x7FF812E93BD5 leaq -0x60(%rbp), %r8 
0x7FF812E93BD9 movl $0x4000100, (%r8) 
0x7FF812E93BE0 movl %eax, 0x4(%r8) 
0x7FF812E93BE4 leaq -0x4beb(%rip), %rdi ; 
0x7FF812E93BEB movq 0x2d1c492e(%rip), %rsi ; 
0x7FF812E93BF2 leaq 0x159a7(%rip), %rcx ; string literal: "Info: Successfully created presentment object type: %d\n"
0x7FF812E93BF9 movl $0x1, %edx 
0x7FF812E93BFE movl $0x8, %r9d 
0x7FF812E93C04 callq __os_log_impl 
0x7FF812E93C09 jmp 0x7ff812e93908 
0x7FF812E93C0E leaq 0x3107d6a3(%rip), %rdi ; __ZGVZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E93C15 callq ___cxa_guard_acquire 
0x7FF812E93C1A testl %eax, %eax 
0x7FF812E93C1C je 0x7ff812e93924 
0x7FF812E93C22 leaq 0x146ae(%rip), %rsi ; string literal: "boot-args: "
0x7FF812E93C29 leaq -0x60(%rbp), %rdi 
0x7FF812E93C2D callq __ZNSt3__112basic_stringIcNS_11char_traitsIcEENS_9allocatorIcEEEC2B8ne190102ILi0EEEPKc 
0x7FF812E93C32 callq __Z9boot_argsv 
0x7FF812E93C37 leaq 0x3107d662(%rip), %rdi ; __ZZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E93C3E leaq 0x3107d60b(%rip), %rdx ; __ZZ9boot_argsvE3str
0x7FF812E93C45 leaq -0x60(%rbp), %rsi 
0x7FF812E93C49 callq __ZNSt3__1plB8ne190102IcNS_11char_traitsIcEENS_9allocatorIcEEEENS_12basic_stringIT_T0_T1_EEOS9_SA_ 
0x7FF812E93C4E testb $0x1, -0x60(%rbp) 
0x7FF812E93C52 je 0x7ff812e93c5d 
0x7FF812E93C54 movq -0x50(%rbp), %rdi 
0x7FF812E93C58 callq __ZdlPv 
0x7FF812E93C5D movq 0x2d1b4774(%rip), %rdi ; 
0x7FF812E93C64 leaq 0x3107d635(%rip), %rsi ; __ZZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E93C6B leaq -0x4c72(%rip), %rdx ; 
0x7FF812E93C72 callq ___cxa_atexit 
0x7FF812E93C77 leaq 0x3107d63a(%rip), %rdi ; __ZGVZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E93C7E callq ___cxa_guard_release 
0x7FF812E93C83 jmp 0x7ff812e93924 
0x7FF812E93C88 callq ___stack_chk_fail 
0x7FF812E93C8D movq %rax, %rbx 
0x7FF812E93C90 testb $0x1, -0x60(%rbp) 
0x7FF812E93C94 je 0x7ff812e93ca4 
0x7FF812E93C96 movq -0x50(%rbp), %rdi 
0x7FF812E93C9A callq __ZdlPv 
0x7FF812E93C9F jmp 0x7ff812e93ca4 
0x7FF812E93CA1 movq %rax, %rbx 
0x7FF812E93CA4 leaq 0x3107d60d(%rip), %rdi ; __ZGVZN13IOPresentment32IOPresentmentCreateForRegistryIDEyyE8bootargs
0x7FF812E93CAB callq ___cxa_guard_abort 
0x7FF812E93CB0 jmp 0x7ff812e93cb5 
0x7FF812E93CB2 movq %rax, %rbx 
0x7FF812E93CB5 movq %rbx, %rdi 
0x7FF812E93CB8 callq __Unwind_Resume 
