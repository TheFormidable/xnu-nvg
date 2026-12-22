Brave lento (Isaac 22-dic 18:57Z): pasada corta 14:01-14:03 hora local, Brave aislado 1280x900 sobre
https://theformidable.github.io/xnu-nvg/, con GPU (ANGLE sobre NVGMetal) y con --disable-gpu. 0 Xid nuevos.
rAF over 10 s (page JS):            gpu                       sw (--disable-gpu)
  idle                     16 fps, p50 64.2 ms, max 100      63 fps, p50 16.0, max 25
  scroll (6 px per frame)  14 fps, p50 66.5 ms, max 316      73 fps, p50 11.1, max 34
WindowServer flips (NVGFB logs 1 of 64): desktop 33/s, gpu idle 37/s, gpu scroll 16/s; sw idle 26/s, sw scroll and
both new-tab bursts < 64 flips in the window. The flip rate is not what holds Brave: sw runs 63-73 fps with fewer flips.
CVDisplayLink of the main display (dl.c, no window, no GPU): 99.8 callbacks/s, max gap 10.9 ms (mode 99.63 Hz).
Earlier sample of the GPU process in the burst (pestanas-20261222-122628/gpu-2.sample-gpu.txt): main thread 95 %
idle in mach_msg; NVGMetal only shows in encodeSignalEvent -> nvg_pq_notify (mutex) and commit -> surface refresh.
So with the GPU Brave produces a frame every ~4 vsyncs of 16 ms (64 ms) while idle: it waits for something, it is
not busy. Suspects to measure next (8b415f67's NVG_CB_TRACE after install, and a probe by path): latency of
MTLSharedEvent notifyListener / scheduled handlers to Chrome, presents, and the surface refresh on commit.
