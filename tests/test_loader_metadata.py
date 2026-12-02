import unittest
import struct
from types import SimpleNamespace
from loader_metadata import pointer_plan
class LoaderMetadataTest(unittest.TestCase):
    def fixture(self,flags=6):
        data=bytearray(512)
        entries=[(5,256),(6,320),(10,24),(1,3),(7,0),(12,400),(0,0)]
        for i,(tag,value) in enumerate(entries):struct.pack_into('<qQ',data,16*i,tag,value)
        def check(off,n,flags=0):
            if off<0 or off+n>len(data):raise ValueError('bad range')
        return SimpleNamespace(phnum=1,phdr_bytes=struct.pack('<IIQQQQQQ',2,flags,0,0,0,112,112,8),
            image=data,base=0x100000,check=check,tag=dict(entries).__getitem__)
    def test_pointer_only(self):
        m=self.fixture()
        self.assertEqual(pointer_plan(m),[(8,5,256,0x100100),(24,6,320,0x100140)])
        self.assertEqual(struct.unpack_from('<Q',m.image,8)[0],256)
    def test_readonly_and_duplicate(self):
        self.assertEqual(pointer_plan(self.fixture(4)),[])
        m=self.fixture();struct.pack_into('<qQ',m.image,32,5,256)
        with self.assertRaises(ValueError):pointer_plan(m)
