"""Run only in a standalone disposable Python worker."""
import ctypes as C
import os,signal,sys
from pathlib import Path
from abi_support import ABI,BASE
root=Path(__file__).resolve().parent
lib=root/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
host=C.CDLL(None)
normal=ABI(lib,guest_fd=True);worker=ABI(lib,guest_fd=True,isolated_worker=True)
for provider,name in [('libpthread.so.0','waitpid'),('libpthread.so.0','wait'),('libc.so.6','wait4')]:
    assert not normal.resolve(name,provider,BASE,host)[0]
    assert worker.resolve(name,provider,BASE,host)[0]
waitpid=worker.lib.nvg_worker_waitpid;waitpid.argtypes=[C.c_int,C.POINTER(C.c_int),C.c_int];waitpid.restype=C.c_int
wait4=worker.lib.nvg_worker_wait4;wait4.argtypes=waitpid.argtypes+[C.c_void_p];wait4.restype=C.c_int
wait=worker.lib.nvg_worker_wait;wait.argtypes=[C.POINTER(C.c_int)];wait.restype=C.c_int
err=worker.lib.nvg_errno_location;err.restype=C.POINTER(C.c_int)
st=C.c_int(123)
assert waitpid(-1,C.byref(st),4)==-1 and err().contents.value==95 and st.value==123
r,w=os.pipe()
pid=os.fork()
if pid==0:
    os.close(w);os.read(r,1);os._exit(37)
os.close(r)
assert waitpid(pid,C.byref(st),1)==0 and st.value==123
os.write(w,b'x');os.close(w)
usage=(C.c_int64*20)();usage[0]=111;usage[19]=222
assert wait4(pid,C.byref(st),0,C.byref(usage,8))==pid and st.value==37<<8
assert usage[0]==111 and usage[19]==222 and usage[5]>=0
pid=os.fork()
if pid==0:
    signal.signal(signal.SIGUSR1,signal.SIG_DFL);os.kill(os.getpid(),signal.SIGUSR1);os._exit(99)
assert wait(C.byref(st))==pid and st.value==10
assert waitpid(-1,C.byref(st),1)==-1 and err().contents.value==10
print('WORKER_WAIT_FIXTURE PASS: nohang, exit, signal translation, rusage bounds and ECHILD')
