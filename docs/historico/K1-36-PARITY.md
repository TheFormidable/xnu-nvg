# K1-36: revalidate display pipes and reject stale Metal imports

Independent implementation on top of K1-35. No donor source copied.

- NVGA: before a mode broadcast, re-read the display count, every pipe and its framebuffer. Reject null, unreadable, duplicate published-head mappings and loss of a previously verified head. Do not silently re-register an existing head. The registration lock does not prove that unrelated family mutations are serialized; termination and pipe lifetime remain open.
- NVGMetal: reject known stale IOSurface imports and abort when a refresh or DIRTY reports a different VRAM block. Release opened holds without submitting the command on DIRTY MOVED. Already issued DIRTY calls are not rolled back. Other hold-refusal policy and multi-queue ownership remain separate work.
- Regression checks added to the host framebuffer registration suite and Vulkan-backed presentation suite. No physical validation claimed.
- Main, EFI and the installed macOS driver are untouched.

## DPMS and first-arm retry

- Framebuffer: head-off never indexes the external scanout sentinel; validate active indices and reject a power change while a flip is pending. Wake on the home buffer and clear external ownership only after successful KAPI commit. Keep external ownership on failed wake. Host test exercises external scanout, off, rejected wake, then successful wake. This does not implement PM retry scheduling or prove hardware wake.
- Accelerator: an explicit level 3/4 may retry the first arm after a failed pipe verification, without registering a duplicate head.
