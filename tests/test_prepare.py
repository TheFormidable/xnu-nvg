import io
import unittest
from prepare_driver import candidate,payload_offset
class PrepareTests(unittest.TestCase):
    def test_offset(self):
        f=io.BytesIO(b"#!/bin/sh\nskip=4\nexit\n\x28\xb5\x2f\xfdmore")
        self.assertEqual(payload_offset(f),len(b"#!/bin/sh\nskip=4\nexit\n"))
        self.assertEqual(f.read(4),b"\x28\xb5\x2f\xfd")
    def test_invalid_header(self):
        for raw in (b"skip=1\n",b"skip=5\n",b"skip=2\nnot zstd"):
            with self.assertRaises(ValueError):payload_offset(io.BytesIO(raw))
    def test_member_filter(self):
        self.assertIsNotNone(candidate("./libEGL_nvidia.so.620.70.06"))
        for name in ("../liba.so","/liba.so","foo/../../liba.so","installer.sh","liba.so/other"):
            self.assertIsNone(candidate(name))
