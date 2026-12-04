# /dev/nvidia-uvm for the optional CUDA module

## Why

`libcuda.so.620.70.06` runs as the optional slot 32 of the in-process loader. On the RTX 5050 its `cuInit` now gets
through the RM handshake: build version (0x101), the PID share policies (0xd04) and the confidential-compute object
(0xcb33). It then reads `/sys/module/nvidia_uvm` and `/proc/devices` and opens `/dev/nvidia-uvm`. That open returned
ENODEV, so `cuInit` called `UVM_DEINITIALIZE` on the failed descriptor and gave up. This was observed on hardware with
the guard clean (`s146/runs/f2-*`, `f3-cc`). CUDA cannot start without a UVM device. NVRM.kext has none, and other kexts
cannot link against it because it declares no `OSBundleCompatibleVersion`.

## Shape

```
libcuda.so (guest)  ── ioctl(/dev/nvidia-uvm) ──▶ guest_entry.c ─▶ uvm_fd.c ── IOConnectCallStructMethod ──▶ NVGUVM.kext
                                                                                                              │
                                                     NVRM::callPlatformFunction("nvUvmOps") ◀── table ────────┘
                                                     rm_gpu_ops_* (NVIDIA RM), sleep gate, client-owner check
```

- **NVRM (nvidia-macos-driver, `kexts/NVRM/nvrm_uvm*.{h,cpp}`)** returns a versioned table of 39 NVIDIA
  `rm_gpu_ops_*` operations.
  - Each operation runs inside NVRM's sleep gate.
  - The four that take a user's RM client handle check first that the client belongs to the calling process. They are
    `get_gpu_info`, `dup_address_space`, `dup_memory` and `retain_channel`, and the check is RM patch `621`, which
    compares `ProcID`. Upstream UVM leaves `rmCtrlFd` unchecked (NVIDIA bug 1624521).
  - Faults, access counters, confidential computing, NVLink and SR-IOV paging are not offered, because NVRM routes no
    interrupts for them.
- **NVGUVM.kext (`kexts/NVGUVM`)** is a separate kext and a child of NVRM.
  - Before it registers, it compares the table's ABI version, RM version and the size of each of the 19 RM structures.
    On any difference it does not start, so the device stays absent.
  - One user-client connection is one open of `/dev/nvidia-uvm`. The selector is the ioctl number, and the parameter
    structure goes in and out at exactly its size.
- **xnu-nvg (`native/uvm_fd.c`, `guest_fd.c`, `guest_entry.c`)** handles the guest side.
  - The `UVM` descriptor kind is opened by the path `/dev/nvidia-uvm`. A dup shares the connection, and the connection
    closes with the last descriptor.
  - A UVM descriptor is never inherited or forked. Worker cleanup closes UVM descriptors before the RM descriptors they
    depend on.
  - The ioctl table lists each routed command and its size. A command not in it fails with EINVAL, like the Linux
    driver, and the kext is not asked.
  - `UVM_MM_INITIALIZE` is sent to the connection that `uvmFd` names. A `uvmFd` that is not a UVM descriptor gets
    `NV_ERR_INVALID_ARGUMENT` without a kernel call.

**Without NVGUVM.kext nothing changes.** The open still fails with ENODEV, Metal, Vulkan and OpenGL processes never
open the device, and no CUDA or RM state is created for them.

## Phases

| Phase | What | State |
|---|---|---|
| U0 | NVRM `nvUvmOps` table and RM patch 621 (client owner) | built (NVRM, 0 warnings); loaded on the RTX 5050 in the separate test boot (2026-12-03) |
| U1 | NVGUVM.kext: `UVM_INITIALIZE`, `UVM_DEINITIALIZE`, `UVM_PAGEABLE_MEM_ACCESS` (false: no HMM/ATS), `UVM_MM_INITIALIZE` (`NV_WARN_NOTHING_TO_DO`: no MMU notifiers); xnu-nvg descriptor bridge | **passed on the RTX 5050** in the separate test boot (2026-12-03) |
| U2 | `UVM_REGISTER_GPU` / `UNREGISTER_GPU`: RM session and device, `get_gpu_info` with the caller's client checked, caps, FB and ECC info; faults left off | to port |
| U3 | `UVM_REGISTER_GPU_VASPACE`, the page tree and channels: `uvm_channel`, `uvm_push`, `uvm_pushbuffer`, `uvm_tracker`, `uvm_mmu`, Blackwell/Hopper HAL from NVIDIA's MIT `kernel-open/nvidia-uvm` | to port |
| U4 | `UVM_CREATE_EXTERNAL_RANGE`, `UVM_MAP_EXTERNAL_ALLOCATION`, `UVM_FREE`, `UVM_ALLOC_SEMAPHORE_POOL`, `UVM_REGISTER_CHANNEL` | to port |

Each phase routes its ioctls only when they work end to end. Until then they are refused, so `cuInit` fails openly and
never on a faked answer. Managed memory (`cudaMallocManaged`) needs replayable faults, so it stays outside version 1 of
the table.

## Physical test boot (2026-12-03)

