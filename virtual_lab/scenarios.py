"""Repeatable smoke and fault-injection scenarios for the Virtual Lab."""

from __future__ import annotations

from typing import Callable, Dict, List, Tuple

from .core import (
    SIMULATION_CLASS,
    Fault,
    GpuProfile,
    LabError,
    Residency,
    VirtualGpu,
    VirtualUVM,
)


def _ready_gpu(profile: GpuProfile) -> VirtualGpu:
    gpu = VirtualGpu(profile)
    gpu.probe(profile.vendor_id, profile.device_id)
    gpu.initialize_rm(profile.reference_driver_version)
    gpu.boot_gsp(profile.reference_driver_version)
    gpu.start()
    return gpu


def run_smoke(profile: GpuProfile) -> dict:
    """Exercise a complete synthetic probe → RM → GSP → allocation → fence path."""
    gpu = _ready_gpu(profile)
    allocation = gpu.allocate_vram(1024 * 1024)
    fence = gpu.submit_fill(4096, 0xA5A5A5A5)
    gpu.wait_fence(fence)
    gpu.free_vram(allocation.handle)
    report = gpu.diagnostics()
    uvm = VirtualUVM(profile)
    managed = uvm.map_managed(0x100000000, 2 * profile.memory_alignment_bytes)
    uvm.migrate(managed.handle, Residency.VRAM)
    uvm.unmap(managed.handle)
    return {
        "name": "smoke",
        "result": "PASS",
        "classification": SIMULATION_CLASS,
        "assertions": [
            "PCI profile contract accepted",
            "RM lifecycle completed",
            "matching GSP firmware version accepted",
            "VRAM allocation and cleanup completed",
            "synthetic fill command fence signaled",
            "managed UVM range mapped, migrated to VRAM, and unmapped",
        ],
        "diagnostics": report,
        "uvm_diagnostics": uvm.diagnostics(),
    }


def _expect_fault(
    name: str,
    expected_code: str,
    action: Callable[[], None],
) -> dict:
    try:
        action()
    except LabError as exc:
        passed = exc.code == expected_code
        return {
            "name": name,
            "result": "PASS" if passed else "FAIL",
            "classification": SIMULATION_CLASS,
            "expected_error": expected_code,
            "observed_error": exc.code,
            "message": exc.message,
        }
    return {
        "name": name,
        "result": "FAIL",
        "classification": SIMULATION_CLASS,
        "expected_error": expected_code,
        "observed_error": None,
        "message": "Expected failure was not raised",
    }


def run_fault_matrix(profile: GpuProfile) -> dict:
    """Exercise deterministic error paths; all devices are isolated per case."""
    cases: List[Tuple[str, str, Callable[[], None]]] = []

    def rm_failure() -> None:
        gpu = VirtualGpu(profile)
        gpu.probe(profile.vendor_id)
        gpu.faults.arm(Fault.RM_INIT_FAILURE)
        gpu.initialize_rm()

    def gsp_timeout() -> None:
        gpu = VirtualGpu(profile)
        gpu.probe(profile.vendor_id)
        gpu.initialize_rm()
        gpu.faults.arm(Fault.GSP_TIMEOUT)
        gpu.boot_gsp(profile.reference_driver_version)

    def invalid_bar() -> None:
        gpu = VirtualGpu(profile)
        gpu.probe(profile.vendor_id, bars={0: 0})

    def firmware_mismatch() -> None:
        gpu = VirtualGpu(profile)
        gpu.probe(profile.vendor_id)
        gpu.initialize_rm()
        gpu.boot_gsp("0.0.0")

    def vram_exhaustion() -> None:
        gpu = _ready_gpu(profile)
        gpu.allocate_vram(profile.vram_bytes)
        gpu.allocate_vram(4096)

    def dma_map_failure() -> None:
        gpu = _ready_gpu(profile)
        gpu.faults.arm(Fault.DMA_MAP_FAILURE)
        gpu.submit_fill(4096)

    def fence_timeout() -> None:
        gpu = _ready_gpu(profile)
        gpu.faults.arm(Fault.FENCE_TIMEOUT)
        fence = gpu.submit_fill(4096)
        gpu.wait_fence(fence)

    def gpu_removed() -> None:
        gpu = _ready_gpu(profile)
        gpu.faults.arm(Fault.GPU_REMOVED)
        gpu.submit_fill(4096)


    def uvm_map_failure() -> None:
        uvm = VirtualUVM(profile)
        uvm.faults.arm(Fault.UVM_MAP_FAILURE)
        uvm.map_managed(0x100000000, profile.memory_alignment_bytes)

    def uvm_migration_failure() -> None:
        uvm = VirtualUVM(profile)
        region = uvm.map_managed(0x100000000, profile.memory_alignment_bytes)
        uvm.faults.arm(Fault.UVM_MIGRATION_FAILURE)
        uvm.migrate(region.handle, Residency.VRAM)

    cases.extend([
        ("rm_init_failure", "RM_INIT_FAILURE", rm_failure),
        ("gsp_timeout", "GSP_TIMEOUT", gsp_timeout),
        ("invalid_bar", "INVALID_BAR", invalid_bar),
        ("firmware_version_mismatch", "FIRMWARE_VERSION_MISMATCH", firmware_mismatch),
        ("vram_exhaustion", "VRAM_EXHAUSTED", vram_exhaustion),
        ("dma_map_failure", "DMA_MAP_FAILURE", dma_map_failure),
        ("fence_timeout", "FENCE_TIMEOUT", fence_timeout),
        ("gpu_removed", "GPU_REMOVED", gpu_removed),
        ("uvm_map_failure", "UVM_MAP_FAILURE", uvm_map_failure),
        ("uvm_migration_failure", "UVM_MIGRATION_FAILURE", uvm_migration_failure),
    ])

    results = [_expect_fault(name, code, action) for name, code, action in cases]
    return {
        "name": "fault_matrix",
        "result": "PASS" if all(item["result"] == "PASS" for item in results) else "FAIL",
        "classification": SIMULATION_CLASS,
        "cases": results,
    }


def run_all(profile: GpuProfile) -> dict:
    smoke = run_smoke(profile)
    faults = run_fault_matrix(profile)
    return {
        "name": "virtual_lab_all",
        "result": "PASS" if smoke["result"] == "PASS" and faults["result"] == "PASS" else "FAIL",
        "classification": SIMULATION_CLASS,
        "hardware_verified": False,
        "scenarios": [smoke, faults],
    }
