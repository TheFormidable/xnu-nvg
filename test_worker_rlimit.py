#!/usr/bin/env python3
"""Disposable process test for worker-only Linux resource-limit translation."""
import ctypes as C
from pathlib import Path
import sys
from abi_support import ABI,BASE
root=Path(__file__).resolve().parent
lib=root/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
host=C.CDLL(None)
normal=ABI(lib,guest_fd=True)
assert normal.resolve('setrlimit','libc.so.6',BASE,host)[0] is None
worker=ABI(lib,guest_fd=True,isolated_worker=True)
assert worker.resolve('setrlimit','libc.so.6',BASE,host)[0]
class Limit(C.Structure):_fields_=[('cur',C.c_uint64),('max',C.c_uint64)]
get=worker.lib.nvg_getrlimit;get.argtypes=[C.c_int,C.POINTER(Limit)];get.restype=C.c_int
setlim=worker.lib.nvg_worker_setrlimit;setlim.argtypes=get.argtypes;setlim.restype=C.c_int
err=worker.lib.nvg_errno_location;err.restype=C.POINTER(C.c_int)
old=Limit();assert get(7,C.byref(old))==0
assert old.cur>=16
lower=Limit(min(old.cur,256),old.max)
assert setlim(7,C.byref(lower))==0
actual=Limit();assert get(7,C.byref(actual))==0 and actual.cur==lower.cur and actual.max==old.max
assert setlim(7,C.byref(old))==0
bad=Limit(old.cur,old.max-1 if old.max else 1)
assert setlim(7,C.byref(bad))==-1 and err().contents.value==95
assert setlim(99,C.byref(old))==-1 and err().contents.value==95
assert setlim(7,None)==-1 and err().contents.value==14
print('WORKER_RLIMIT_FIXTURE PASS: soft limit, restore, hard limit refusal and isolated resolution')
