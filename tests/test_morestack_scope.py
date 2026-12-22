import unittest
from types import SimpleNamespace as S
from pathlib import Path
from native_bind import reviewed_morestack_zero
from driver_versions import DEFAULT_VERSION
class MorestackTest(unittest.TestCase):
    def test_exact_scope(self):
        m=S(path=Path('libnvidia-gpucomp.so.'+DEFAULT_VERSION),exports={})
        abi=S(wrapped={})
        args=('__morestack',2,0,0,None,None,6,0)
        self.assertTrue(reviewed_morestack_zero(m,[m],abi,True,*args))
        self.assertFalse(reviewed_morestack_zero(m,[m],abi,False,*args))
        self.assertFalse(reviewed_morestack_zero(m,[m,S(exports={'__morestack':[(1,1)]})],abi,True,*args))
        self.assertFalse(reviewed_morestack_zero(m,[m],S(wrapped={('x','v','__morestack'):'f'}),True,*args))
        self.assertFalse(reviewed_morestack_zero(m,[m],abi,True,'__morestack',1,0,0,None,None,6,0))