The test kexts are never installed. A separate OpenCore on a USB stick (nvidia-macos-driver `tools/uvm_exp_usb.sh`,
branch `claude/nvrm-uvm-exp`) injects `NVRMUVMExp.kext` (the installed 3.0.53 NVRM source plus the table and patch 621,
bundle `com.nullmoth.NVRM.uvmexp`, probe score 2000) and `NVGUVM.kext`. Starting without the stick is the normal boot,
unchanged. `s148/uvm-exp-check.sh` records the boot and runs the Stage 146 guarded cuInit probe.

- The test NVRM owned the card; the installed NVRMFB, NVAccel, NVRMAGDC and NMXAudio attached to it; WindowServer and
  the desktop came up; NVGUVM published `NVGUVMABI=1` and `NVGUVMRm=620.70.06`.
- cuInit opened `/dev/nvidia-uvm` twice and got real answers from the kext: `UVM_INITIALIZE` NV_OK,
  `UVM_MM_INITIALIZE` `NV_WARN_NOTHING_TO_DO`, `UVM_PAGEABLE_MEM_ACCESS` NV_OK (false). It then asked
  `NV0000_CTRL_CMD_SYNC_GPU_BOOST_GROUP_INFO` (0xa04), now an exact read-only root profile, which RM answered NV_OK.
- The next step cuInit takes is outside UVM: `NV01_DEVICE_0` (0x80) on its own root client with
  `vaMode=MULTIPLE_VASPACES` and no explicit params size. The RM profile refuses it (EOPNOTSUPP), so cuInit calls
  `UVM_DEINITIALIZE` and stops. That device profile is the next work item; no UVM ioctl beyond U1 was asked yet.
- That device profile was then added, and the boot was used to follow cuInit as far as it goes (runs `s148-u1d` to
  `s148-u2a`). Each next RM call got an exact profile, a host fixture and a real RM answer: the multi-VA device,
  HOST_GET_CAPS_V2, the subdevice, NV2081_BINAPI with its optional params, GPU_GET_GID_INFO, BUS_GET_PCI_BAR_INFO,
  PCIE_SUPPORTED_GPU_ATOMICS (no P2P), FB_GET_INFO_V2 topology indices, GPU_GET_MEMOP_ENABLE, ALLOC_OS_EVENT on the
  subdevice, GR GPC/TPC masks, GR_GET_CAPS_V2, CE_GET_ALL_CAPS, CE_GET_LCE_SHIM_INFO, GR_GET_SM_ISSUE_RATE_MODIFIER,
  GRMGR_GET_GR_FS_INFO (non-MIG queries only), FB_GET_CAPS_V2, GET_ADDR_SPACE_TYPE with RESERVE_ON_UNMAP,
  GSP_GET_FEATURES, and the CPU mappings of the USERMODE doorbell (WRITE_ONLY) and the RUSD page (READ_ONLY), both
  with RESERVE_ON_UNMAP and sent to RM as the reviewed requests.
- Still refused and tolerated by cuInit: the opaque BINAPI control 0x20810108 (GSP passthrough, no reviewed layout),
  GET_GPU_FABRIC_PROBE_INFO and GET_SKYLINE_INFO (NVLink fabric and MIG, absent on this card).
- Where it stops now: cuInit allocates `FERMI_VASPACE_A` with `IS_EXTERNALLY_OWNED | ENABLE_PAGE_FAULTING` (0x48) and
  base 0x1000. That is the UVM-owned, replayable-fault address space: it needs UVM_REGISTER_GPU and
  UVM_REGISTER_GPU_VASPACE plus fault servicing (U2 to U4). It stays refused until that exists; turning page faulting on
  without a fault handler would leave GPU faults unserviced.
- Guard: WindowServer unchanged, all 30 NVRM/NVAccel fault counters unchanged (Xid 0) on every run.
- One attempt panicked at 74 s on an NVMe flush timeout of the system SSD; the same panic happened on 2026-12-01 in a
  normal boot, before any of this work, so it is not counted against the test build.

## Rules that hold

- Do not load the kexts without Isaac's explicit approval for that step. Building them does not need it.
- Never fake a UVM answer, a GPU registration or a mapping. A status reaches the guest only from the kext, and the kext
  only answers what it really did.
- Do not patch NVIDIA's libraries. Patch 621 is an additive RM source patch: no existing path calls it.
- Do not touch WindowServer. The UVM kext matches only NVRM, in its own category, and makes no RM call until a process
  registers a GPU.
- Check the NVRM/Xid counters and WindowServer before and after every physical run.

## Checks

- `native/test_uvm_fd.c` (in `native/test_abi_runtime.sh`) uses a recording transport to check:
  - ENODEV when there is no kext
  - open flags
  - exact sizes
  - EINVAL for a command that is not routed, without calling the kext
  - routing of `UVM_MM_INITIALIZE`
  - dup, dup2 and close sharing and releasing one connection
  - fork refused while a descriptor is open
- nvidia-macos-driver `tools/test_nvrm_uvm_ops.py` checks:
  - the generated list against `rm-gpu-ops.h`
  - that the client check runs before the RM call
  - the sleep gate on every operation
  - that NVGUVM never calls the RM directly
