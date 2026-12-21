"""Deterministic, explicitly simulated NVIDIA/XNU driver contracts.

This is a host-side model, not a PCI emulator, GSP implementation, Vulkan ICD,
or GPU emulator. Its purpose is to test state transitions, bounds, cleanup,
and expected error paths without claiming hardware execution.
"""

from __future__ import annotations

import json
import math
import re
from dataclasses import dataclass
from enum import Enum
from pathlib import Path
from typing import Dict, Mapping, Optional


SIMULATION_CLASS = "SIMULATED"
_VERSION_RE = re.compile(r"^[0-9]+\.[0-9]+\.[0-9]+$")


class LabError(RuntimeError):
    """A deterministic failure raised by the virtual device model."""

    def __init__(self, code: str, message: str) -> None:
        super().__init__(message)
        self.code = code
        self.message = message

    def as_dict(self) -> dict:
        return {"code": self.code, "message": self.message}


class DeviceState(str, Enum):
    DETACHED = "detached"
    PROBED = "probed"
    RM_READY = "rm_ready"
    GSP_READY = "gsp_ready"
    READY = "ready"
    LOST = "lost"


class Fault(str, Enum):
    INVALID_BAR = "invalid_bar"
    RM_INIT_FAILURE = "rm_init_failure"
    GSP_TIMEOUT = "gsp_timeout"
    DMA_MAP_FAILURE = "dma_map_failure"
    VRAM_EXHAUSTED = "vram_exhausted"
    FENCE_TIMEOUT = "fence_timeout"
    GPU_REMOVED = "gpu_removed"
    UVM_MAP_FAILURE = "uvm_map_failure"
    UVM_MIGRATION_FAILURE = "uvm_migration_failure"


class FenceState(str, Enum):
    SIGNALED = "signaled"
    PENDING = "pending"


@dataclass(frozen=True)
class GpuProfile:
    name: str
    architecture: str
    vendor_id: int
    device_id: Optional[int]
    vram_bytes: int
    reference_driver_version: str
    memory_alignment_bytes: int
    bar_sizes: Mapping[int, Optional[int]]
    evidence: Mapping[str, str]

    @classmethod
    def from_dict(cls, data: Mapping[str, object]) -> "GpuProfile":
        try:
            bars_raw = data["bar_sizes"]
            if not isinstance(bars_raw, dict):
                raise TypeError("bar_sizes must be an object")
            bars = {
                int(index): (None if size is None else int(size))
                for index, size in bars_raw.items()
            }
            evidence_raw = data.get("evidence", {})
            if not isinstance(evidence_raw, dict):
                raise TypeError("evidence must be an object")
            profile = cls(
                name=str(data["name"]),
                architecture=str(data["architecture"]),
                vendor_id=int(str(data["vendor_id"]), 0),
                device_id=(
                    None
                    if data.get("device_id") is None
                    else int(str(data["device_id"]), 0)
                ),
                vram_bytes=int(data["vram_bytes"]),
                reference_driver_version=str(data["reference_driver_version"]),
                memory_alignment_bytes=int(data["memory_alignment_bytes"]),
                bar_sizes=bars,
                evidence={str(k): str(v) for k, v in evidence_raw.items()},
            )
        except (KeyError, TypeError, ValueError) as exc:
            raise ValueError("Invalid GPU profile: " + str(exc)) from exc

        profile.validate()
        return profile

    def validate(self) -> None:
        if not self.name.strip() or not self.architecture.strip():
            raise ValueError("Profile name and architecture are required")
        if not 0 <= self.vendor_id <= 0xFFFF:
            raise ValueError("vendor_id must fit in 16 bits")
        if self.device_id is not None and not 0 <= self.device_id <= 0xFFFF:
            raise ValueError("device_id must fit in 16 bits")
        if self.vram_bytes <= 0:
            raise ValueError("vram_bytes must be positive")
        if not _VERSION_RE.fullmatch(self.reference_driver_version):
            raise ValueError("reference_driver_version must be MAJOR.MINOR.PATCH")
        alignment = self.memory_alignment_bytes
        if alignment <= 0 or alignment & (alignment - 1):
            raise ValueError("memory_alignment_bytes must be a power of two")
        for index, size in self.bar_sizes.items():
            if not 0 <= index <= 5:
                raise ValueError("BAR index must be between 0 and 5")
            if size is not None and (size <= 0 or size & (size - 1)):
                raise ValueError("Known BAR aperture sizes must be powers of two")


