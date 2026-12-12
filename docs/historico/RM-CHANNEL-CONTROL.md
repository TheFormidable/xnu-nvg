# Stage 45: channel control and ABI debt inventory

Stage 44 physical PASS on 4974683: 3/3 delayed GPFIFO allocations, 78/78 objects, 39/39 physical connections in GPFIFO probes. No privileged channel, no notifier, no GPU submission.

Allowlist exactly the owned channel's 4-byte NVA06F_CTRL_CMD_BIND (0xa06f0104, graphics engine 1), NVC36F_CTRL_CMD_GPFIFO_SET_WORK_SUBMIT_TOKEN_NOTIF_INDEX (0xc36f010a, index 1), and NVC36F_CTRL_CMD_GPFIFO_GET_WORK_SUBMIT_TOKEN (0xc36f0108, output uint32). Ordered controls, real status, no token publication on error, poison on ambiguous transport, reset on channel free. The physical probe checks these controls without enabling scheduling or touching USERD. The default notification index is 1 per nvos.h. RM may refuse token access before scheduling or without an error notifier; preserve real status, no retry or privileged fallback. An opaque token is not execution evidence. Actual returned token is not logged or used.

Sources: NVIDIA 620.70.06 ctrl/ctrla06f/ctrla06fgpfifo.h, ctrl/ctrlc36f.h, nvos.h; reference-driver audited 7ae653d nvk/nvk-macos.patch. reference-driver schedules before requesting token; this gate intentionally tests unscheduled access independently. Scheduling is still forbidden: ring initialization and notifier lifetime must be reviewed before enabling it. No command submission or reference-driver change.

Independent ELF stream: native_bind.py now prints the exact remaining guest relocation groups by module/symbol/provider/version/category/type. Pending relocation count is not a runtime closure guarantee. Use the inventory to prioritize actual required ABI providers and supervised initialization.

Run python3 run_matrix.py --repeat 3. No root. 
