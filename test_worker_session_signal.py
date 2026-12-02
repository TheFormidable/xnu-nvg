"""Run as a disposable worker; no embedding process mutations."""
import ctypes as C
import os,sys,signal
from pathlib import Path
from abi_support import ABI,BASE
lib=Path(__file__).resolve().parent/'build'/('libnvg_abi.dylib' if sys.platform=='darwin' else 'libnvg_abi.so')
host=C.CDLL(None);normal=ABI(lib,guest_fd=True);worker=ABI(lib,guest_fd=True,isolated_worker=True)
for provider,name in [('libc.so.6','alarm'),('libpthread.so.0','raise'),('libc.so.6','setsid')]:
    assert not normal.resolve(name,provider,BASE,host)[0] and worker.resolve(name,provider,BASE,host)[0]
alarm=worker.lib.nvg_worker_alarm;alarm.argtypes=[C.c_uint];alarm.restype=C.c_uint
assert alarm(10)==0 and 0<alarm(0)<=10
raise_signal=worker.lib.nvg_worker_raise;raise_signal.argtypes=[C.c_int];raise_signal.restype=C.c_int
assert raise_signal(999)==-1
pid=os.fork()
if pid==0:
    signal.signal(signal.SIGUSR1,signal.SIG_DFL)
    raise_signal(10);os._exit(99)
_,status=os.waitpid(pid,0);assert os.WIFSIGNALED(status) and os.WTERMSIG(status)==signal.SIGUSR1
pid=os.fork()
if pid==0:
    sid=worker.lib.nvg_worker_setsid()
    os._exit(0 if sid==os.getpid() else 1)
_,status=os.waitpid(pid,0);assert status==0
print('WORKER_SESSION_SIGNAL_FIXTURE PASS: alarm, signal translation and isolated setsid')