@dataclass(frozen=True)
class MemoryAllocation:
    handle: int
    requested_bytes: int
    committed_bytes: int
    location: str = "VRAM"


class Residency(str, Enum):
    SYSTEM = "system"
    VRAM = "vram"


@dataclass(frozen=True)
class ManagedRegion:
    handle: int
    start: int
    size: int
    residency: Residency
    generation: int = 0


class VirtualUVM:
    """Synthetic managed-VA map and residency model; never pins or migrates pages."""

    def __init__(
        self,
        profile: GpuProfile,
        faults: Optional[FaultInjector] = None,
        va_start: int = 0x100000000,
        va_size: int = 1 << 36,
    ) -> None:
        profile.validate()
        if va_start < 0 or va_size <= 0 or va_start + va_size > (1 << 64):
            raise ValueError("Invalid synthetic UVM address-space bounds")
        self.profile = profile
        self.faults = faults if faults is not None else FaultInjector()
        self.va_start = va_start
        self.va_limit = va_start + va_size
        self._next_handle = 1
        self._regions: Dict[int, ManagedRegion] = {}

    def _validate_range(self, start: int, size: int) -> None:
        alignment = self.profile.memory_alignment_bytes
        if start < self.va_start or size <= 0 or start + size > self.va_limit:
            raise LabError("UVM_INVALID_RANGE", "Managed VA range is outside the synthetic address space")
        if start % alignment or size % alignment:
            raise LabError("UVM_ALIGNMENT", f"Managed VA ranges must align to {alignment} bytes")

    def map_managed(self, start: int, size: int, residency: Residency = Residency.SYSTEM) -> ManagedRegion:
        self._validate_range(start, size)
        target = Residency(residency)
        for region in self._regions.values():
            if start < region.start + region.size and region.start < start + size:
                raise LabError("UVM_OVERLAP", "Managed VA range overlaps an existing mapping")
        self.faults.raise_if_armed(Fault.UVM_MAP_FAILURE, "Injected UVM map failure")
        handle = self._next_handle
        self._next_handle += 1
        region = ManagedRegion(handle, start, size, target)
        self._regions[handle] = region
        return region

    def migrate(self, handle: int, residency: Residency) -> ManagedRegion:
        region = self._regions.get(handle)
        if region is None:
            raise LabError("UVM_UNKNOWN_REGION", f"Managed region {handle} is not mapped")
        target = Residency(residency)
        self.faults.raise_if_armed(
            Fault.UVM_MIGRATION_FAILURE,
            "Injected UVM residency migration failure",
        )
        migrated = ManagedRegion(
            region.handle,
            region.start,
            region.size,
            target,
            region.generation + (target != region.residency),
        )
        self._regions[handle] = migrated
        return migrated

    def unmap(self, handle: int) -> None:
        if self._regions.pop(handle, None) is None:
            raise LabError("UVM_UNKNOWN_REGION", f"Managed region {handle} is not mapped")

    def query(self, handle: int) -> ManagedRegion:
        region = self._regions.get(handle)
        if region is None:
            raise LabError("UVM_UNKNOWN_REGION", f"Managed region {handle} is not mapped")
        return region

    def diagnostics(self) -> dict:
        return {
            "classification": SIMULATION_CLASS,
            "hardware_verified": False,
            "synthetic_va_start": self.va_start,
            "synthetic_va_limit": self.va_limit,
            "alignment_bytes": self.profile.memory_alignment_bytes,
            "mapped_regions": len(self._regions),
            "regions": [
                {
                    "handle": region.handle,
                    "start": region.start,
                    "size": region.size,
                    "residency": region.residency.value,
                    "generation": region.generation,
                }
                for region in sorted(self._regions.values(), key=lambda item: item.start)
            ],
        }


@dataclass(frozen=True)
class Fence:
    sequence: int
    state: FenceState
    operation: str
    classification: str = SIMULATION_CLASS


class FaultInjector:
    """One-shot, deterministic fault injection for host tests."""

    def __init__(self) -> None:
        self._armed: Dict[Fault, int] = {}

    def arm(self, fault: Fault, hits: int = 1) -> None:
        if hits < 1:
            raise ValueError("hits must be at least one")
        self._armed[fault] = self._armed.get(fault, 0) + hits

    def consume(self, fault: Fault) -> bool:
        remaining = self._armed.get(fault, 0)
        if remaining <= 0:
            return False
        if remaining == 1:
            self._armed.pop(fault, None)
        else:
            self._armed[fault] = remaining - 1
        return True

    def raise_if_armed(self, fault: Fault, message: str) -> None:
        if self.consume(fault):
            raise LabError(fault.value.upper(), message)


