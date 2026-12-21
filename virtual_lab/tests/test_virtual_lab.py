from __future__ import annotations

import unittest

from driver_versions import DEFAULT_VERSION
from virtual_lab import (
    DeviceState,
    Fault,
    LabError,
    Residency,
    VirtualGpu,
    VirtualUVM,
    load_profile,
    run_all,
    run_fault_matrix,
    run_smoke,
)


class VirtualLabTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls) -> None:
        cls.profile = load_profile()

    def ready_gpu(self) -> VirtualGpu:
        gpu = VirtualGpu(self.profile)
        gpu.probe(self.profile.vendor_id)
        gpu.initialize_rm()
        gpu.boot_gsp(self.profile.reference_driver_version)
        gpu.start()
        return gpu

    def test_profile_tracks_selected_driver_build_target(self) -> None:
        self.assertEqual(self.profile.reference_driver_version, DEFAULT_VERSION)
        self.assertEqual(DEFAULT_VERSION, "620.85.02")

    def test_profile_does_not_guess_device_id_or_bar_sizes(self) -> None:
        self.assertEqual(self.profile.vendor_id, 0x10DE)
        self.assertIsNone(self.profile.device_id)
        self.assertIsNone(self.profile.bar_sizes[0])
        self.assertIsNone(self.profile.bar_sizes[1])
        self.assertEqual(self.profile.vram_bytes, 8 * 1024**3)

    def test_happy_path_and_explicit_simulation_provenance(self) -> None:
        gpu = self.ready_gpu()
        allocation = gpu.allocate_vram(1)
        self.assertEqual(allocation.committed_bytes, self.profile.memory_alignment_bytes)
        fence = gpu.submit_fill(4096, 0x12345678)
        gpu.wait_fence(fence)
        gpu.free_vram(allocation.handle)
        report = gpu.diagnostics()
        self.assertEqual(report["classification"], "SIMULATED")
        self.assertFalse(report["hardware_verified"])
        self.assertEqual(report["vram_committed_bytes"], 0)
        self.assertEqual(report["state"], DeviceState.READY.value)

    def test_lifecycle_rejects_out_of_order_operations(self) -> None:
        gpu = VirtualGpu(self.profile)
        with self.assertRaises(LabError) as caught:
            gpu.start()
        self.assertEqual(caught.exception.code, "INVALID_STATE")

    def test_wrong_vendor_is_rejected(self) -> None:
        gpu = VirtualGpu(self.profile)
        with self.assertRaises(LabError) as caught:
            gpu.probe(0x1234)
        self.assertEqual(caught.exception.code, "VENDOR_MISMATCH")

    def test_firmware_must_match_rm_version(self) -> None:
        gpu = VirtualGpu(self.profile)
        gpu.probe(self.profile.vendor_id)
        gpu.initialize_rm("620.70.06")
        with self.assertRaises(LabError) as caught:
            gpu.boot_gsp("620.85.02")
        self.assertEqual(caught.exception.code, "FIRMWARE_VERSION_MISMATCH")

    def test_invalid_bar_descriptor_is_rejected(self) -> None:
        gpu = VirtualGpu(self.profile)
        with self.assertRaises(LabError) as caught:
            gpu.probe(self.profile.vendor_id, bars={0: 0})
        self.assertEqual(caught.exception.code, "INVALID_BAR")

    def test_vram_budget_and_free(self) -> None:
        gpu = self.ready_gpu()
        allocation = gpu.allocate_vram(self.profile.vram_bytes)
        with self.assertRaises(LabError) as caught:
            gpu.allocate_vram(4096)
        self.assertEqual(caught.exception.code, "VRAM_EXHAUSTED")
        gpu.free_vram(allocation.handle)
        self.assertEqual(gpu.diagnostics()["vram_committed_bytes"], 0)

    def test_double_free_is_rejected(self) -> None:
        gpu = self.ready_gpu()
        allocation = gpu.allocate_vram(4096)
        gpu.free_vram(allocation.handle)
        with self.assertRaises(LabError) as caught:
            gpu.free_vram(allocation.handle)
        self.assertEqual(caught.exception.code, "UNKNOWN_ALLOCATION")

    def test_fault_injection_for_rm_and_dma(self) -> None:
        gpu = VirtualGpu(self.profile)
        gpu.probe(self.profile.vendor_id)
        gpu.faults.arm(Fault.RM_INIT_FAILURE)
        with self.assertRaises(LabError) as caught:
            gpu.initialize_rm()
        self.assertEqual(caught.exception.code, "RM_INIT_FAILURE")

        gpu = self.ready_gpu()
        gpu.faults.arm(Fault.DMA_MAP_FAILURE)
        with self.assertRaises(LabError) as caught:
            gpu.submit_fill(4096)
        self.assertEqual(caught.exception.code, "DMA_MAP_FAILURE")

    def test_fence_timeout_is_not_reported_as_success(self) -> None:
        gpu = self.ready_gpu()
        gpu.faults.arm(Fault.FENCE_TIMEOUT)
        fence = gpu.submit_fill(4096)
        with self.assertRaises(LabError) as caught:
            gpu.wait_fence(fence)
        self.assertEqual(caught.exception.code, "FENCE_TIMEOUT")

    def test_gpu_removed_can_be_recovered_to_probed_state(self) -> None:
        gpu = self.ready_gpu()
        allocation = gpu.allocate_vram(4096)
        gpu.faults.arm(Fault.GPU_REMOVED)
        with self.assertRaises(LabError) as caught:
            gpu.submit_fill(4096)
        self.assertEqual(caught.exception.code, "GPU_REMOVED")
        self.assertEqual(gpu.state, DeviceState.LOST)
        gpu.recover()
        self.assertEqual(gpu.state, DeviceState.PROBED)
        self.assertEqual(gpu.diagnostics()["vram_committed_bytes"], 0)
        with self.assertRaises(LabError):
            gpu.free_vram(allocation.handle)


    def test_uvm_maps_migrates_and_unmaps_managed_ranges(self) -> None:
        uvm = VirtualUVM(self.profile)
        start = 0x100000000
        region = uvm.map_managed(start, 2 * self.profile.memory_alignment_bytes)
        self.assertEqual(region.residency, Residency.SYSTEM)
        migrated = uvm.migrate(region.handle, Residency.VRAM)
        self.assertEqual(migrated.residency, Residency.VRAM)
        self.assertEqual(migrated.generation, 1)
        uvm.unmap(region.handle)
        self.assertEqual(uvm.diagnostics()["mapped_regions"], 0)

    def test_uvm_rejects_unaligned_and_overlapping_ranges(self) -> None:
        uvm = VirtualUVM(self.profile)
        alignment = self.profile.memory_alignment_bytes
        with self.assertRaises(LabError) as caught:
            uvm.map_managed(0x100000001, alignment)
        self.assertEqual(caught.exception.code, "UVM_ALIGNMENT")
        uvm.map_managed(0x100000000, 2 * alignment)
        with self.assertRaises(LabError) as caught:
            uvm.map_managed(0x100000000 + alignment, alignment)
        self.assertEqual(caught.exception.code, "UVM_OVERLAP")

    def test_uvm_map_and_migration_faults_are_reported(self) -> None:
        uvm = VirtualUVM(self.profile)
        uvm.faults.arm(Fault.UVM_MAP_FAILURE)
        with self.assertRaises(LabError) as caught:
            uvm.map_managed(0x100000000, self.profile.memory_alignment_bytes)
        self.assertEqual(caught.exception.code, "UVM_MAP_FAILURE")
        region = uvm.map_managed(0x100000000, self.profile.memory_alignment_bytes)
        uvm.faults.arm(Fault.UVM_MIGRATION_FAILURE)
        with self.assertRaises(LabError) as caught:
            uvm.migrate(region.handle, Residency.VRAM)
        self.assertEqual(caught.exception.code, "UVM_MIGRATION_FAILURE")

    def test_smoke_scenario(self) -> None:
        result = run_smoke(self.profile)
        self.assertEqual(result["result"], "PASS")
        self.assertEqual(result["classification"], "SIMULATED")

    def test_fault_matrix_covers_all_expected_paths(self) -> None:
        result = run_fault_matrix(self.profile)
        self.assertEqual(result["result"], "PASS")
        self.assertEqual(len(result["cases"]), 10)
        self.assertTrue(all(case["result"] == "PASS" for case in result["cases"]))

    def test_all_report_never_claims_hardware_verification(self) -> None:
        result = run_all(self.profile)
        self.assertEqual(result["result"], "PASS")
        self.assertFalse(result["hardware_verified"])
        self.assertEqual(result["classification"], "SIMULATED")


if __name__ == "__main__":
    unittest.main()
