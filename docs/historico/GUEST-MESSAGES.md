# Stage 19: connected UNIX sockets and message ABI

Physical stage 18 passed: 14 native fixtures, 19 Python tests, six Linux-only skipped; 258017 internal, 482 host, 264 pending; physical NVRM caps 0x7.

Add pathname AF_UNIX bind/connect/listen/accept, selected integer SOL_SOCKET options, connected sendmsg/recvmsg and one Linux SCM_RIGHTS header per send, up to 16 rights and 64 iovecs. Guest x86-64 sockaddr, msghdr, iovec and cmsghdr layouts are marshaled explicitly. All outbound rights are pinned native duplicates. Inbound rights are imported into guest slots and the received native descriptors closed; failed or truncated ancillary delivery discards rights, rolls back imports and reports MSG_CTRUNC, not fake success. Virtual NVIDIA tokens cannot be transferred. Only ordinary file/pipe/directory and AF_UNIX socket rights are accepted. MSG_CMSG_CLOEXEC applies to guest slot flags. No arbitrary host descriptors are returned.

Limitations: pathname UNIX only, no abstract addresses, no network sockets, no message peer addresses, no ancillary types other than SCM_RIGHTS, no multi-header send, no partial rights delivery on truncation. Host SIGPIPE behavior differs on Darwin. Native received rights/accept CLOEXEC is not atomic everywhere; fork/exec and cancellation are unsupported. This is a compatibility layer, not a sandbox. No new vendor bindings or GPU commands, expected pending=264. Existing ELF resolver deliberately stays unchanged until an atomic migration is tested. reference-driver untouched.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
