# lldb script (diagnostic only, no memory writes): when libcuda issues UVM_REGISTER_GPU, find libcuda's base from the
# frame-pointer chain (its ioctl helper returns to base+0x18a4c15) and log the return values of cuInit's steps.
import lldb
HELPER_RETS = (0x4e4144, 0x18a4c15)  # UVM_REGISTER_GPU's and UVM_UNREGISTER_GPU's ioctl return sites
SITES = {0x3886fe: "cuInit<-0x387b10", 0x38960d: "0x3b2370", 0x389715: "0x504c60", 0x1d1fb2: "0x1d0149",
         0x1d204c: "0x1d015d", 0x504c8e: "handle_alloc", 0x504cc1: "rm[0x5d8]", 0x504cf3: "rm[0x4d0]",
         0x3b2442: "0x391f80", 0x3b245d: "0x3b2120",
         0x38981d: "0x47cde0(0x6057100)", 0x389896: "0x4ac290", 0x3898b5: "oom_path", 0x389945: "0x47cde0(+0x58)",
         0x389a2f: "0x2d9a80", 0x38870f: "fail_A(r15)", 0x388909: "fail_B(r15)", 0x389457: "fail_C(r15)", 0x389733: "dev_skip", 0x38970d: "dev_init",
         0x187a3bd: "ctx:0x2d4870", 0x187a546: "ctx:0x2e8a40", 0x187a5f6: "ctx:0x5282e0", 0x4fac7c: "eventfd#1", 0x502bac: "eventfd#2",
         0x1cfe40: "eventfd@plt", 0x1879bd1: "condattr_init", 0x1879bdf: "condattr_setpshared", 0x1879bef: "cond_init",
         0x49e71a: "0x49e6d0:ev1", 0x49e776: "0x49e6d0:ev2", 0x49e795: "0x49e6d0:0x3b46b0", 0x1cfb90: "timerfd_create@plt"}
REG = {0x38870f: "r15", 0x388909: "r15", 0x389457: "r15"}
state = {"base": None}
def on_site(frame, bp_loc, d):
    pc = frame.GetPC(); off = pc - state["base"]
    reg = REG.get(off, "rax")
    v = frame.FindRegister(reg).GetValueAsUnsigned()
    print("NVG_LLDB site=0x%x %s %s=0x%x" % (off, SITES.get(off, "?"), reg, v))
    return False
def arm(proc):
    print("NVG_LLDB libcuda base=0x%x" % state["base"])
    t = proc.GetTarget()
    for off in list(EXPORTS) + list(INTERNAL):
        bp = t.BreakpointCreateByAddress(state["base"] + off)
        bp.SetScriptCallbackFunction("cuinit_rets.on_export")
    for off in SITES:
        bp = t.BreakpointCreateByAddress(state["base"] + off)
        bp.SetScriptCallbackFunction("cuinit_rets.on_site")
def on_image(frame, bp_loc, d):
    # nvg_link_image(id, base, span, phdr, phnum): libcuda is the image whose bytes hold "cuda-uvmfd" at 0x5966268
    if state["base"] is not None: return False
    proc = frame.GetThread().GetProcess(); err = lldb.SBError()
    b = frame.FindRegister("rsi").GetValueAsUnsigned(); span = frame.FindRegister("rdx").GetValueAsUnsigned()
    if span > 0x5966272:
        m = proc.ReadMemory(b + 0x5966268, 10, err)
        if err.Success() and m == b"cuda-uvmfd":
            state["base"] = b; arm(proc)
    return False
def on_bt(frame, bp_loc, d):
    if state["base"] is not None: return False
    proc = frame.GetThread().GetProcess(); err = lldb.SBError()
    fp = frame.FindRegister("rbp").GetValueAsUnsigned()
    for _ in range(16):
        ret = proc.ReadPointerFromMemory(fp + 8, err)
        if not err.Success(): break
        hit = [ret - h for h in HELPER_RETS if ret > h and (ret - h) & 0xfff == 0]
        if hit:
            state["base"] = hit[0]; break
        nxt = proc.ReadPointerFromMemory(fp, err)
        if not err.Success() or nxt <= fp: break
        fp = nxt
    if state["base"] is None:
        print("NVG_LLDB base not found"); return False
    print("NVG_LLDB libcuda base=0x%x" % state["base"])
    t = proc.GetTarget()
    for off in EXPORTS:
        bp = t.BreakpointCreateByAddress(state["base"] + off)
        bp.SetScriptCallbackFunction("cuinit_rets.on_export")
    for off in SITES:
        bp = t.BreakpointCreateByAddress(state["base"] + off)
        bp.SetScriptCallbackFunction("cuinit_rets.on_site")
    return False
