One gpu pass with Brave started directly and its stderr kept (local copy of pestanas.sh; that copy's Brave was a
background job of the script, so its final wait never returned and the run held the GPU lock ~40 min until stopped:
fixed in pestanas.sh, PESTANAS_STDERR=1, Brave outside the waited jobs and pestanas.py bounded to 180 s).
gpu-1.stderr.txt: nvg: command buffer phases over the last 256 of 256 (us p50/p90/p99): commit->submit 42/184/2526;
vkQueueSubmit2 33/68/2008; submitted->seen done 135/361/1876; completion handlers 432/1500/3047.
This pass's burst was abnormal (load p50 20.4 s, rAF max 1432 ms): see gpu-1.sample-gpu.txt.
