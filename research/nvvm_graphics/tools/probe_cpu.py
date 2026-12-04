#!/usr/bin/env python3
"""CPU-only probe of the 620.70.06 graphics compiler entry points (Linux x86-64 host).

Loads libnvidia-glvkspirv and libnvidia-gpucomp unmodified with ctypes and calls only
side-effect-free entry points: the GLV name lookup, GLVGetUUID, GLVCheckNVVMSupported
and nvGetCompilerInterface for every known tag (right and wrong version keys).
No GPU, RM, device file or ICD is touched. Never run against patched libraries.

usage: probe_cpu.py <dir with the 620.70.06 libraries>
"""
import ctypes, sys, json
from pathlib import Path

GLV_NAMES = [
    "GLVCheckNVVMSupported", "GLVLowerToNVVMIR", "GLVFinalizeNVVMIR", "GLVCompileNVVMIRToUCode",
    "GLVCompileNVVMBitcodeToUCode", "GLVCompileFinalNVVMIRToUCode", "GLVDestroyBindingMaps",
    "GLVDestroyLLVMModule", "GLVDestroyLoweredOutput", "GLVDestroyDispatcher", "GLVCompilerTerminate",
    "GLVExportCurrentBitcode", "GLVDestroyExportedBitcode", "GLVSerializeModule",
    "GLVDestroySerializedModule", "GLVSerializeGLVC", "GLVDeserializeGLVC", "GLVGetUUID",
    "GLVCreateMemoryPool", "GLVDestroyMemoryPool", "GLVCreateCompilerInstance",
    "GLVDestroyCompilerInstance", "GLVCreateGLVCompilerInstance", "GLVDestroyGLVCompilerInstance",
    "GLVStartMultithreaded", "GLVStopMultithreaded", "GLVGetMessages", "GLVGetCompilerMessages",
]
# tag -> 128-bit version key, decoded statically from nvGetCompilerInterface.
TAGS = {
    "NVVMCOMP": (0xebebd8da95f2c2c8, 0x700e176c97b7652a),
    "GLSPIRVC": (1, 1),
    "LLVMAPIS": (0, 0),
    "OCGASMCL": (0x0a176356e79adb75, 0xabb785a8dec55990),
    "NGPUCNTL": (0xc452d5c5727a170e, 0x1849001b5f2e9ccf),
    "LIBNVVMC": (0, 0),
    "HOSTTILE": (0, 0),
    "IFINALIZ": (0, 0),
}

class DlInfo(ctypes.Structure):
    _fields_ = [("fname", ctypes.c_char_p), ("fbase", ctypes.c_void_p),
                ("sname", ctypes.c_char_p), ("saddr", ctypes.c_void_p)]

def base_of(fn):
    info = DlInfo()
    ctypes.CDLL(None).dladdr(ctypes.cast(fn, ctypes.c_void_p), ctypes.byref(info))
    return info.fbase

def main():
    d = Path(sys.argv[1])
    out = {}
    glv = ctypes.CDLL(str(d / "libnvidia-glvkspirv.so.620.70.06"))
    look = glv.__nvvm_p9Q27wN5qg
    look.restype, look.argtypes = ctypes.c_void_p, [ctypes.c_char_p]
    gb = base_of(look)
    out["glv_lookup"] = {n: (hex(look(n.encode()) - gb) if look(n.encode()) else None) for n in GLV_NAMES}
    buf = ctypes.create_string_buffer(16)
    ctypes.CFUNCTYPE(None, ctypes.c_void_p)(look(b"GLVGetUUID"))(buf)
    out["GLVGetUUID"] = buf.raw.hex()
    out["GLVCheckNVVMSupported"] = ctypes.CFUNCTYPE(ctypes.c_int)(look(b"GLVCheckNVVMSupported"))()

    gc = ctypes.CDLL(str(d / "libnvidia-gpucomp.so.620.70.06"))
    f = gc.nvGetCompilerInterface
    f.restype = ctypes.c_int
    f.argtypes = [ctypes.c_uint64, ctypes.POINTER(ctypes.c_uint64 * 2), ctypes.POINTER(ctypes.c_void_p)]
    b = base_of(f)
    out["gpucomp_interfaces"] = {}
    for tag, (v0, v1) in TAGS.items():
        t = int.from_bytes(tag.encode(), "big")
        if tag == "IFINALIZ":  # skipped: its getter runs an initializer we have not audited yet
            continue
        p = ctypes.c_void_p()
        rc = f(t, ctypes.byref((ctypes.c_uint64 * 2)(v0, v1)), ctypes.byref(p))
        rc_bad = f(t, ctypes.byref((ctypes.c_uint64 * 2)(v0 ^ 1, v1)), ctypes.byref(ctypes.c_void_p()))
        out["gpucomp_interfaces"][tag] = {"rc": rc, "offset": hex(p.value - b) if p.value else None,
                                          "rc_wrong_version": rc_bad}
    json.dump(out, sys.stdout, indent=1)
    print()

if __name__ == "__main__":
    main()
