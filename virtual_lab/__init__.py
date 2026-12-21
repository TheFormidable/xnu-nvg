"""XNU-NVG Virtual Lab: deterministic host-side driver contract simulation.

Every result produced here is SIMULATED. This package never opens PCI devices,
loads kernel extensions, maps physical BARs, or submits work to a real GPU.
"""

from .core import (
    DeviceState,
    Fault,
    GpuProfile,
    LabError,
    ManagedRegion,
    MemoryAllocation,
    Residency,
    VirtualGpu,
    VirtualUVM,
    load_profile,
)
from .scenarios import run_all, run_fault_matrix, run_smoke

__all__ = [
    "DeviceState",
    "Fault",
    "GpuProfile",
    "LabError",
    "ManagedRegion",
    "MemoryAllocation",
    "Residency",
    "VirtualGpu",
    "VirtualUVM",
    "load_profile",
    "run_all",
    "run_fault_matrix",
    "run_smoke",
]
