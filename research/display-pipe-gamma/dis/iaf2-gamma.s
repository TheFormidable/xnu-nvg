IOAccelDisplayPipe::set_current_pipe_pregamma_table(IOAccelDisplayPipeGammaTable2*):
0000000014e5c2fa	pushq	%rbp
0000000014e5c2fb	movq	%rsp, %rbp
0000000014e5c2fe	pushq	%r14
0000000014e5c300	pushq	%rbx
0000000014e5c301	movq	%rdi, %r14
0000000014e5c304	movq	0x240(%rdi), %rax
0000000014e5c30b	movq	(%rax), %rdi
0000000014e5c30e	cmpq	%rsi, %rdi
0000000014e5c311	je	0x14e5c344
0000000014e5c313	movq	%rsi, %rbx
0000000014e5c316	testq	%rdi, %rdi
0000000014e5c319	je	0x14e5c32f
0000000014e5c31b	movq	(%rdi), %rax
0000000014e5c31e	callq	*0x28(%rax)
0000000014e5c321	movq	0x240(%r14), %rax
0000000014e5c328	movq	$0x0, (%rax)
0000000014e5c32f	testq	%rbx, %rbx
0000000014e5c332	je	0x14e5c344
0000000014e5c334	movq	%rbx, (%rax)
0000000014e5c337	movq	(%rbx), %rax
0000000014e5c33a	movq	%rbx, %rdi
0000000014e5c33d	popq	%rbx
0000000014e5c33e	popq	%r14
0000000014e5c340	popq	%rbp
0000000014e5c341	jmpq	*0x20(%rax)
0000000014e5c344	popq	%rbx
0000000014e5c345	popq	%r14
0000000014e5c347	popq	%rbp
0000000014e5c348	retq
0000000014e5c349	nop
IOAccelDisplayPipe::set_current_pipe_postgamma_table(IOAccelDisplayPipeGammaTable2*):
0000000014e5c34a	pushq	%rbp
0000000014e5c34b	movq	%rsp, %rbp
0000000014e5c34e	pushq	%r14
0000000014e5c350	pushq	%rbx
0000000014e5c351	movq	%rdi, %r14
0000000014e5c354	movq	0x240(%rdi), %rax
0000000014e5c35b	movq	0x8(%rax), %rdi
0000000014e5c35f	cmpq	%rsi, %rdi
0000000014e5c362	je	0x14e5c397
0000000014e5c364	movq	%rsi, %rbx
0000000014e5c367	testq	%rdi, %rdi
0000000014e5c36a	je	0x14e5c381
0000000014e5c36c	movq	(%rdi), %rax
0000000014e5c36f	callq	*0x28(%rax)
0000000014e5c372	movq	0x240(%r14), %rax
0000000014e5c379	movq	$0x0, 0x8(%rax)
0000000014e5c381	testq	%rbx, %rbx
0000000014e5c384	je	0x14e5c397
0000000014e5c386	movq	%rbx, 0x8(%rax)
0000000014e5c38a	movq	(%rbx), %rax
0000000014e5c38d	movq	%rbx, %rdi
0000000014e5c390	popq	%rbx
0000000014e5c391	popq	%r14
0000000014e5c393	popq	%rbp
0000000014e5c394	jmpq	*0x20(%rax)
0000000014e5c397	popq	%rbx
0000000014e5c398	popq	%r14
0000000014e5c39a	popq	%rbp
0000000014e5c39b	retq
IOAccelDisplayPipe::set_current_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaVID*):
0000000014e5c3f8	pushq	%rbp
0000000014e5c3f9	movq	%rsp, %rbp
0000000014e5c3fc	pushq	%r14
0000000014e5c3fe	pushq	%rbx
0000000014e5c3ff	movq	%rdi, %r14
0000000014e5c402	movq	0x240(%rdi), %rax
0000000014e5c409	movq	0x160(%rax), %rdi
0000000014e5c410	cmpq	%rsi, %rdi
0000000014e5c413	je	0x14e5c44e
0000000014e5c415	movq	%rsi, %rbx
0000000014e5c418	testq	%rdi, %rdi
0000000014e5c41b	je	0x14e5c435
0000000014e5c41d	movq	(%rdi), %rax
0000000014e5c420	callq	*0x28(%rax)
0000000014e5c423	movq	0x240(%r14), %rax
0000000014e5c42a	movq	$0x0, 0x160(%rax)
0000000014e5c435	testq	%rbx, %rbx
0000000014e5c438	je	0x14e5c44e
0000000014e5c43a	movq	%rbx, 0x160(%rax)
0000000014e5c441	movq	(%rbx), %rax
0000000014e5c444	movq	%rbx, %rdi
0000000014e5c447	popq	%rbx
0000000014e5c448	popq	%r14
0000000014e5c44a	popq	%rbp
0000000014e5c44b	jmpq	*0x20(%rax)
0000000014e5c44e	popq	%rbx
0000000014e5c44f	popq	%r14
0000000014e5c451	popq	%rbp
0000000014e5c452	retq
0000000014e5c453	nop
IOAccelDisplayPipe::set_current_plane_gamma_table(unsigned int, IOAccelDisplayPipeGammaTable2*):
0000000014e5c454	pushq	%rbp
0000000014e5c455	movq	%rsp, %rbp
0000000014e5c458	pushq	%r15
0000000014e5c45a	pushq	%r14
0000000014e5c45c	pushq	%rbx
0000000014e5c45d	pushq	%rax
0000000014e5c45e	movq	%rdi, %r14
0000000014e5c461	movq	0x240(%rdi), %rax
0000000014e5c468	movl	%esi, %ecx
0000000014e5c46a	imulq	$0x70, %rcx, %r15
0000000014e5c46e	movq	0x40(%rax,%r15), %rdi
0000000014e5c473	cmpq	%rdx, %rdi
0000000014e5c476	je	0x14e5c4b3
0000000014e5c478	movq	%rdx, %rbx
0000000014e5c47b	testq	%rdi, %rdi
0000000014e5c47e	je	0x14e5c496
0000000014e5c480	movq	(%rdi), %rax
0000000014e5c483	callq	*0x28(%rax)
0000000014e5c486	movq	0x240(%r14), %rax
0000000014e5c48d	movq	$0x0, 0x40(%rax,%r15)
0000000014e5c496	testq	%rbx, %rbx
0000000014e5c499	je	0x14e5c4b3
0000000014e5c49b	movq	%rbx, 0x40(%rax,%r15)
0000000014e5c4a0	movq	(%rbx), %rax
0000000014e5c4a3	movq	%rbx, %rdi
0000000014e5c4a6	addq	$0x8, %rsp
0000000014e5c4aa	popq	%rbx
0000000014e5c4ab	popq	%r14
0000000014e5c4ad	popq	%r15
0000000014e5c4af	popq	%rbp
0000000014e5c4b0	jmpq	*0x20(%rax)
0000000014e5c4b3	addq	$0x8, %rsp
0000000014e5c4b7	popq	%rbx
0000000014e5c4b8	popq	%r14
0000000014e5c4ba	popq	%r15
0000000014e5c4bc	popq	%rbp
0000000014e5c4bd	retq
IOAccelDisplayPipe::transaction_set_plane_gamma_table(IOAccelDisplayPipeGammaTableArgs*):
0000000014e5d6b4	pushq	%rbp
0000000014e5d6b5	movq	%rsp, %rbp
0000000014e5d6b8	movq	0xf8(%rdi), %rdi
0000000014e5d6bf	testq	%rdi, %rdi
0000000014e5d6c2	je	0x14e5d6d7
0000000014e5d6c4	movq	%rsi, %rdx
0000000014e5d6c7	movl	(%rsi), %eax
0000000014e5d6c9	cmpl	%eax, 0x54(%rdi)
0000000014e5d6cc	je	0x14e5d6db
0000000014e5d6ce	movq	0x10(%rdi), %rdi
0000000014e5d6d2	testq	%rdi, %rdi
0000000014e5d6d5	jne	0x14e5d6c9
0000000014e5d6d7	xorl	%eax, %eax
0000000014e5d6d9	popq	%rbp
0000000014e5d6da	retq
0000000014e5d6db	movl	0x4(%rdx), %esi
0000000014e5d6de	addq	$0x8, %rdx
0000000014e5d6e2	popq	%rbp
0000000014e5d6e3	jmp	IOAccelDisplayPipeTransaction2::set_plane_gamma_table(unsigned int, IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeTransaction2::set_plane_gamma_table(unsigned int, IOAccelDisplayPipeGammaTableData*)
IOAccelDisplayPipeTransaction2::set_plane_gamma_table(unsigned int, IOAccelDisplayPipeGammaTableData*):
0000000014e5d6e8	pushq	%rbp
0000000014e5d6e9	movq	%rsp, %rbp
0000000014e5d6ec	pushq	%r15
0000000014e5d6ee	pushq	%r14
0000000014e5d6f0	pushq	%r12
0000000014e5d6f2	pushq	%rbx
0000000014e5d6f3	movl	%esi, %r14d
0000000014e5d6f6	movq	%rdi, %rbx
0000000014e5d6f9	movq	%rdx, %rdi
0000000014e5d6fc	callq	IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*)
0000000014e5d701	movq	%rax, %r15
0000000014e5d704	movl	$0xe00002c2, %eax               ## imm = 0xE00002C2
0000000014e5d709	cmpl	$0x1, %r14d
0000000014e5d70d	ja	0x14e5d743
0000000014e5d70f	movq	0x38(%rbx), %rax
0000000014e5d713	movl	%r14d, %ecx
0000000014e5d716	imulq	$0x70, %rcx, %r12
0000000014e5d71a	movq	0x40(%rax,%r12), %rdi
0000000014e5d71f	testq	%rdi, %rdi
0000000014e5d722	je	0x14e5d72e
0000000014e5d724	movq	(%rdi), %rax
0000000014e5d727	callq	*0x28(%rax)
0000000014e5d72a	movq	0x38(%rbx), %rax
0000000014e5d72e	movq	%r15, 0x40(%rax,%r12)
0000000014e5d733	movl	$0x4, %eax
0000000014e5d738	movl	%r14d, %ecx
0000000014e5d73b	shll	%cl, %eax
0000000014e5d73d	orq	%rax, 0x48(%rbx)
0000000014e5d741	xorl	%eax, %eax
0000000014e5d743	popq	%rbx
0000000014e5d744	popq	%r12
0000000014e5d746	popq	%r14
0000000014e5d748	popq	%r15
0000000014e5d74a	popq	%rbp
0000000014e5d74b	retq
IOAccelDisplayPipe::transaction_set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableArgs*):
0000000014e5d74c	movq	0xf8(%rdi), %rdi
0000000014e5d753	testq	%rdi, %rdi
0000000014e5d756	je	0x14e5d778
0000000014e5d758	pushq	%rbp
0000000014e5d759	movq	%rsp, %rbp
0000000014e5d75c	movl	(%rsi), %eax
0000000014e5d75e	cmpl	%eax, 0x54(%rdi)
0000000014e5d761	je	0x14e5d76e
0000000014e5d763	movq	0x10(%rdi), %rdi
0000000014e5d767	testq	%rdi, %rdi
0000000014e5d76a	jne	0x14e5d75e
0000000014e5d76c	jmp	0x14e5d777
0000000014e5d76e	addq	$0x8, %rsi
0000000014e5d772	callq	IOAccelDisplayPipeTransaction2::set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeTransaction2::set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableData*)
0000000014e5d777	popq	%rbp
0000000014e5d778	xorl	%eax, %eax
0000000014e5d77a	retq
0000000014e5d77b	nop
IOAccelDisplayPipeTransaction2::set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableData*):
0000000014e5d77c	pushq	%rbp
0000000014e5d77d	movq	%rsp, %rbp
0000000014e5d780	pushq	%r14
0000000014e5d782	pushq	%rbx
0000000014e5d783	movq	%rdi, %rbx
0000000014e5d786	movq	%rsi, %rdi
0000000014e5d789	callq	IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*)
0000000014e5d78e	movq	%rax, %r14
0000000014e5d791	movq	0x38(%rbx), %rax
0000000014e5d795	movq	(%rax), %rdi
0000000014e5d798	testq	%rdi, %rdi
0000000014e5d79b	je	0x14e5d7a7
0000000014e5d79d	movq	(%rdi), %rax
0000000014e5d7a0	callq	*0x28(%rax)
0000000014e5d7a3	movq	0x38(%rbx), %rax
0000000014e5d7a7	movq	%r14, (%rax)
0000000014e5d7aa	orb	$0x20, 0x48(%rbx)
0000000014e5d7ae	xorl	%eax, %eax
0000000014e5d7b0	popq	%rbx
0000000014e5d7b1	popq	%r14
0000000014e5d7b3	popq	%rbp
0000000014e5d7b4	retq
0000000014e5d7b5	nop
IOAccelDisplayPipe::transaction_set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableArgs*):
0000000014e5d7b6	movq	0xf8(%rdi), %rdi
0000000014e5d7bd	testq	%rdi, %rdi
0000000014e5d7c0	je	0x14e5d7e2
0000000014e5d7c2	pushq	%rbp
0000000014e5d7c3	movq	%rsp, %rbp
0000000014e5d7c6	movl	(%rsi), %eax
0000000014e5d7c8	cmpl	%eax, 0x54(%rdi)
0000000014e5d7cb	je	0x14e5d7d8
0000000014e5d7cd	movq	0x10(%rdi), %rdi
0000000014e5d7d1	testq	%rdi, %rdi
0000000014e5d7d4	jne	0x14e5d7c8
0000000014e5d7d6	jmp	0x14e5d7e1
0000000014e5d7d8	addq	$0x8, %rsi
0000000014e5d7dc	callq	IOAccelDisplayPipeTransaction2::set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeTransaction2::set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableData*)
0000000014e5d7e1	popq	%rbp
0000000014e5d7e2	xorl	%eax, %eax
0000000014e5d7e4	retq
0000000014e5d7e5	nop
IOAccelDisplayPipeTransaction2::set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableData*):
0000000014e5d7e6	pushq	%rbp
0000000014e5d7e7	movq	%rsp, %rbp
0000000014e5d7ea	pushq	%r14
0000000014e5d7ec	pushq	%rbx
0000000014e5d7ed	movq	%rdi, %rbx
0000000014e5d7f0	movq	%rsi, %rdi
0000000014e5d7f3	callq	IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*)
0000000014e5d7f8	movq	%rax, %r14
0000000014e5d7fb	movq	0x38(%rbx), %rax
0000000014e5d7ff	movq	0x8(%rax), %rdi
0000000014e5d803	testq	%rdi, %rdi
0000000014e5d806	je	0x14e5d812
0000000014e5d808	movq	(%rdi), %rax
0000000014e5d80b	callq	*0x28(%rax)
0000000014e5d80e	movq	0x38(%rbx), %rax
0000000014e5d812	movq	%r14, 0x8(%rax)
0000000014e5d816	orb	$-0x80, 0x48(%rbx)
0000000014e5d81a	xorl	%eax, %eax
0000000014e5d81c	popq	%rbx
0000000014e5d81d	popq	%r14
0000000014e5d81f	popq	%rbp
0000000014e5d820	retq
0000000014e5d821	nop
IOAccelDisplayPipe::transaction_set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*):
0000000014e5d8a8	pushq	%rbp
0000000014e5d8a9	movq	%rsp, %rbp
0000000014e5d8ac	movq	0xf8(%rdi), %rdi
0000000014e5d8b3	testq	%rdi, %rdi
0000000014e5d8b6	je	0x14e5d8c8
0000000014e5d8b8	movl	(%rsi), %eax
0000000014e5d8ba	cmpl	%eax, 0x54(%rdi)
0000000014e5d8bd	je	0x14e5d8cc
0000000014e5d8bf	movq	0x10(%rdi), %rdi
0000000014e5d8c3	testq	%rdi, %rdi
0000000014e5d8c6	jne	0x14e5d8ba
0000000014e5d8c8	xorl	%eax, %eax
0000000014e5d8ca	popq	%rbp
0000000014e5d8cb	retq
0000000014e5d8cc	popq	%rbp
0000000014e5d8cd	jmp	IOAccelDisplayPipeTransaction2::set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*) ## IOAccelDisplayPipeTransaction2::set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*)
IOAccelDisplayPipeTransaction2::set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*):
0000000014e5d8d2	pushq	%rbp
0000000014e5d8d3	movq	%rsp, %rbp
0000000014e5d8d6	pushq	%r14
0000000014e5d8d8	pushq	%rbx
0000000014e5d8d9	movq	%rsi, %r14
0000000014e5d8dc	movq	%rdi, %rbx
0000000014e5d8df	movq	0x38(%rdi), %rax
0000000014e5d8e3	movq	0x160(%rax), %rdi
0000000014e5d8ea	testq	%rdi, %rdi
0000000014e5d8ed	je	0x14e5d904
0000000014e5d8ef	movq	(%rdi), %rax
0000000014e5d8f2	callq	*0x28(%rax)
0000000014e5d8f5	movq	0x38(%rbx), %rax
0000000014e5d8f9	movq	$0x0, 0x160(%rax)
0000000014e5d904	movq	%r14, %rdi
0000000014e5d907	callq	IOAccelDisplayPipePostCSCGammaVID::withArgs(IOAccelDisplayPipePostCSCGammaTableArgs*) ## IOAccelDisplayPipePostCSCGammaVID::withArgs(IOAccelDisplayPipePostCSCGammaTableArgs*)
0000000014e5d90c	testq	%rax, %rax
0000000014e5d90f	je	0x14e5d924
0000000014e5d911	movq	0x38(%rbx), %rcx
0000000014e5d915	movq	%rax, 0x160(%rcx)
0000000014e5d91c	orb	$0x4, 0x49(%rbx)
0000000014e5d920	xorl	%eax, %eax
0000000014e5d922	jmp	0x14e5d929
0000000014e5d924	movl	$0xe00002be, %eax               ## imm = 0xE00002BE
0000000014e5d929	popq	%rbx
0000000014e5d92a	popq	%r14
0000000014e5d92c	popq	%rbp
0000000014e5d92d	retq
IOAccelDisplayPipe::getCurrentPlaneGammaTable(unsigned int) const:
0000000014e6053e	pushq	%rbp
0000000014e6053f	movq	%rsp, %rbp
0000000014e60542	movq	0x240(%rdi), %rax
0000000014e60549	movl	%esi, %ecx
0000000014e6054b	imulq	$0x70, %rcx, %rcx
0000000014e6054f	movq	0x40(%rax,%rcx), %rax
0000000014e60554	popq	%rbp
0000000014e60555	retq
IOAccelDisplayPipe::getCurrentPipePreGammaTable() const:
0000000014e60556	pushq	%rbp
0000000014e60557	movq	%rsp, %rbp
0000000014e6055a	movq	0x240(%rdi), %rax
0000000014e60561	movq	(%rax), %rax
0000000014e60564	popq	%rbp
0000000014e60565	retq
IOAccelDisplayPipe::getCurrentPipePostGammaTable() const:
0000000014e60566	pushq	%rbp
0000000014e60567	movq	%rsp, %rbp
0000000014e6056a	movq	0x240(%rdi), %rax
0000000014e60571	movq	0x8(%rax), %rax
0000000014e60575	popq	%rbp
0000000014e60576	retq
0000000014e60577	nop
IOAccelDisplayPipe::getCurrentPipePostCSCGammaVID() const:
0000000014e6058c	pushq	%rbp
0000000014e6058d	movq	%rsp, %rbp
0000000014e60590	movq	0x240(%rdi), %rax
0000000014e60597	movq	0x160(%rax), %rax
0000000014e6059e	popq	%rbp
0000000014e6059f	retq
IOAccelDisplayPipeTransaction2::getPlaneGammaTable(unsigned int) const:
0000000014e614ba	pushq	%rbp
0000000014e614bb	movq	%rsp, %rbp
0000000014e614be	movq	0x38(%rdi), %rax
0000000014e614c2	movl	%esi, %ecx
0000000014e614c4	imulq	$0x70, %rcx, %rcx
0000000014e614c8	movq	0x40(%rax,%rcx), %rax
0000000014e614cd	popq	%rbp
0000000014e614ce	retq
0000000014e614cf	nop
IOAccelDisplayPipeTransaction2::getPipePreGammaTable() const:
0000000014e6157a	pushq	%rbp
0000000014e6157b	movq	%rsp, %rbp
0000000014e6157e	movq	0x38(%rdi), %rax
0000000014e61582	movq	(%rax), %rax
0000000014e61585	popq	%rbp
0000000014e61586	retq
0000000014e61587	nop
IOAccelDisplayPipeTransaction2::getPipePostGammaTable() const:
0000000014e61588	pushq	%rbp
0000000014e61589	movq	%rsp, %rbp
0000000014e6158c	movq	0x38(%rdi), %rax
0000000014e61590	movq	0x8(%rax), %rax
0000000014e61594	popq	%rbp
0000000014e61595	retq
IOAccelDisplayPipeTransaction2::getPipePostCSCGammaVID() const:
0000000014e615a8	pushq	%rbp
0000000014e615a9	movq	%rsp, %rbp
0000000014e615ac	movq	0x38(%rdi), %rax
0000000014e615b0	movq	0x160(%rax), %rax
0000000014e615b7	popq	%rbp
0000000014e615b8	retq
0000000014e615b9	nop
IOAccelDisplayPipeGammaTable2::withGammaTableData(IOAccelDisplayPipeGammaTableData*):
0000000014e61682	pushq	%rbp
0000000014e61683	movq	%rsp, %rbp
0000000014e61686	pushq	%r14
0000000014e61688	pushq	%rbx
0000000014e61689	movq	%rdi, %r14
0000000014e6168c	movq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %rax ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e61693	leaq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %rdi ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e6169a	callq	*0x88(%rax)
0000000014e616a0	testq	%rax, %rax
0000000014e616a3	je	0x14e616c0
0000000014e616a5	movq	%rax, %rbx
0000000014e616a8	movq	%rax, %rdi
0000000014e616ab	movq	%r14, %rsi
0000000014e616ae	callq	IOAccelDisplayPipeGammaTable2::init(IOAccelDisplayPipeGammaTableData*) ## IOAccelDisplayPipeGammaTable2::init(IOAccelDisplayPipeGammaTableData*)
0000000014e616b3	testb	%al, %al
0000000014e616b5	jne	0x14e616c2
0000000014e616b7	movq	(%rbx), %rax
0000000014e616ba	movq	%rbx, %rdi
0000000014e616bd	callq	*0x28(%rax)
0000000014e616c0	xorl	%ebx, %ebx
0000000014e616c2	movq	%rbx, %rax
0000000014e616c5	popq	%rbx
0000000014e616c6	popq	%r14
0000000014e616c8	popq	%rbp
0000000014e616c9	retq
IOAccelDisplayPipePostCSCGammaVID::withArgs(IOAccelDisplayPipePostCSCGammaTableArgs*):
0000000014e61712	pushq	%rbp
0000000014e61713	movq	%rsp, %rbp
0000000014e61716	pushq	%r14
0000000014e61718	pushq	%rbx
0000000014e61719	movq	%rdi, %r14
0000000014e6171c	movq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %rax ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e61723	leaq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %rdi ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e6172a	callq	*0x88(%rax)
0000000014e61730	testq	%rax, %rax
0000000014e61733	je	0x14e61750
0000000014e61735	movq	%rax, %rbx
0000000014e61738	movq	%rax, %rdi
0000000014e6173b	movq	%r14, %rsi
0000000014e6173e	callq	IOAccelDisplayPipePostCSCGammaVID::init(IOAccelDisplayPipePostCSCGammaTableArgs*) ## IOAccelDisplayPipePostCSCGammaVID::init(IOAccelDisplayPipePostCSCGammaTableArgs*)
0000000014e61743	testb	%al, %al
0000000014e61745	jne	0x14e61752
0000000014e61747	movq	(%rbx), %rax
0000000014e6174a	movq	%rbx, %rdi
0000000014e6174d	callq	*0x28(%rax)
0000000014e61750	xorl	%ebx, %ebx
0000000014e61752	movq	%rbx, %rax
0000000014e61755	popq	%rbx
0000000014e61756	popq	%r14
0000000014e61758	popq	%rbp
0000000014e61759	retq
IOAccelDisplayPipeGammaTable2::MetaClass::MetaClass():
0000000014e61808	pushq	%rbp
0000000014e61809	movq	%rsp, %rbp
0000000014e6180c	pushq	%rbx
0000000014e6180d	pushq	%rax
0000000014e6180e	movq	%rdi, %rbx
0000000014e61811	leaq	0x11ed7(%rip), %rsi             ## literal pool for: "IOAccelDisplayPipeGammaTable2"
0000000014e61818	movq	0x1a849(%rip), %rdx
0000000014e6181f	movl	$0x20, %ecx
0000000014e61824	callq	0x10066
0000000014e61829	leaq	0x2ebf0(%rip), %rax
0000000014e61830	movq	%rax, (%rbx)
0000000014e61833	addq	$0x8, %rsp
0000000014e61837	popq	%rbx
0000000014e61838	popq	%rbp
0000000014e61839	retq
IOAccelDisplayPipeGammaTable2::IOAccelDisplayPipeGammaTable2(OSMetaClass const*):
0000000014e61844	pushq	%rbp
0000000014e61845	movq	%rsp, %rbp
0000000014e61848	pushq	%rbx
0000000014e61849	pushq	%rax
0000000014e6184a	movq	%rdi, %rbx
0000000014e6184d	callq	0x10108
0000000014e61852	leaq	0x2ea97(%rip), %rax
0000000014e61859	movq	%rax, (%rbx)
0000000014e6185c	addq	$0x8, %rsp
0000000014e61860	popq	%rbx
0000000014e61861	popq	%rbp
0000000014e61862	retq
0000000014e61863	nop
IOAccelDisplayPipeGammaTable2::IOAccelDisplayPipeGammaTable2(OSMetaClass const*):
0000000014e61864	pushq	%rbp
0000000014e61865	movq	%rsp, %rbp
0000000014e61868	pushq	%rbx
0000000014e61869	pushq	%rax
0000000014e6186a	movq	%rdi, %rbx
0000000014e6186d	callq	0x10108
0000000014e61872	leaq	0x2ea77(%rip), %rax
0000000014e61879	movq	%rax, (%rbx)
0000000014e6187c	addq	$0x8, %rsp
0000000014e61880	popq	%rbx
0000000014e61881	popq	%rbp
0000000014e61882	retq
0000000014e61883	nop
IOAccelDisplayPipeGammaTable2::~IOAccelDisplayPipeGammaTable2():
0000000014e61884	pushq	%rbp
0000000014e61885	movq	%rsp, %rbp
0000000014e61888	popq	%rbp
0000000014e61889	jmp	0x1010e
IOAccelDisplayPipeGammaTable2::~IOAccelDisplayPipeGammaTable2():
0000000014e6188e	pushq	%rbp
0000000014e6188f	movq	%rsp, %rbp
0000000014e61892	popq	%rbp
0000000014e61893	jmp	0x1010e
IOAccelDisplayPipeGammaTable2::~IOAccelDisplayPipeGammaTable2():
0000000014e61898	pushq	%rbp
0000000014e61899	movq	%rsp, %rbp
0000000014e6189c	pushq	%rbx
0000000014e6189d	pushq	%rax
0000000014e6189e	movq	%rdi, %rbx
0000000014e618a1	callq	0x1010e
0000000014e618a6	leaq	IOAccelDisplayPipeGammaTable2_ktv(%rip), %rdi ## IOAccelDisplayPipeGammaTable2_ktv
0000000014e618ad	movl	$0x20, %edx
0000000014e618b2	movq	%rbx, %rsi
0000000014e618b5	addq	$0x8, %rsp
0000000014e618b9	popq	%rbx
0000000014e618ba	popq	%rbp
0000000014e618bb	jmp	0x10030
IOAccelDisplayPipeGammaTable2::operator delete(void*, unsigned long):
0000000014e618c0	pushq	%rbp
0000000014e618c1	movq	%rsp, %rbp
0000000014e618c4	movq	%rsi, %rdx
0000000014e618c7	movq	%rdi, %rsi
0000000014e618ca	leaq	IOAccelDisplayPipeGammaTable2_ktv(%rip), %rdi ## IOAccelDisplayPipeGammaTable2_ktv
0000000014e618d1	popq	%rbp
0000000014e618d2	jmp	0x10030
0000000014e618d7	nop
IOAccelDisplayPipeGammaTable2::getMetaClass() const:
0000000014e618d8	pushq	%rbp
0000000014e618d9	movq	%rsp, %rbp
0000000014e618dc	leaq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %rax ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e618e3	popq	%rbp
0000000014e618e4	retq
0000000014e618e5	nop
IOAccelDisplayPipeGammaTable2::MetaClass::MetaClass():
0000000014e618e6	pushq	%rbp
0000000014e618e7	movq	%rsp, %rbp
0000000014e618ea	pushq	%rbx
0000000014e618eb	pushq	%rax
0000000014e618ec	movq	%rdi, %rbx
0000000014e618ef	leaq	0x11df9(%rip), %rsi             ## literal pool for: "IOAccelDisplayPipeGammaTable2"
0000000014e618f6	movq	0x1a76b(%rip), %rdx
0000000014e618fd	movl	$0x20, %ecx
0000000014e61902	callq	0x10066
0000000014e61907	leaq	0x2eb12(%rip), %rax
0000000014e6190e	movq	%rax, (%rbx)
0000000014e61911	addq	$0x8, %rsp
0000000014e61915	popq	%rbx
0000000014e61916	popq	%rbp
0000000014e61917	retq
IOAccelDisplayPipeGammaTable2::MetaClass::alloc() const:
0000000014e61918	pushq	%rbp
0000000014e61919	movq	%rsp, %rbp
0000000014e6191c	pushq	%r14
0000000014e6191e	pushq	%rbx
0000000014e6191f	leaq	IOAccelDisplayPipeGammaTable2_ktv(%rip), %rdi ## IOAccelDisplayPipeGammaTable2_ktv
0000000014e61926	movl	$0x20, %esi
0000000014e6192b	callq	0x10036
0000000014e61930	movq	%rax, %rbx
0000000014e61933	leaq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %r14 ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e6193a	movq	%rax, %rdi
0000000014e6193d	movq	%r14, %rsi
0000000014e61940	callq	0x10108
0000000014e61945	leaq	0x2e9a4(%rip), %rax
0000000014e6194c	movq	%rax, (%rbx)
0000000014e6194f	movq	%r14, %rdi
0000000014e61952	callq	0x100ae
0000000014e61957	movq	%rbx, %rax
0000000014e6195a	popq	%rbx
0000000014e6195b	popq	%r14
0000000014e6195d	popq	%rbp
0000000014e6195e	retq
0000000014e6195f	nop
IOAccelDisplayPipeGammaTable2::operator new(unsigned long):
0000000014e61960	pushq	%rbp
0000000014e61961	movq	%rsp, %rbp
0000000014e61964	movq	%rdi, %rsi
0000000014e61967	leaq	IOAccelDisplayPipeGammaTable2_ktv(%rip), %rdi ## IOAccelDisplayPipeGammaTable2_ktv
0000000014e6196e	popq	%rbp
0000000014e6196f	jmp	0x10036
IOAccelDisplayPipeGammaTable2::IOAccelDisplayPipeGammaTable2():
0000000014e61974	pushq	%rbp
0000000014e61975	movq	%rsp, %rbp
0000000014e61978	pushq	%r14
0000000014e6197a	pushq	%rbx
0000000014e6197b	movq	%rdi, %rbx
0000000014e6197e	leaq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %r14 ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e61985	movq	%r14, %rsi
0000000014e61988	callq	0x10108
0000000014e6198d	leaq	0x2e95c(%rip), %rax
0000000014e61994	movq	%rax, (%rbx)
0000000014e61997	movq	%r14, %rdi
0000000014e6199a	popq	%rbx
0000000014e6199b	popq	%r14
0000000014e6199d	popq	%rbp
0000000014e6199e	jmp	0x100ae
0000000014e619a3	nop
IOAccelDisplayPipeGammaTable2::IOAccelDisplayPipeGammaTable2():
0000000014e619a4	pushq	%rbp
0000000014e619a5	movq	%rsp, %rbp
0000000014e619a8	pushq	%r14
0000000014e619aa	pushq	%rbx
0000000014e619ab	movq	%rdi, %rbx
0000000014e619ae	leaq	IOAccelDisplayPipeGammaTable2::gMetaClass(%rip), %r14 ## IOAccelDisplayPipeGammaTable2::gMetaClass
0000000014e619b5	movq	%r14, %rsi
0000000014e619b8	callq	0x10108
0000000014e619bd	leaq	0x2e92c(%rip), %rax
0000000014e619c4	movq	%rax, (%rbx)
0000000014e619c7	movq	%r14, %rdi
0000000014e619ca	popq	%rbx
0000000014e619cb	popq	%r14
0000000014e619cd	popq	%rbp
0000000014e619ce	jmp	0x100ae
0000000014e619d3	nop
IOAccelDisplayPipeGammaTable2::init(IOAccelDisplayPipeGammaTableData*):
0000000014e619d4	pushq	%rbp
0000000014e619d5	movq	%rsp, %rbp
0000000014e619d8	pushq	%r15
0000000014e619da	pushq	%r14
0000000014e619dc	pushq	%rbx
0000000014e619dd	pushq	%rax
0000000014e619de	movl	(%rsi), %r14d
0000000014e619e1	cmpq	$0x20000, %r14                  ## imm = 0x20000
0000000014e619e8	ja	0x14e61a25
0000000014e619ea	movq	%rsi, %rbx
0000000014e619ed	movq	%rdi, %r15
0000000014e619f0	shlq	$0x4, %r14
0000000014e619f4	addq	$0x10, %r14
0000000014e619f8	movq	%r14, 0x18(%rdi)
0000000014e619fc	movq	%r14, %rdi
0000000014e619ff	callq	0x10120
0000000014e61a04	movq	%rax, 0x10(%r15)
0000000014e61a08	testq	%rax, %rax
0000000014e61a0b	je	0x14e61a25
0000000014e61a0d	movq	0x18(%r15), %rdx
0000000014e61a11	cmpq	%r14, %rdx
0000000014e61a14	ja	0x14e61a32
0000000014e61a16	movq	%rax, %rdi
0000000014e61a19	movq	%rbx, %rsi
0000000014e61a1c	callq	0x100e4
0000000014e61a21	movb	$0x1, %al
0000000014e61a23	jmp	0x14e61a27
0000000014e61a25	xorl	%eax, %eax
0000000014e61a27	addq	$0x8, %rsp
0000000014e61a2b	popq	%rbx
0000000014e61a2c	popq	%r14
0000000014e61a2e	popq	%r15
0000000014e61a30	popq	%rbp
0000000014e61a31	retq
0000000014e61a32	callq	IOAccelDisplayPipeGammaTable2::init(IOAccelDisplayPipeGammaTableData*) (.cold.1) ## IOAccelDisplayPipeGammaTable2::init(IOAccelDisplayPipeGammaTableData*) (.cold.1)
0000000014e61a37	nop
IOAccelDisplayPipeGammaTable2::free():
0000000014e61a38	pushq	%rbp
0000000014e61a39	movq	%rsp, %rbp
0000000014e61a3c	pushq	%rbx
0000000014e61a3d	pushq	%rax
0000000014e61a3e	movq	%rdi, %rbx
0000000014e61a41	movq	0x10(%rdi), %rdi
0000000014e61a45	testq	%rdi, %rdi
0000000014e61a48	je	0x14e61a5b
0000000014e61a4a	movq	0x18(%rbx), %rsi
0000000014e61a4e	callq	0x1011a
0000000014e61a53	movq	$0x0, 0x10(%rbx)
0000000014e61a5b	movq	0x1a63e(%rip), %rax
0000000014e61a62	movq	%rbx, %rdi
0000000014e61a65	addq	$0x8, %rsp
0000000014e61a69	popq	%rbx
0000000014e61a6a	popq	%rbp
0000000014e61a6b	jmpq	*0xa0(%rax)
0000000014e61a71	nop
IOAccelDisplayPipeGammaTable2::getTableMinValue() const:
0000000014e61a72	pushq	%rbp
0000000014e61a73	movq	%rsp, %rbp
0000000014e61a76	movq	0x10(%rdi), %rax
0000000014e61a7a	movss	0x8(%rax), %xmm0
0000000014e61a7f	popq	%rbp
0000000014e61a80	retq
0000000014e61a81	nop
IOAccelDisplayPipeGammaTable2::getTableMaxValue() const:
0000000014e61a82	pushq	%rbp
0000000014e61a83	movq	%rsp, %rbp
0000000014e61a86	movq	0x10(%rdi), %rax
0000000014e61a8a	movss	0xc(%rax), %xmm0
0000000014e61a8f	popq	%rbp
0000000014e61a90	retq
0000000014e61a91	nop
IOAccelDisplayPipeGammaTable2::getTableCount() const:
0000000014e61a92	pushq	%rbp
0000000014e61a93	movq	%rsp, %rbp
0000000014e61a96	movq	0x10(%rdi), %rax
0000000014e61a9a	movl	(%rax), %eax
0000000014e61a9c	popq	%rbp
0000000014e61a9d	retq
IOAccelDisplayPipeGammaTable2::getTableEntry(unsigned int, float*, float*, float*) const:
0000000014e61a9e	pushq	%rbp
0000000014e61a9f	movq	%rsp, %rbp
0000000014e61aa2	movq	0x10(%rdi), %rax
0000000014e61aa6	movl	%esi, %esi
0000000014e61aa8	shlq	$0x4, %rsi
0000000014e61aac	movss	0x10(%rax,%rsi), %xmm0
0000000014e61ab2	movss	%xmm0, (%rdx)
0000000014e61ab6	movss	0x14(%rax,%rsi), %xmm0
0000000014e61abc	movss	%xmm0, (%rcx)
0000000014e61ac0	movss	0x18(%rax,%rsi), %xmm0
0000000014e61ac6	movss	%xmm0, (%r8)
0000000014e61acb	popq	%rbp
0000000014e61acc	retq
0000000014e61acd	nop
IOAccelDisplayPipePostCSCGammaVID::MetaClass::MetaClass():
0000000014e61dc0	pushq	%rbp
0000000014e61dc1	movq	%rsp, %rbp
0000000014e61dc4	pushq	%rbx
0000000014e61dc5	pushq	%rax
0000000014e61dc6	movq	%rdi, %rbx
0000000014e61dc9	leaq	0x119c0(%rip), %rsi             ## literal pool for: "IOAccelDisplayPipePostCSCGammaVID"
0000000014e61dd0	movq	0x1a291(%rip), %rdx
0000000014e61dd7	movl	$0x40, %ecx
0000000014e61ddc	callq	0x10066
0000000014e61de1	leaq	0x2ea88(%rip), %rax
0000000014e61de8	movq	%rax, (%rbx)
0000000014e61deb	addq	$0x8, %rsp
0000000014e61def	popq	%rbx
0000000014e61df0	popq	%rbp
0000000014e61df1	retq
IOAccelDisplayPipePostCSCGammaVID::IOAccelDisplayPipePostCSCGammaVID(OSMetaClass const*):
0000000014e61dfc	pushq	%rbp
0000000014e61dfd	movq	%rsp, %rbp
0000000014e61e00	pushq	%rbx
0000000014e61e01	pushq	%rax
0000000014e61e02	movq	%rdi, %rbx
0000000014e61e05	callq	0x10108
0000000014e61e0a	leaq	0x2e92f(%rip), %rax
0000000014e61e11	movq	%rax, (%rbx)
0000000014e61e14	addq	$0x8, %rsp
0000000014e61e18	popq	%rbx
0000000014e61e19	popq	%rbp
0000000014e61e1a	retq
0000000014e61e1b	nop
IOAccelDisplayPipePostCSCGammaVID::IOAccelDisplayPipePostCSCGammaVID(OSMetaClass const*):
0000000014e61e1c	pushq	%rbp
0000000014e61e1d	movq	%rsp, %rbp
0000000014e61e20	pushq	%rbx
0000000014e61e21	pushq	%rax
0000000014e61e22	movq	%rdi, %rbx
0000000014e61e25	callq	0x10108
0000000014e61e2a	leaq	0x2e90f(%rip), %rax
0000000014e61e31	movq	%rax, (%rbx)
0000000014e61e34	addq	$0x8, %rsp
0000000014e61e38	popq	%rbx
0000000014e61e39	popq	%rbp
0000000014e61e3a	retq
0000000014e61e3b	nop
IOAccelDisplayPipePostCSCGammaVID::~IOAccelDisplayPipePostCSCGammaVID():
0000000014e61e3c	pushq	%rbp
0000000014e61e3d	movq	%rsp, %rbp
0000000014e61e40	popq	%rbp
0000000014e61e41	jmp	0x1010e
IOAccelDisplayPipePostCSCGammaVID::~IOAccelDisplayPipePostCSCGammaVID():
0000000014e61e46	pushq	%rbp
0000000014e61e47	movq	%rsp, %rbp
0000000014e61e4a	popq	%rbp
0000000014e61e4b	jmp	0x1010e
IOAccelDisplayPipePostCSCGammaVID::~IOAccelDisplayPipePostCSCGammaVID():
0000000014e61e50	pushq	%rbp
0000000014e61e51	movq	%rsp, %rbp
0000000014e61e54	pushq	%rbx
0000000014e61e55	pushq	%rax
0000000014e61e56	movq	%rdi, %rbx
0000000014e61e59	callq	0x1010e
0000000014e61e5e	leaq	IOAccelDisplayPipePostCSCGammaVID_ktv(%rip), %rdi ## IOAccelDisplayPipePostCSCGammaVID_ktv
0000000014e61e65	movl	$0x40, %edx
0000000014e61e6a	movq	%rbx, %rsi
0000000014e61e6d	addq	$0x8, %rsp
0000000014e61e71	popq	%rbx
0000000014e61e72	popq	%rbp
0000000014e61e73	jmp	0x10030
IOAccelDisplayPipePostCSCGammaVID::operator delete(void*, unsigned long):
0000000014e61e78	pushq	%rbp
0000000014e61e79	movq	%rsp, %rbp
0000000014e61e7c	movq	%rsi, %rdx
0000000014e61e7f	movq	%rdi, %rsi
0000000014e61e82	leaq	IOAccelDisplayPipePostCSCGammaVID_ktv(%rip), %rdi ## IOAccelDisplayPipePostCSCGammaVID_ktv
0000000014e61e89	popq	%rbp
0000000014e61e8a	jmp	0x10030
0000000014e61e8f	nop
IOAccelDisplayPipePostCSCGammaVID::getMetaClass() const:
0000000014e61e90	pushq	%rbp
0000000014e61e91	movq	%rsp, %rbp
0000000014e61e94	leaq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %rax ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e61e9b	popq	%rbp
0000000014e61e9c	retq
0000000014e61e9d	nop
IOAccelDisplayPipePostCSCGammaVID::MetaClass::MetaClass():
0000000014e61e9e	pushq	%rbp
0000000014e61e9f	movq	%rsp, %rbp
0000000014e61ea2	pushq	%rbx
0000000014e61ea3	pushq	%rax
0000000014e61ea4	movq	%rdi, %rbx
0000000014e61ea7	leaq	0x118e2(%rip), %rsi             ## literal pool for: "IOAccelDisplayPipePostCSCGammaVID"
0000000014e61eae	movq	0x1a1b3(%rip), %rdx
0000000014e61eb5	movl	$0x40, %ecx
0000000014e61eba	callq	0x10066
0000000014e61ebf	leaq	0x2e9aa(%rip), %rax
0000000014e61ec6	movq	%rax, (%rbx)
0000000014e61ec9	addq	$0x8, %rsp
0000000014e61ecd	popq	%rbx
0000000014e61ece	popq	%rbp
0000000014e61ecf	retq
IOAccelDisplayPipePostCSCGammaVID::MetaClass::alloc() const:
0000000014e61ed0	pushq	%rbp
0000000014e61ed1	movq	%rsp, %rbp
0000000014e61ed4	pushq	%r14
0000000014e61ed6	pushq	%rbx
0000000014e61ed7	leaq	IOAccelDisplayPipePostCSCGammaVID_ktv(%rip), %rdi ## IOAccelDisplayPipePostCSCGammaVID_ktv
0000000014e61ede	movl	$0x40, %esi
0000000014e61ee3	callq	0x10036
0000000014e61ee8	movq	%rax, %rbx
0000000014e61eeb	leaq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %r14 ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e61ef2	movq	%rax, %rdi
0000000014e61ef5	movq	%r14, %rsi
0000000014e61ef8	callq	0x10108
0000000014e61efd	leaq	0x2e83c(%rip), %rax
0000000014e61f04	movq	%rax, (%rbx)
0000000014e61f07	movq	%r14, %rdi
0000000014e61f0a	callq	0x100ae
0000000014e61f0f	movq	%rbx, %rax
0000000014e61f12	popq	%rbx
0000000014e61f13	popq	%r14
0000000014e61f15	popq	%rbp
0000000014e61f16	retq
0000000014e61f17	nop
IOAccelDisplayPipePostCSCGammaVID::operator new(unsigned long):
0000000014e61f18	pushq	%rbp
0000000014e61f19	movq	%rsp, %rbp
0000000014e61f1c	movq	%rdi, %rsi
0000000014e61f1f	leaq	IOAccelDisplayPipePostCSCGammaVID_ktv(%rip), %rdi ## IOAccelDisplayPipePostCSCGammaVID_ktv
0000000014e61f26	popq	%rbp
0000000014e61f27	jmp	0x10036
IOAccelDisplayPipePostCSCGammaVID::IOAccelDisplayPipePostCSCGammaVID():
0000000014e61f2c	pushq	%rbp
0000000014e61f2d	movq	%rsp, %rbp
0000000014e61f30	pushq	%r14
0000000014e61f32	pushq	%rbx
0000000014e61f33	movq	%rdi, %rbx
0000000014e61f36	leaq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %r14 ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e61f3d	movq	%r14, %rsi
0000000014e61f40	callq	0x10108
0000000014e61f45	leaq	0x2e7f4(%rip), %rax
0000000014e61f4c	movq	%rax, (%rbx)
0000000014e61f4f	movq	%r14, %rdi
0000000014e61f52	popq	%rbx
0000000014e61f53	popq	%r14
0000000014e61f55	popq	%rbp
0000000014e61f56	jmp	0x100ae
0000000014e61f5b	nop
IOAccelDisplayPipePostCSCGammaVID::IOAccelDisplayPipePostCSCGammaVID():
0000000014e61f5c	pushq	%rbp
0000000014e61f5d	movq	%rsp, %rbp
0000000014e61f60	pushq	%r14
0000000014e61f62	pushq	%rbx
0000000014e61f63	movq	%rdi, %rbx
0000000014e61f66	leaq	IOAccelDisplayPipePostCSCGammaVID::gMetaClass(%rip), %r14 ## IOAccelDisplayPipePostCSCGammaVID::gMetaClass
0000000014e61f6d	movq	%r14, %rsi
0000000014e61f70	callq	0x10108
0000000014e61f75	leaq	0x2e7c4(%rip), %rax
0000000014e61f7c	movq	%rax, (%rbx)
0000000014e61f7f	movq	%r14, %rdi
0000000014e61f82	popq	%rbx
0000000014e61f83	popq	%r14
0000000014e61f85	popq	%rbp
0000000014e61f86	jmp	0x100ae
0000000014e61f8b	nop
IOAccelDisplayPipePostCSCGammaVID::init(IOAccelDisplayPipePostCSCGammaTableArgs*):
0000000014e61f8c	pushq	%rbp
0000000014e61f8d	movq	%rsp, %rbp
0000000014e61f90	pushq	%r15
0000000014e61f92	pushq	%r14
0000000014e61f94	pushq	%r12
0000000014e61f96	pushq	%rbx
0000000014e61f97	movq	%rsi, %rbx
0000000014e61f9a	movq	%rdi, %r12
0000000014e61f9d	movq	0x28(%rsi), %r15
0000000014e61fa1	movq	%r15, %rdi
0000000014e61fa4	callq	0x10120
0000000014e61fa9	movq	%rax, %r14
0000000014e61fac	movq	%rax, 0x38(%r12)
0000000014e61fb1	testq	%rax, %rax
0000000014e61fb4	je	0x14e6200e
0000000014e61fb6	movl	0x4(%rbx), %eax
0000000014e61fb9	movl	%eax, 0xc(%r12)
0000000014e61fbe	movq	0x8(%rbx), %rax
0000000014e61fc2	movq	%rax, 0x10(%r12)
0000000014e61fc7	movq	0x10(%rbx), %rax
0000000014e61fcb	movq	%rax, 0x18(%r12)
0000000014e61fd0	movq	0x18(%rbx), %rax
0000000014e61fd4	movq	%rax, 0x20(%r12)
0000000014e61fd9	movss	0x20(%rbx), %xmm0
0000000014e61fde	movss	%xmm0, 0x28(%r12)
0000000014e61fe5	movss	0x24(%rbx), %xmm0
0000000014e61fea	movss	%xmm0, 0x2c(%r12)
0000000014e61ff1	movq	0x28(%rbx), %rdx
0000000014e61ff5	movq	%rdx, 0x30(%r12)
0000000014e61ffa	cmpq	%rdx, %r15
0000000014e61ffd	jb	0x14e6201d
0000000014e61fff	addq	$0x30, %rbx
0000000014e62003	movq	%r14, %rdi
0000000014e62006	movq	%rbx, %rsi
0000000014e62009	callq	0x100e4
0000000014e6200e	testq	%r14, %r14
0000000014e62011	setne	%al
0000000014e62014	popq	%rbx
0000000014e62015	popq	%r12
0000000014e62017	popq	%r14
0000000014e62019	popq	%r15
0000000014e6201b	popq	%rbp
0000000014e6201c	retq
0000000014e6201d	callq	IOAccelDisplayPipePostCSCGammaVID::init(IOAccelDisplayPipePostCSCGammaTableArgs*) (.cold.1) ## IOAccelDisplayPipePostCSCGammaVID::init(IOAccelDisplayPipePostCSCGammaTableArgs*) (.cold.1)
IOAccelDisplayPipePostCSCGammaVID::free():
0000000014e62022	pushq	%rbp
0000000014e62023	movq	%rsp, %rbp
0000000014e62026	pushq	%rbx
0000000014e62027	pushq	%rax
0000000014e62028	movq	%rdi, %rbx
0000000014e6202b	movq	0x38(%rdi), %rdi
0000000014e6202f	testq	%rdi, %rdi
0000000014e62032	je	0x14e62047
0000000014e62034	movq	0x30(%rbx), %rsi
0000000014e62038	callq	0x1011a
0000000014e6203d	xorl	%eax, %eax
0000000014e6203f	movq	%rax, 0x38(%rbx)
0000000014e62043	movq	%rax, 0x30(%rbx)
0000000014e62047	movq	0x1a052(%rip), %rax
0000000014e6204e	movq	%rbx, %rdi
0000000014e62051	addq	$0x8, %rsp
0000000014e62055	popq	%rbx
0000000014e62056	popq	%rbp
0000000014e62057	jmpq	*0xa0(%rax)
0000000014e6205d	nop
IOAccelDisplayPipePostCSCGammaVID::getPlane() const:
0000000014e6205e	pushq	%rbp
0000000014e6205f	movq	%rsp, %rbp
0000000014e62062	movl	0xc(%rdi), %eax
0000000014e62065	popq	%rbp
0000000014e62066	retq
0000000014e62067	nop
IOAccelDisplayPipePostCSCGammaVID::getType() const:
0000000014e62068	pushq	%rbp
0000000014e62069	movq	%rsp, %rbp
0000000014e6206c	movq	0x10(%rdi), %rax
0000000014e62070	popq	%rbp
0000000014e62071	retq
IOAccelDisplayPipePostCSCGammaVID::getFormat() const:
0000000014e62072	pushq	%rbp
0000000014e62073	movq	%rsp, %rbp
0000000014e62076	movq	0x18(%rdi), %rax
0000000014e6207a	popq	%rbp
0000000014e6207b	retq
IOAccelDisplayPipePostCSCGammaVID::getConfigurationID() const:
0000000014e6207c	pushq	%rbp
0000000014e6207d	movq	%rsp, %rbp
0000000014e62080	movq	0x20(%rdi), %rax
0000000014e62084	popq	%rbp
0000000014e62085	retq
IOAccelDisplayPipePostCSCGammaVID::getMinimumValue() const:
0000000014e62086	pushq	%rbp
0000000014e62087	movq	%rsp, %rbp
0000000014e6208a	movss	0x28(%rdi), %xmm0
0000000014e6208f	popq	%rbp
0000000014e62090	retq
0000000014e62091	nop
IOAccelDisplayPipePostCSCGammaVID::getMaximumValue() const:
0000000014e62092	pushq	%rbp
0000000014e62093	movq	%rsp, %rbp
0000000014e62096	movss	0x2c(%rdi), %xmm0
0000000014e6209b	popq	%rbp
0000000014e6209c	retq
0000000014e6209d	nop
IOAccelDisplayPipePostCSCGammaVID::getSize() const:
0000000014e6209e	pushq	%rbp
0000000014e6209f	movq	%rsp, %rbp
0000000014e620a2	movq	0x30(%rdi), %rax
0000000014e620a6	popq	%rbp
0000000014e620a7	retq
IOAccelDisplayPipePostCSCGammaVID::getData() const:
0000000014e620a8	pushq	%rbp
0000000014e620a9	movq	%rsp, %rbp
0000000014e620ac	movq	0x38(%rdi), %rax
0000000014e620b0	popq	%rbp
0000000014e620b1	retq
IOAccelDisplayPipeUserClient2::s_transaction_set_plane_gamma_table(IOAccelDisplayPipeUserClient2*, void*, IOExternalMethodArguments*):
0000000014e62330	pushq	%rbp
0000000014e62331	movq	%rsp, %rbp
0000000014e62334	pushq	%r15
0000000014e62336	pushq	%r14
0000000014e62338	pushq	%r12
0000000014e6233a	pushq	%rbx
0000000014e6233b	movq	%rdx, %r15
0000000014e6233e	movq	%rdi, %r14
0000000014e62341	movq	0x40(%rdx), %rdi
0000000014e62345	testq	%rdi, %rdi
0000000014e62348	je	0x14e6237e
0000000014e6234a	movq	(%rdi), %rax
0000000014e6234d	movl	$0x1000, %esi                   ## imm = 0x1000
0000000014e62352	callq	*0x200(%rax)
0000000014e62358	testq	%rax, %rax
0000000014e6235b	je	0x14e623d2
0000000014e6235d	movq	%rax, %rbx
0000000014e62360	movq	(%rax), %rax
0000000014e62363	movq	%rbx, %rdi
0000000014e62366	callq	*0x118(%rax)
0000000014e6236c	movq	%rax, %r12
0000000014e6236f	movq	0x40(%r15), %rdi
0000000014e62373	movq	(%rdi), %rax
0000000014e62376	callq	*0x1c8(%rax)
0000000014e6237c	jmp	0x14e62388
0000000014e6237e	movl	0x38(%r15), %eax
0000000014e62382	movq	0x30(%r15), %r12
0000000014e62386	xorl	%ebx, %ebx
0000000014e62388	movl	$0xe00002c2, %r15d              ## imm = 0xE00002C2
0000000014e6238e	testq	%r12, %r12
0000000014e62391	je	0x14e623c2
0000000014e62393	cmpq	$0x18, %rax
0000000014e62397	jb	0x14e623c2
0000000014e62399	movl	0x8(%r12), %ecx
0000000014e6239e	cmpq	$0x20000, %rcx                  ## imm = 0x20000
0000000014e623a5	ja	0x14e623c2
0000000014e623a7	shlq	$0x4, %rcx
0000000014e623ab	addq	$0x18, %rcx
0000000014e623af	cmpq	%rcx, %rax
0000000014e623b2	jb	0x14e623c2
0000000014e623b4	movq	%r14, %rdi
0000000014e623b7	movq	%r12, %rsi
0000000014e623ba	callq	IOAccelDisplayPipeUserClient2::transactionSetPlaneGammaTable(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipeUserClient2::transactionSetPlaneGammaTable(IOAccelDisplayPipeGammaTableArgs*)
0000000014e623bf	movl	%eax, %r15d
0000000014e623c2	testq	%rbx, %rbx
0000000014e623c5	je	0x14e623d8
0000000014e623c7	movq	(%rbx), %rax
0000000014e623ca	movq	%rbx, %rdi
0000000014e623cd	callq	*0x28(%rax)
0000000014e623d0	jmp	0x14e623d8
0000000014e623d2	movl	$0xe00002c8, %r15d              ## imm = 0xE00002C8
0000000014e623d8	movl	%r15d, %eax
0000000014e623db	popq	%rbx
0000000014e623dc	popq	%r12
0000000014e623de	popq	%r14
0000000014e623e0	popq	%r15
0000000014e623e2	popq	%rbp
0000000014e623e3	retq
IOAccelDisplayPipeUserClient2::s_transaction_set_pipe_pregamma_table(IOAccelDisplayPipeUserClient2*, void*, IOExternalMethodArguments*):
0000000014e623e4	pushq	%rbp
0000000014e623e5	movq	%rsp, %rbp
0000000014e623e8	pushq	%r15
0000000014e623ea	pushq	%r14
0000000014e623ec	pushq	%r12
0000000014e623ee	pushq	%rbx
0000000014e623ef	movq	%rdx, %r15
0000000014e623f2	movq	%rdi, %r14
0000000014e623f5	movq	0x40(%rdx), %rdi
0000000014e623f9	testq	%rdi, %rdi
0000000014e623fc	je	0x14e62432
0000000014e623fe	movq	(%rdi), %rax
0000000014e62401	movl	$0x1000, %esi                   ## imm = 0x1000
0000000014e62406	callq	*0x200(%rax)
0000000014e6240c	testq	%rax, %rax
0000000014e6240f	je	0x14e62486
0000000014e62411	movq	%rax, %rbx
0000000014e62414	movq	(%rax), %rax
0000000014e62417	movq	%rbx, %rdi
0000000014e6241a	callq	*0x118(%rax)
0000000014e62420	movq	%rax, %r12
0000000014e62423	movq	0x40(%r15), %rdi
0000000014e62427	movq	(%rdi), %rax
0000000014e6242a	callq	*0x1c8(%rax)
0000000014e62430	jmp	0x14e6243c
0000000014e62432	movl	0x38(%r15), %eax
0000000014e62436	movq	0x30(%r15), %r12
0000000014e6243a	xorl	%ebx, %ebx
0000000014e6243c	movl	$0xe00002c2, %r15d              ## imm = 0xE00002C2
0000000014e62442	testq	%r12, %r12
0000000014e62445	je	0x14e62476
0000000014e62447	cmpq	$0x18, %rax
0000000014e6244b	jb	0x14e62476
0000000014e6244d	movl	0x8(%r12), %ecx
0000000014e62452	cmpq	$0x20000, %rcx                  ## imm = 0x20000
0000000014e62459	ja	0x14e62476
0000000014e6245b	shlq	$0x4, %rcx
0000000014e6245f	addq	$0x18, %rcx
0000000014e62463	cmpq	%rcx, %rax
0000000014e62466	jb	0x14e62476
0000000014e62468	movq	%r14, %rdi
0000000014e6246b	movq	%r12, %rsi
0000000014e6246e	callq	IOAccelDisplayPipeUserClient2::transactionSetPipePreGammaTable(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipeUserClient2::transactionSetPipePreGammaTable(IOAccelDisplayPipeGammaTableArgs*)
0000000014e62473	movl	%eax, %r15d
0000000014e62476	testq	%rbx, %rbx
0000000014e62479	je	0x14e6248c
0000000014e6247b	movq	(%rbx), %rax
0000000014e6247e	movq	%rbx, %rdi
0000000014e62481	callq	*0x28(%rax)
0000000014e62484	jmp	0x14e6248c
0000000014e62486	movl	$0xe00002c8, %r15d              ## imm = 0xE00002C8
0000000014e6248c	movl	%r15d, %eax
0000000014e6248f	popq	%rbx
0000000014e62490	popq	%r12
0000000014e62492	popq	%r14
0000000014e62494	popq	%r15
0000000014e62496	popq	%rbp
0000000014e62497	retq
IOAccelDisplayPipeUserClient2::s_transaction_set_pipe_postgamma_table(IOAccelDisplayPipeUserClient2*, void*, IOExternalMethodArguments*):
0000000014e62498	pushq	%rbp
0000000014e62499	movq	%rsp, %rbp
0000000014e6249c	pushq	%r15
0000000014e6249e	pushq	%r14
0000000014e624a0	pushq	%r12
0000000014e624a2	pushq	%rbx
0000000014e624a3	movq	%rdx, %r15
0000000014e624a6	movq	%rdi, %r14
0000000014e624a9	movq	0x40(%rdx), %rdi
0000000014e624ad	testq	%rdi, %rdi
0000000014e624b0	je	0x14e624e6
0000000014e624b2	movq	(%rdi), %rax
0000000014e624b5	movl	$0x1000, %esi                   ## imm = 0x1000
0000000014e624ba	callq	*0x200(%rax)
0000000014e624c0	testq	%rax, %rax
0000000014e624c3	je	0x14e6253a
0000000014e624c5	movq	%rax, %rbx
0000000014e624c8	movq	(%rax), %rax
0000000014e624cb	movq	%rbx, %rdi
0000000014e624ce	callq	*0x118(%rax)
0000000014e624d4	movq	%rax, %r12
0000000014e624d7	movq	0x40(%r15), %rdi
0000000014e624db	movq	(%rdi), %rax
0000000014e624de	callq	*0x1c8(%rax)
0000000014e624e4	jmp	0x14e624f0
0000000014e624e6	movl	0x38(%r15), %eax
0000000014e624ea	movq	0x30(%r15), %r12
0000000014e624ee	xorl	%ebx, %ebx
0000000014e624f0	movl	$0xe00002c2, %r15d              ## imm = 0xE00002C2
0000000014e624f6	testq	%r12, %r12
0000000014e624f9	je	0x14e6252a
0000000014e624fb	cmpq	$0x18, %rax
0000000014e624ff	jb	0x14e6252a
0000000014e62501	movl	0x8(%r12), %ecx
0000000014e62506	cmpq	$0x20000, %rcx                  ## imm = 0x20000
0000000014e6250d	ja	0x14e6252a
0000000014e6250f	shlq	$0x4, %rcx
0000000014e62513	addq	$0x18, %rcx
0000000014e62517	cmpq	%rcx, %rax
0000000014e6251a	jb	0x14e6252a
0000000014e6251c	movq	%r14, %rdi
0000000014e6251f	movq	%r12, %rsi
0000000014e62522	callq	IOAccelDisplayPipeUserClient2::transactionSetPipePostGammaTable(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipeUserClient2::transactionSetPipePostGammaTable(IOAccelDisplayPipeGammaTableArgs*)
0000000014e62527	movl	%eax, %r15d
0000000014e6252a	testq	%rbx, %rbx
0000000014e6252d	je	0x14e62540
0000000014e6252f	movq	(%rbx), %rax
0000000014e62532	movq	%rbx, %rdi
0000000014e62535	callq	*0x28(%rax)
0000000014e62538	jmp	0x14e62540
0000000014e6253a	movl	$0xe00002c8, %r15d              ## imm = 0xE00002C8
0000000014e62540	movl	%r15d, %eax
0000000014e62543	popq	%rbx
0000000014e62544	popq	%r12
0000000014e62546	popq	%r14
0000000014e62548	popq	%r15
0000000014e6254a	popq	%rbp
0000000014e6254b	retq
IOAccelDisplayPipeUserClient2::s_transaction_set_pipe_postcscgamma_vid(IOAccelDisplayPipeUserClient2*, void*, IOExternalMethodArguments*):
0000000014e62618	pushq	%rbp
0000000014e62619	movq	%rsp, %rbp
0000000014e6261c	pushq	%r15
0000000014e6261e	pushq	%r14
0000000014e62620	pushq	%r12
0000000014e62622	pushq	%rbx
0000000014e62623	movq	%rdx, %r15
0000000014e62626	movq	%rdi, %r14
0000000014e62629	movq	0x40(%rdx), %rdi
0000000014e6262d	testq	%rdi, %rdi
0000000014e62630	je	0x14e62666
0000000014e62632	movq	(%rdi), %rax
0000000014e62635	movl	$0x1000, %esi                   ## imm = 0x1000
0000000014e6263a	callq	*0x200(%rax)
0000000014e62640	testq	%rax, %rax
0000000014e62643	je	0x14e626b6
0000000014e62645	movq	%rax, %rbx
0000000014e62648	movq	(%rax), %rax
0000000014e6264b	movq	%rbx, %rdi
0000000014e6264e	callq	*0x118(%rax)
0000000014e62654	movq	%rax, %r12
0000000014e62657	movq	0x40(%r15), %rdi
0000000014e6265b	movq	(%rdi), %rax
0000000014e6265e	callq	*0x1c8(%rax)
0000000014e62664	jmp	0x14e62670
0000000014e62666	movq	0x30(%r15), %r12
0000000014e6266a	movl	0x38(%r15), %eax
0000000014e6266e	xorl	%ebx, %ebx
0000000014e62670	movl	$0xe00002c2, %r15d              ## imm = 0xE00002C2
0000000014e62676	testq	%r12, %r12
0000000014e62679	je	0x14e626a6
0000000014e6267b	cmpq	$0x30, %rax
0000000014e6267f	jb	0x14e626a6
0000000014e62681	movq	0x28(%r12), %rcx
0000000014e62686	cmpq	$0x20000, %rcx                  ## imm = 0x20000
0000000014e6268d	ja	0x14e626a6
0000000014e6268f	addq	$0x30, %rcx
0000000014e62693	cmpq	%rcx, %rax
0000000014e62696	jb	0x14e626a6
0000000014e62698	movq	%r14, %rdi
0000000014e6269b	movq	%r12, %rsi
0000000014e6269e	callq	IOAccelDisplayPipeUserClient2::transactionSetPipePostCSCGammaVID(IOAccelDisplayPipePostCSCGammaTableArgs*) ## IOAccelDisplayPipeUserClient2::transactionSetPipePostCSCGammaVID(IOAccelDisplayPipePostCSCGammaTableArgs*)
0000000014e626a3	movl	%eax, %r15d
0000000014e626a6	testq	%rbx, %rbx
0000000014e626a9	je	0x14e626bc
0000000014e626ab	movq	(%rbx), %rax
0000000014e626ae	movq	%rbx, %rdi
0000000014e626b1	callq	*0x28(%rax)
0000000014e626b4	jmp	0x14e626bc
0000000014e626b6	movl	$0xe00002c8, %r15d              ## imm = 0xE00002C8
0000000014e626bc	movl	%r15d, %eax
0000000014e626bf	popq	%rbx
0000000014e626c0	popq	%r12
0000000014e626c2	popq	%r14
0000000014e626c4	popq	%r15
0000000014e626c6	popq	%rbp
0000000014e626c7	retq
IOAccelDisplayPipeUserClient2::transactionSetPlaneGammaTable(IOAccelDisplayPipeGammaTableArgs*):
0000000014e6324c	pushq	%rbp
0000000014e6324d	movq	%rsp, %rbp
0000000014e63250	pushq	%r15
0000000014e63252	pushq	%r14
0000000014e63254	pushq	%r12
0000000014e63256	pushq	%rbx
0000000014e63257	movq	%rsi, %r14
0000000014e6325a	movq	%rdi, %rbx
0000000014e6325d	movq	0xd8(%rdi), %r15
0000000014e63264	leaq	0x90(%r15), %r12
0000000014e6326b	movq	%r12, %rdi
0000000014e6326e	callq	0x10132
0000000014e63273	movq	0x88(%r15), %rdi
0000000014e6327a	callq	0x10012
0000000014e6327f	movq	%r12, %rdi
0000000014e63282	callq	0x1012c
0000000014e63287	movq	%r15, %rdi
0000000014e6328a	callq	IOGraphicsAccelerator2::lock_busy() ## IOGraphicsAccelerator2::lock_busy()
0000000014e6328f	movq	(%r15), %rax
0000000014e63292	leaq	0x77bf(%rip), %rsi              ## literal pool for: ""
0000000014e63299	movq	%r15, %rdi
0000000014e6329c	xorl	%edx, %edx
0000000014e6329e	callq	*0x850(%rax)
0000000014e632a4	cmpb	$0x0, 0x191(%rbx)
0000000014e632ab	je	0x14e632c6
0000000014e632ad	movq	0xe8(%rbx), %rdi
0000000014e632b4	testq	%rdi, %rdi
0000000014e632b7	je	0x14e632ce
0000000014e632b9	movq	%r14, %rsi
0000000014e632bc	callq	IOAccelDisplayPipe::transaction_set_plane_gamma_table(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipe::transaction_set_plane_gamma_table(IOAccelDisplayPipeGammaTableArgs*)
0000000014e632c1	movl	%eax, %r14d
0000000014e632c4	jmp	0x14e632d4
0000000014e632c6	movl	$0xe00002e2, %r14d              ## imm = 0xE00002E2
0000000014e632cc	jmp	0x14e632d4
0000000014e632ce	movl	$0xe00002d9, %r14d              ## imm = 0xE00002D9
0000000014e632d4	movq	0xd8(%rbx), %rbx
0000000014e632db	movq	(%rbx), %rax
0000000014e632de	leaq	0x7773(%rip), %rsi              ## literal pool for: ""
0000000014e632e5	movq	%rbx, %rdi
0000000014e632e8	xorl	%edx, %edx
0000000014e632ea	callq	*0x858(%rax)
0000000014e632f0	movq	%rbx, %rdi
0000000014e632f3	callq	IOGraphicsAccelerator2::unlock_busy() ## IOGraphicsAccelerator2::unlock_busy()
0000000014e632f8	movq	0x88(%rbx), %rdi
0000000014e632ff	callq	0x10018
0000000014e63304	movl	%r14d, %eax
0000000014e63307	popq	%rbx
0000000014e63308	popq	%r12
0000000014e6330a	popq	%r14
0000000014e6330c	popq	%r15
0000000014e6330e	popq	%rbp
0000000014e6330f	retq
IOAccelDisplayPipeUserClient2::transactionSetPipePreGammaTable(IOAccelDisplayPipeGammaTableArgs*):
0000000014e63310	pushq	%rbp
0000000014e63311	movq	%rsp, %rbp
0000000014e63314	pushq	%r15
0000000014e63316	pushq	%r14
0000000014e63318	pushq	%r12
0000000014e6331a	pushq	%rbx
0000000014e6331b	movq	%rsi, %r14
0000000014e6331e	movq	%rdi, %rbx
0000000014e63321	movq	0xd8(%rdi), %r15
0000000014e63328	leaq	0x90(%r15), %r12
0000000014e6332f	movq	%r12, %rdi
0000000014e63332	callq	0x10132
0000000014e63337	movq	0x88(%r15), %rdi
0000000014e6333e	callq	0x10012
0000000014e63343	movq	%r12, %rdi
0000000014e63346	callq	0x1012c
0000000014e6334b	movq	%r15, %rdi
0000000014e6334e	callq	IOGraphicsAccelerator2::lock_busy() ## IOGraphicsAccelerator2::lock_busy()
0000000014e63353	movq	(%r15), %rax
0000000014e63356	leaq	0x76fb(%rip), %rsi              ## literal pool for: ""
0000000014e6335d	movq	%r15, %rdi
0000000014e63360	xorl	%edx, %edx
0000000014e63362	callq	*0x850(%rax)
0000000014e63368	cmpb	$0x0, 0x191(%rbx)
0000000014e6336f	je	0x14e6338a
0000000014e63371	movq	0xe8(%rbx), %rdi
0000000014e63378	testq	%rdi, %rdi
0000000014e6337b	je	0x14e63392
0000000014e6337d	movq	%r14, %rsi
0000000014e63380	callq	IOAccelDisplayPipe::transaction_set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipe::transaction_set_pipe_pregamma_table(IOAccelDisplayPipeGammaTableArgs*)
0000000014e63385	movl	%eax, %r14d
0000000014e63388	jmp	0x14e63398
0000000014e6338a	movl	$0xe00002e2, %r14d              ## imm = 0xE00002E2
0000000014e63390	jmp	0x14e63398
0000000014e63392	movl	$0xe00002d9, %r14d              ## imm = 0xE00002D9
0000000014e63398	movq	0xd8(%rbx), %rbx
0000000014e6339f	movq	(%rbx), %rax
0000000014e633a2	leaq	0x76af(%rip), %rsi              ## literal pool for: ""
0000000014e633a9	movq	%rbx, %rdi
0000000014e633ac	xorl	%edx, %edx
0000000014e633ae	callq	*0x858(%rax)
0000000014e633b4	movq	%rbx, %rdi
0000000014e633b7	callq	IOGraphicsAccelerator2::unlock_busy() ## IOGraphicsAccelerator2::unlock_busy()
0000000014e633bc	movq	0x88(%rbx), %rdi
0000000014e633c3	callq	0x10018
0000000014e633c8	movl	%r14d, %eax
0000000014e633cb	popq	%rbx
0000000014e633cc	popq	%r12
0000000014e633ce	popq	%r14
0000000014e633d0	popq	%r15
0000000014e633d2	popq	%rbp
0000000014e633d3	retq
IOAccelDisplayPipeUserClient2::transactionSetPipePostGammaTable(IOAccelDisplayPipeGammaTableArgs*):
0000000014e633d4	pushq	%rbp
0000000014e633d5	movq	%rsp, %rbp
0000000014e633d8	pushq	%r15
0000000014e633da	pushq	%r14
0000000014e633dc	pushq	%r12
0000000014e633de	pushq	%rbx
0000000014e633df	movq	%rsi, %r14
0000000014e633e2	movq	%rdi, %rbx
0000000014e633e5	movq	0xd8(%rdi), %r15
0000000014e633ec	leaq	0x90(%r15), %r12
0000000014e633f3	movq	%r12, %rdi
0000000014e633f6	callq	0x10132
0000000014e633fb	movq	0x88(%r15), %rdi
0000000014e63402	callq	0x10012
0000000014e63407	movq	%r12, %rdi
0000000014e6340a	callq	0x1012c
0000000014e6340f	movq	%r15, %rdi
0000000014e63412	callq	IOGraphicsAccelerator2::lock_busy() ## IOGraphicsAccelerator2::lock_busy()
0000000014e63417	movq	(%r15), %rax
0000000014e6341a	leaq	0x7637(%rip), %rsi              ## literal pool for: ""
0000000014e63421	movq	%r15, %rdi
0000000014e63424	xorl	%edx, %edx
0000000014e63426	callq	*0x850(%rax)
0000000014e6342c	cmpb	$0x0, 0x191(%rbx)
0000000014e63433	je	0x14e6344e
0000000014e63435	movq	0xe8(%rbx), %rdi
0000000014e6343c	testq	%rdi, %rdi
0000000014e6343f	je	0x14e63456
0000000014e63441	movq	%r14, %rsi
0000000014e63444	callq	IOAccelDisplayPipe::transaction_set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableArgs*) ## IOAccelDisplayPipe::transaction_set_pipe_postgamma_table(IOAccelDisplayPipeGammaTableArgs*)
0000000014e63449	movl	%eax, %r14d
0000000014e6344c	jmp	0x14e6345c
0000000014e6344e	movl	$0xe00002e2, %r14d              ## imm = 0xE00002E2
0000000014e63454	jmp	0x14e6345c
0000000014e63456	movl	$0xe00002d9, %r14d              ## imm = 0xE00002D9
0000000014e6345c	movq	0xd8(%rbx), %rbx
0000000014e63463	movq	(%rbx), %rax
0000000014e63466	leaq	0x75eb(%rip), %rsi              ## literal pool for: ""
0000000014e6346d	movq	%rbx, %rdi
0000000014e63470	xorl	%edx, %edx
0000000014e63472	callq	*0x858(%rax)
0000000014e63478	movq	%rbx, %rdi
0000000014e6347b	callq	IOGraphicsAccelerator2::unlock_busy() ## IOGraphicsAccelerator2::unlock_busy()
0000000014e63480	movq	0x88(%rbx), %rdi
0000000014e63487	callq	0x10018
0000000014e6348c	movl	%r14d, %eax
0000000014e6348f	popq	%rbx
0000000014e63490	popq	%r12
0000000014e63492	popq	%r14
0000000014e63494	popq	%r15
0000000014e63496	popq	%rbp
0000000014e63497	retq
IOAccelDisplayPipeUserClient2::transactionSetPipePostCSCGammaVID(IOAccelDisplayPipePostCSCGammaTableArgs*):
0000000014e6355c	pushq	%rbp
0000000014e6355d	movq	%rsp, %rbp
0000000014e63560	pushq	%r15
0000000014e63562	pushq	%r14
0000000014e63564	pushq	%r12
0000000014e63566	pushq	%rbx
0000000014e63567	movq	%rsi, %r14
0000000014e6356a	movq	%rdi, %rbx
0000000014e6356d	movq	0xd8(%rdi), %r15
0000000014e63574	leaq	0x90(%r15), %r12
0000000014e6357b	movq	%r12, %rdi
0000000014e6357e	callq	0x10132
0000000014e63583	movq	0x88(%r15), %rdi
0000000014e6358a	callq	0x10012
0000000014e6358f	movq	%r12, %rdi
0000000014e63592	callq	0x1012c
0000000014e63597	movq	%r15, %rdi
0000000014e6359a	callq	IOGraphicsAccelerator2::lock_busy() ## IOGraphicsAccelerator2::lock_busy()
0000000014e6359f	movq	(%r15), %rax
0000000014e635a2	leaq	0x74af(%rip), %rsi              ## literal pool for: ""
0000000014e635a9	movq	%r15, %rdi
0000000014e635ac	xorl	%edx, %edx
0000000014e635ae	callq	*0x850(%rax)
0000000014e635b4	cmpb	$0x0, 0x191(%rbx)
0000000014e635bb	je	0x14e635d6
0000000014e635bd	movq	0xe8(%rbx), %rdi
0000000014e635c4	testq	%rdi, %rdi
0000000014e635c7	je	0x14e635de
0000000014e635c9	movq	%r14, %rsi
0000000014e635cc	callq	IOAccelDisplayPipe::transaction_set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*) ## IOAccelDisplayPipe::transaction_set_pipe_postcscgamma_vid(IOAccelDisplayPipePostCSCGammaTableArgs*)
0000000014e635d1	movl	%eax, %r14d
0000000014e635d4	jmp	0x14e635e4
0000000014e635d6	movl	$0xe00002e2, %r14d              ## imm = 0xE00002E2
0000000014e635dc	jmp	0x14e635e4
0000000014e635de	movl	$0xe00002d9, %r14d              ## imm = 0xE00002D9
0000000014e635e4	movq	0xd8(%rbx), %rbx
0000000014e635eb	movq	(%rbx), %rax
0000000014e635ee	leaq	0x7463(%rip), %rsi              ## literal pool for: ""
0000000014e635f5	movq	%rbx, %rdi
0000000014e635f8	xorl	%edx, %edx
0000000014e635fa	callq	*0x858(%rax)
0000000014e63600	movq	%rbx, %rdi
0000000014e63603	callq	IOGraphicsAccelerator2::unlock_busy() ## IOGraphicsAccelerator2::unlock_busy()
0000000014e63608	movq	0x88(%rbx), %rdi
0000000014e6360f	callq	0x10018
0000000014e63614	movl	%r14d, %eax
0000000014e63617	popq	%rbx
0000000014e63618	popq	%r12
0000000014e6361a	popq	%r14
0000000014e6361c	popq	%r15
0000000014e6361e	popq	%rbp
0000000014e6361f	retq
