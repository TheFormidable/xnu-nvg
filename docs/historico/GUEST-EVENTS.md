# Stage 18: local socket and event adapters

Physical stage 17: 258017 internal, 482 host, 264 pending. All 13 native fixtures and 19 Python tests passed (six Linux-only skipped). NVRM guest FD probe passed with caps=0x7.

New isolated adapters: socket/socketpair for AF_UNIX stream and datagram only, send/recv (restricted flags), shutdown, poll and select. Linux pollfd, fd_set and timeval layouts explicitly defined. Native descriptor pins are held across blocking operations and released on all normal return/error paths. poll reports POLLNVAL for nonexistent guest fds, ignores negative fds, and rejects virtual control fds rather than fabricate readiness. select uses native select with per-descriptor translation and monotonic elapsed time accounting; native FD_SETSIZE overflow is refused. Basic socket flags and Linux errno values translated. On Darwin socket setup uses SO_NOSIGPIPE, intentionally different from unflagged Linux sends.

No network sockets, bind/connect/listen/accept, ancillary messages, SCM_RIGHTS, GPU event delivery, cancellation safety or atomic fork/exec handling yet. Only POLLIN/PRI/OUT and automatic error/hangup/invalid bits are supported. Concurrent close while waiting pins the original native description, not a newly recycled guest slot. No ELF interposition in this stage; expected pending=264. No vendor code runs, no new kernel selectors, no reference-driver modification.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh. Expected new GUEST_EVENT_FIXTURE PASS.
