# K1 24H241 12-12 03:55: baseline of the proprietary Vulkan path (branch 4895705e, bundle loaded without installing)

micro 12/12 (full sizes): empty command buffer commit->completion 94.0 us p50 (one dispatch 109.4 us), 42502 cb/s;
serial dispatch CPU encode 1.95 us; draw CPU 0.33 us (same PSO), 0.94 (PSO switch), 1.39 (texture switch); 256 MB upload
5.9 GB/s, VRAM copy 296 GB/s; replaceRegion 3.54 GB/s; blit 6.42 GB/s; 4K fill rgba8 94.5 Gpix/s.

cb.sample.txt: `sample` of micro_cb_* (8 s). The completion path is done_main -> nvg_guest_poll -> nvg_vfd_event_poll ->
xnvg_kernel_wait (IOConnect), with a second thread polling the same way (nvg_guest_poll, 64 % of its samples in
xnvg_kernel_wait) and some mutex contention inside nvg_vfd_event_poll (__psynch_mutexwait, bzero in its setup).
No CPU hot spot in nvg-core encode: the latency is wakeups and thread hand-offs (submit_main, done_main).