class VirtualGpu:
    """Stateful model of the small driver-facing contract surface.

    The model tracks lifecycle, declared BAR apertures, a bounded VRAM pool,
    one-shot failures, and synthetic command/fence completion. No operation
    reaches PCI config space, MMIO, firmware, the kernel, or a physical GPU.
    """

    def __init__(
        self,
        profile: GpuProfile,
        faults: Optional[FaultInjector] = None,
    ) -> None:
        profile.validate()
        self.profile = profile
        self.faults = faults if faults is not None else FaultInjector()
        self.state = DeviceState.DETACHED
        self.driver_version: Optional[str] = None
        self.firmware_version: Optional[str] = None
        self._next_handle = 1
        self._next_fence = 1
        self._allocations: Dict[int, MemoryAllocation] = {}
        self._vram_committed = 0
        self._events = []

    def _event(self, name: str, **details: object) -> None:
        self._events.append({
            "event": name,
            "classification": SIMULATION_CLASS,
            **details,
        })

    def _require(self, *allowed: DeviceState) -> None:
        if self.state not in allowed:
            expected = ", ".join(state.value for state in allowed)
            raise LabError(
                "INVALID_STATE",
                f"Operation requires state [{expected}], current state is {self.state.value}",
            )

    def probe(
        self,
        vendor_id: int,
        device_id: Optional[int] = None,
        bars: Optional[Mapping[int, int]] = None,
    ) -> dict:
        self._require(DeviceState.DETACHED)
        if vendor_id != self.profile.vendor_id:
            raise LabError("VENDOR_MISMATCH", "PCI vendor does not match the selected profile")
        if self.profile.device_id is not None and device_id != self.profile.device_id:
            raise LabError("DEVICE_MISMATCH", "PCI device does not match the selected profile")

        self.faults.raise_if_armed(Fault.INVALID_BAR, "Injected invalid BAR descriptor")
        for index, size in (bars or {}).items():
            if index not in range(6) or size <= 0 or size & (size - 1):
                raise LabError("INVALID_BAR", f"BAR{index} has an invalid synthetic aperture size")
            expected = self.profile.bar_sizes.get(index)
            if expected is not None and size != expected:
                raise LabError("INVALID_BAR", f"BAR{index} does not match the profile aperture")

        self.state = DeviceState.PROBED
        identity_status = "exact" if self.profile.device_id is not None else "vendor-only"
        self._event(
            "pci_probe",
            vendor_id=f"0x{vendor_id:04x}",
            device_id=None if device_id is None else f"0x{device_id:04x}",
            identity_status=identity_status,
            bars_validated=sorted((bars or {}).keys()),
        )
        return {
            "state": self.state.value,
            "identity_status": identity_status,
            "classification": SIMULATION_CLASS,
        }

    def initialize_rm(self, driver_version: Optional[str] = None) -> None:
        self._require(DeviceState.PROBED)
        self.faults.raise_if_armed(Fault.RM_INIT_FAILURE, "Injected RM initialization failure")
        version = driver_version or self.profile.reference_driver_version
        if not _VERSION_RE.fullmatch(version):
            raise LabError("INVALID_VERSION", "Driver version must be MAJOR.MINOR.PATCH")
        self.driver_version = version
        self.state = DeviceState.RM_READY
        self._event("rm_initialized", driver_version=version)

    def boot_gsp(self, firmware_version: str) -> None:
        self._require(DeviceState.RM_READY)
        self.faults.raise_if_armed(Fault.GSP_TIMEOUT, "Injected GSP startup timeout")
        if not _VERSION_RE.fullmatch(firmware_version):
            raise LabError("INVALID_VERSION", "Firmware version must be MAJOR.MINOR.PATCH")
        if firmware_version != self.driver_version:
            raise LabError(
                "FIRMWARE_VERSION_MISMATCH",
                f"RM {self.driver_version} cannot be paired by this model with firmware {firmware_version}",
            )
        self.firmware_version = firmware_version
        self.state = DeviceState.GSP_READY
        self._event("gsp_ready", firmware_version=firmware_version)

    def start(self) -> None:
        self._require(DeviceState.GSP_READY)
        self.state = DeviceState.READY
        self._event("device_ready")

    def allocate_vram(self, requested_bytes: int) -> MemoryAllocation:
        self._require(DeviceState.READY)
        if requested_bytes <= 0:
            raise LabError("INVALID_ALLOCATION", "Allocation size must be positive")
        self.faults.raise_if_armed(Fault.VRAM_EXHAUSTED, "Injected VRAM allocation failure")
        alignment = self.profile.memory_alignment_bytes
        committed = int(math.ceil(requested_bytes / alignment) * alignment)
        if committed > self.profile.vram_bytes - self._vram_committed:
            raise LabError("VRAM_EXHAUSTED", "Synthetic VRAM budget is exhausted")

        handle = self._next_handle
        self._next_handle += 1
        allocation = MemoryAllocation(handle, requested_bytes, committed)
        self._allocations[handle] = allocation
        self._vram_committed += committed
        self._event(
            "vram_allocated",
            handle=handle,
            requested_bytes=requested_bytes,
            committed_bytes=committed,
        )
        return allocation

    def free_vram(self, handle: int) -> None:
        self._require(DeviceState.READY, DeviceState.LOST)
        allocation = self._allocations.pop(handle, None)
        if allocation is None:
            raise LabError("UNKNOWN_ALLOCATION", f"Allocation handle {handle} is not live")
        self._vram_committed -= allocation.committed_bytes
        self._event("vram_freed", handle=handle, committed_bytes=allocation.committed_bytes)

    def submit_fill(self, size_bytes: int, value: int = 0) -> Fence:
        self._require(DeviceState.READY)
        if size_bytes <= 0:
            raise LabError("INVALID_COMMAND", "Fill size must be positive")
        if not 0 <= value <= 0xFFFFFFFF:
            raise LabError("INVALID_COMMAND", "Fill value must fit in 32 bits")
        if self.faults.consume(Fault.GPU_REMOVED):
            self.state = DeviceState.LOST
            self._event("gpu_lost", reason=Fault.GPU_REMOVED.value)
            raise LabError("GPU_REMOVED", "Injected simulated GPU removal")
        self.faults.raise_if_armed(Fault.DMA_MAP_FAILURE, "Injected DMA mapping failure")

        state = (
            FenceState.PENDING
            if self.faults.consume(Fault.FENCE_TIMEOUT)
            else FenceState.SIGNALED
        )
        fence = Fence(self._next_fence, state, "fill")
        self._next_fence += 1
        self._event(
            "command_submitted",
            sequence=fence.sequence,
            size_bytes=size_bytes,
            value=value,
            fence_state=fence.state.value,
        )
        return fence

    def wait_fence(self, fence: Fence) -> None:
        self._require(DeviceState.READY)
        if fence.classification != SIMULATION_CLASS:
            raise LabError("FOREIGN_FENCE", "Fence did not originate from this simulator")
        if fence.state is FenceState.PENDING:
            raise LabError("FENCE_TIMEOUT", f"Synthetic fence {fence.sequence} did not signal")
        self._event("fence_signaled", sequence=fence.sequence)

    def recover(self) -> None:
        self._require(DeviceState.LOST)
        self._allocations.clear()
        self._vram_committed = 0
        self.driver_version = None
        self.firmware_version = None
        self.state = DeviceState.PROBED
        self._event("device_recovered_to_probed")

    def diagnostics(self) -> dict:
        return {
            "classification": SIMULATION_CLASS,
            "profile": self.profile.name,
            "architecture": self.profile.architecture,
            "vendor_id": f"0x{self.profile.vendor_id:04x}",
            "device_id": (
                None if self.profile.device_id is None else f"0x{self.profile.device_id:04x}"
            ),
            "state": self.state.value,
            "driver_version": self.driver_version,
            "firmware_version": self.firmware_version,
            "vram_total_bytes": self.profile.vram_bytes,
            "vram_committed_bytes": self._vram_committed,
            "live_allocations": len(self._allocations),
            "events": list(self._events),
            "hardware_verified": False,
        }


def load_profile(path: Optional[str] = None) -> GpuProfile:
    profile_path = (
        Path(path)
        if path
        else Path(__file__).resolve().parent / "profiles" / "rtx5050-gb207.json"
    )
    try:
        data = json.loads(profile_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        raise ValueError(f"Cannot load profile {profile_path}: {exc}") from exc
    if not isinstance(data, dict):
        raise ValueError("GPU profile root must be a JSON object")
    return GpuProfile.from_dict(data)
