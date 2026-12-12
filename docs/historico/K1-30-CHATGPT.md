# K1-30 experimental integration

Only chatgpt/k1-30 changes. Keep the normal boot and the known-good USB untouched.
Imported 24 paths from 4ee7d76, 95513bd and 79f5a3e after checking their base blobs against main 27d2243.
The initial integration includes #156, #160–162, NVGA 0.6.6 and opt-in nvgfbearly=1.
Do not activate nvgfbearly on the first reboot: K1 24 had a hard hang and the synchronous variant is not validated.

New work: overflow-safe indexed draw span and static indirect index binding checks; regression cases; exact SecurityAgent BGR10A2 layout diagnostics; fast snapshots and focused presentation logs.
These are candidate fixes and diagnostics, NOT evidence that Xid 69 or display output is fixed.
P2 copy fallback remains open until ws-req establishes the actual import contract and the copy/hold/lifetime path can be verified. Never reinterpret the wrong pitch.
The original AIR shader remains AIR->NVVM->S3. No changes to main or Claude branches. #158 heap diagnostics and strict-math integration are separate work.

## Build (normal boot, no sudo)
Use the existing OGKM 620.70.06 and pinned vendor-local directory; specify actual paths. The build script uses the MacPorts LLVM 20 and existing Vulkan headers by default.
Run from a clean worktree (no reused binaries).
    bash tools/k1-30-build.sh "$OGKM" "$VENDOR_LOCAL" "$OUT"

The validation bundle carries experimental capability claims, only for K1 validation. The script performs no install or GPU execution.
Inspect commit.txt and each log; do not proceed on a FAIL or nonzero exit.
For auxKC, run the existing check scripts before any install:
    sudo bash kernel/accel/kext/install_auxkc.sh check "$OUT/accel"
    sudo bash kernel/nvgfb/mac/aux_nvgfb.sh check "$OUT/fb/target/NVGFramebuffer.kext"
Use the installed versions/backup paths and check results to decide what needs replacing. Do not run install automatically.

## Test (only after K1 is stable; no concurrent GPU tests)
    "$OUT/metal/nvgmetal_textures" "$OUT/metal/NVGMetal.bundle" "$OUT/metal/nvgmetal_textures.metallib" --only ws-req
    "$OUT/metal/nvgmetal_present" "$OUT/metal/NVGMetal.bundle" --no-window
If WindowServer loops, capture ioreg and logs rather than launching more GPU work. The updated optional autodump script records NVGAccelerator at t15/t30 as well as regular snapshots.
K1 success requires a stable WindowServer, no new Xids, a real associated display pipe, completed flips and visible desktop. None of those is inferred from host tests.
