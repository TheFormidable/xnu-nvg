# Stage 44: delayed Blackwell GPFIFO allocation

Stage 43 physical matrix PASS on RTX 5050: three rounds, nine TSG/context pairs, 66/66 handles in channel-prep. No GPU commands executed.

This stage adds an exact 376-byte NV_CHANNEL_ALLOC_PARAMS for NVIDIA 620.70.06, class BLACKWELL_CHANNEL_GPFIFO_B (0xca6f), observed in the physical class list. Only a delayed-scheduling graphics channel under the owned TSG/context, one existing system-memory DMA mapping as ring and one owned local USERD object are accepted. No privileged flags, scheduling, bind controls, notification mapping, doorbells or submission. Refusal is expected if RM requires an error notifier/context DMA; do not silently use a privileged fallback. The synthetic fixture checks ownership, size, privileged flag refusal and reverse teardown. The physical probe allocates a 256 KiB ring and 512 KiB USERD and frees the channel before unbinding. Real hardware success is unverified. A PASS does not establish GPU execution.

Sources: NVIDIA open-gpu-kernel-modules tag 620.70.06 src/common/sdk/nvidia/inc/alloc/alloc_channel.h, nvlimits.h and class/clca6f.h; reference-driver 7ae653d nvk/nvk-macos.patch lines 10176-10305. The reference-driver path also uses an error notifier/context DMA; that is intentionally omitted from the initial unscheduled allocation probe. If RM refuses, add the exact owned notifier ABI next, not arbitrary forwarding.

Run python3 run_matrix.py --repeat 3. Stop after any physical failure; collect the RM status and errno. Do not run as root. No changes to ref.
