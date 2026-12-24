#!/usr/bin/env python3
"""Does the GPU write into RAM it no longer owns? (23-dic: a shared-cache page went bad in RAM.)

A victim pins memory with CUDA and keeps the GPU writing 0xA5 into it, and is SIGKILLed at a random moment (while
registering or while copying). Right after, this process takes that much RAM, fills it with 0x5C and keeps checking
it: a byte that changes was written by somebody else. Touches no driver code.

NOT to be run on the Mac (24-dic): the second reading ("Comprobar si el driver daña la RAM") judged it unsafe there,
and a PASS would not clear the driver.

  python3 tools/ramguard/ramguard.py --selftest      # no GPU: the check must catch a byte changed on purpose
"""
import argparse, ctypes, mmap, os, random, signal, sys, time

GUARD, DEVICE, CHUNK = 0x5C, 0xA5, 1 << 20


def block(size, value):
    m = mmap.mmap(-1, size, flags=mmap.MAP_PRIVATE | mmap.MAP_ANON)
    fill = bytes([value]) * CHUNK
    for off in range(0, size, CHUNK):
        m[off:off + CHUNK] = fill[:size - off]
    return m


def check(m):
    """(offset, byte found, bad bytes in that MiB) of the first MiB that changed, or None."""
    want = bytes([GUARD]) * CHUNK
    for off in range(0, len(m), CHUNK):
        got = m[off:off + CHUNK]
        if got != want[:len(got)]:
            i = next(i for i, b in enumerate(got) if b != GUARD)
            return off + i, got[i], sum(b != GUARD for b in got)
    return None


def cuda(lib, name, *args):
    r = getattr(lib, name)(*args)
    if r:
        raise SystemExit(f"victim: {name} = {r}")


def victim(path, size, use_gpu):
    buf = mmap.mmap(-1, size, flags=mmap.MAP_PRIVATE | mmap.MAP_ANON)
    host = ctypes.addressof(ctypes.c_char.from_buffer(buf))
    if not use_gpu:
        while True:
            buf[random.randrange(size)] = DEVICE
    c = ctypes.CDLL(path)
    u64, sz, p = ctypes.c_uint64, ctypes.c_size_t, ctypes.c_void_p
    dev, ctx, d = ctypes.c_int(), p(), u64()
    step = min(256 * CHUNK, size)
    cuda(c, "cuInit", 0)
    cuda(c, "cuDeviceGet", ctypes.byref(dev), 0)
    cuda(c, "cuCtxCreate_v2", ctypes.byref(ctx), 0, dev)
    cuda(c, "cuMemAlloc_v2", ctypes.byref(d), sz(step))
    cuda(c, "cuMemsetD8_v2", d, ctypes.c_ubyte(DEVICE), sz(step))
    cuda(c, "cuMemHostRegister_v2", p(host), sz(size), 0)
    print("victim: registered, copying", flush=True)
    while True:
        for off in range(0, size - step + 1, step):
            cuda(c, "cuMemcpyDtoHAsync_v2", p(host + off), d, sz(step), None)
        cuda(c, "cuCtxSynchronize")


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--gib", type=float, default=4)
    a.add_argument("--rounds", type=int, default=40)
    a.add_argument("--keep", type=int, default=2)
    a.add_argument("--max-delay", type=float, default=20, help="seconds before the kill, at most")
    a.add_argument("--lib", default=os.environ.get("LIBCUDA", os.path.expanduser("~/xnu-nvg-motores/xnu-nvg/build/libcuda.dylib")))
    a.add_argument("--no-gpu", action="store_true", help="victim writes with the CPU (tests the script itself)")
    a.add_argument("--selftest", action="store_true")
    o = a.parse_args()
    if o.selftest:
        m = block(3 * CHUNK + 4096, GUARD)
        assert check(m) is None
        m[2 * CHUNK + 7] = DEVICE
        assert check(m) == (2 * CHUNK + 7, DEVICE, 1)
        print("ramguard selftest: PASS")
        return 0
    if not o.no_gpu and not os.path.exists(o.lib):
        print(f"no libcuda at {o.lib}: pass --lib", file=sys.stderr)
        return 2
    size, held = int(o.gib * (1 << 30)) // CHUNK * CHUNK, []
    for n in range(1, o.rounds + 1):
        delay = random.uniform(0.2, o.max_delay)
        pid = os.fork()
        if pid == 0:
            try:
                victim(o.lib, size, not o.no_gpu)
            finally:
                os._exit(3)
        time.sleep(delay)
        done, status = os.waitpid(pid, os.WNOHANG)
        if done:
            print(f"round {n}: the victim ended by itself (status {status}); nothing was tested", file=sys.stderr)
            return 2
        os.kill(pid, signal.SIGKILL)
        os.waitpid(pid, 0)
        held.append(block(size, GUARD))
        held = held[-o.keep:]
        time.sleep(2)
        for k, m in enumerate(held):
            bad = check(m)
            if bad:
                print(f"round {n}: FAIL, guard block {k} changed at byte {bad[0]:#x}: {bad[1]:#04x}, {bad[2]} in that MiB")
                return 1
        print(f"round {n}/{o.rounds}: killed after {delay:.1f} s, guard intact", flush=True)
    print("ramguard: PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
