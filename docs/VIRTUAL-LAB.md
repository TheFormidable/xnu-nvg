# XNU-NVG Virtual Lab

> **Nota (22-dic-2026):** Solo es el modelo en Python. Isaac descartó el laboratorio con GPU, GSP y RM simulados; antes de cada reinicio se usa `tools/check_paquete.sh`. El estado actual está en el [README](../README.md) y lo que falta en [PENDIENTES](PENDIENTES.md).

The Virtual Lab is a deterministic host-side validation harness inspired by the
hardware-independent testing approach described by NVIDIA. It is deliberately
smaller than a PCI emulator or GPU emulator and does not embed or replace
NVIDIA Mokka.

## Purpose

Exercise XNU-NVG's driver-facing contracts on Linux, macOS, and GitHub Actions
without requiring an installed NVIDIA GPU. The first increment covers:

- PCI identity and declared BAR-aperture descriptor validation;
- driver lifecycle ordering (probe, RM, GSP, ready);
- RM/GSP firmware-version pairing;
- bounded, alignment-aware synthetic VRAM allocation and cleanup;
- managed virtual-address mappings, synthetic SYSTEM/VRAM residency changes, overlap checks, and cleanup;
- synthetic command submission and fence completion;
- repeatable fault injection for RM, GSP, BAR, DMA, VRAM, UVM map/migration, fences, and device loss.

Every report is labelled **SIMULATED**. Reports explicitly state
**hardware_verified: false**.

## Run it

From the repository root:

    python3 -m unittest discover -s virtual_lab/tests -v
    python3 -m virtual_lab --scenario all
    python3 -m virtual_lab --scenario faults --json

The CLI exits non-zero if a scenario fails. It has no third-party Python
dependencies and does not require root privileges.

## RTX 5050 target profile

The file virtual_lab/profiles/rtx5050-gb207.json records the project's RTX 5050 /
GB207 target, NVIDIA's vendor ID, the project's stated 8 GiB capacity, and
the selected build target 620.85.02. This remains simulation metadata only; the last
physically validated driver baseline is 620.70.06.

The profile intentionally leaves the PCI device ID and BAR aperture sizes
unset. Those must come from a captured inventory on the actual machine; the
lab must not turn guesses into hardware facts. Values in the memory allocator
are synthetic budgets, not a report of currently available or physically
mapped VRAM.

## Simulation boundary

The initial increment does **not**:

- enumerate real PCI devices or read PCI configuration space;
- map BAR0/BAR1 or access MMIO registers;
- load XnuNvgRM, NVGDisplay, NVGFramebuffer, NVGAccelerator, or UVM;
- load GSP firmware or speak the real GSP mailbox/protocol;
- allocate physical VRAM, pin or migrate pages, perform DMA, execute GPU
  commands, or measure GPU timing/performance;
- instantiate a real Vulkan device, compile NVIDIA shaders, or run Metal;
- validate WindowServer, display output, sleep/wake, AMFI, or kernel stability.

A PASS in this lab proves only that a deterministic software contract and its
expected failure handling passed. It is not a substitute for the repository's
host conformance tests or K1 hardware tests.

## Integration model

The simulator is kept outside production kernel and user-space paths. Tests
use the same state and failure model on every host. The dedicated workflow
at .github/workflows/virtual-lab.yml runs it on pushes and pull requests.
Future increments can add separately named simulated contracts for UVM
migration, memory residency, command channels, and NVKMS power-management
locking without allowing simulated results to be counted as physical GPU tests.