import os
EXPORTS = {}
_ef = os.path.join(os.path.dirname(os.path.abspath(__file__)), "libcuda_exports.txt")
if os.environ.get("NVG_LLDB_CU_EXPORTS") == "1" and os.path.exists(_ef):
    for line in open(_ef):
        a, n = line.split(); EXPORTS[int(a, 16)] = n
INTERNAL = {0x388620: "cuInit_internal"}
def table_entries(proc, ptr):
    # an export table: u64 byte size, then function pointers; arm entry breakpoints on those inside libcuda
    err = lldb.SBError(); size = proc.ReadUnsignedFromMemory(ptr, 8, err)
    if not err.Success() or size < 16 or size > 0x1000: return
    base = state["base"]
    for i in range(1, size // 8):
        f = proc.ReadPointerFromMemory(ptr + 8 * i, err)
        if not err.Success(): break
        if base <= f < base + 0x7000000 and (f - base) not in EXPORTS and (f - base) not in state.setdefault("named", {}):
            state["named"][f - base] = "tbl%x[%d]@0x%x" % (ptr & 0xffff, i, f - base)
            bp = proc.GetTarget().BreakpointCreateByAddress(f)
            bp.SetScriptCallbackFunction("cuinit_rets.on_export")
def on_ret(frame, bp_loc, d):
    rax = frame.FindRegister("rax").GetValueAsUnsigned() & 0xffffffff
    proc = frame.GetThread().GetProcess(); t = proc.GetTarget()
    bid = bp_loc.GetBreakpoint().GetID()
    name, arg = state.get("ret_names", {}).get(bid, ("?", 0))
    print("NVG_LLDB ret %s -> %d" % (name, rax))
    if name == "cuGetExportTable" and rax == 0:
        err = lldb.SBError(); tp = proc.ReadPointerFromMemory(arg, err)
        if err.Success(): table_entries(proc, tp)
    t.BreakpointDelete(bid)
    return False
HUNT_CODE = int(os.environ.get("NVG_LLDB_HUNT_CODE", "0x130"), 16)
def on_hunt(frame, bp_loc, d):
    rax = frame.FindRegister("rax").GetValueAsUnsigned() & 0xffffffff
    if rax == HUNT_CODE:
        print("NVG_LLDB hunt 0x%x after call (eax=0x%x)" % (frame.GetPC() - state["base"], rax))
    return False
def arm_hunt(proc):
    f = os.environ.get("NVG_LLDB_HUNT")
    if not f or state.get("hunted"): return
    state["hunted"] = True; n = 0
    for line in open(f):
        bp = proc.GetTarget().BreakpointCreateByAddress(state["base"] + int(line, 16))
        bp.SetScriptCallbackFunction("cuinit_rets.on_hunt"); n += 1
    print("NVG_LLDB hunt armed %d" % n)
def on_export(frame, bp_loc, d):
    off = frame.GetPC() - state["base"]; name = EXPORTS.get(off) or INTERNAL.get(off) or state.get("named", {}).get(off, "?")
    proc = frame.GetThread().GetProcess(); err = lldb.SBError()
    ret = proc.ReadPointerFromMemory(frame.FindRegister("rsp").GetValueAsUnsigned(), err)
    if name.endswith("@0x%x" % int(os.environ.get("NVG_LLDB_HUNT_AT", "0x297130"), 16)): arm_hunt(frame.GetThread().GetProcess())
    print("NVG_LLDB call %s rdi=0x%x rsi=0x%x" % (name, frame.FindRegister("rdi").GetValueAsUnsigned(), frame.FindRegister("rsi").GetValueAsUnsigned()))
    if err.Success():
        bp = proc.GetTarget().BreakpointCreateByAddress(ret)
        bp.SetThreadID(frame.GetThread().GetThreadID())
        state.setdefault("ret_names", {})[bp.GetID()] = (name, frame.FindRegister("rdi").GetValueAsUnsigned())
        bp.SetScriptCallbackFunction("cuinit_rets.on_ret")
    return False
def __lldb_init_module(debugger, d):
    t = debugger.GetSelectedTarget()
    bi = t.BreakpointCreateByName("nvg_link_image")
    bi.SetScriptCallbackFunction("cuinit_rets.on_image")
    bp = t.BreakpointCreateByName("uvm_backtrace")
    bp.SetScriptCallbackFunction("cuinit_rets.on_bt")
    print("NVG_LLDB armed locations=%d" % bp.GetNumLocations())
