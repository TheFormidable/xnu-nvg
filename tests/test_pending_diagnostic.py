import ctypes as C
import pathlib
import subprocess
import sys
import unittest
from pending_diagnostic import classify,CORE,COMP,BASE
def item(name,provider,version,kind=7,binding=1,typ=2):
    return dict(symbol=name,provider=provider,version=version,type=kind,binding=binding,symbol_type=typ,defined=False)
class PendingDiagnosticTest(unittest.TestCase):
    def test_exact_policy(self):
        p=item('backtrace','libc.so.6',BASE)
        self.assertEqual(classify(CORE,p,0),'fail_stop')
        for module,row,add in [(COMP,p,0),(CORE,dict(p,type=6),0),(CORE,p,1),(CORE,dict(p,defined=True),0),(CORE,dict(p,version='GLIBC_9.99'),0)]:
            with self.assertRaises(ValueError):classify(module,row,add)
        weak=item('__morestack',None,None,6,2,0)
        self.assertEqual(classify(COMP,weak,0),'undefined_weak_zero')
        with self.assertRaises(ValueError):classify(COMP,dict(weak,binding=1),0)
    def test_native_fail_stop(self):
        suffix='dylib' if sys.platform=='darwin' else 'so'
        path=pathlib.Path('build/libnvg_abi.'+suffix).resolve()
        if not path.exists():self.skipTest('build ABI runtime first')
        for name in ('backtrace','gnu_get_libc_version','lockf','sched_getaffinity','execv','execve','fork','mallinfo'):
            proc=subprocess.run([sys.executable,'-c','import ctypes,sys; getattr(ctypes.CDLL(sys.argv[1]),"nvg_pending_guard_"+sys.argv[2])()',str(path),name],capture_output=True,text=True,timeout=10)
            self.assertEqual(proc.returncode,86)
            self.assertEqual(proc.stderr,'NVG_PENDING_CALL symbol='+name+'\n')
