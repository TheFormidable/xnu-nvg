# Stage 48 — empty-channel scheduling

Stage 47 on 0bf8773 passed three focused rounds: 78/78 explicit RM frees, 51/51 connections, 1,572,864 zero bytes verified per round (two CPU passes); 677 worker host bindings, 12 weak zero, 57 pending. No vendor or GPU work execution.

NVIDIA 620.70.06 ctrla06f/ctrla06fgpfifo.h specifies 0xa06f0103 and exactly three NvBool bytes. Only enable=1 or 0, both skip flags zero. Gate on own delayed channel, fresh zero-verified physical ring and USERD, successful bind and token retrieval. Reject duplicate transitions, foreign handles, noncanonical payloads, free while enabled and ambiguous transport. Invalidate zero proof after pattern write or free/channel destruction. If disable is refused, do not free live scheduled resources or blindly retry; close the owned connection and report explicit cleanup failure. A successful RM schedule status is not independent runlist readback or GPU work execution.

The integrated probe enables and disables an empty channel once per round, with no USERD write after channel allocation, no ring entries, no producer update and no doorbell. Scheduling may affect the live GPU; no root or installation. Stop at first failure. Save work first. Mock fixture checks RM refusal and state preservation. Next: notifier and command/fence storage, submission and completion proof.

ELF: add four exact optional ZSTD trace hooks to reviewed weak-zero policy; the inventory proved undefined weak unversioned GLOB_DAT. Public ZSTD source declares these as weak trace hooks (https://fuchsia.googlesource.com/third_party/zstd/+/ac66b19e6bd6b83238bf008eecc1298105298532/lib/common/zstd_trace.h). No runtime execution yet; __morestack remains pending. Expected 53 worker / 62 guest pending. No reference-driver changes.
