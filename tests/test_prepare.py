import io
import shutil
import subprocess
import tarfile
import tempfile
from pathlib import Path
import unittest
from prepare_driver import candidate,payload_offset,extract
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

    @unittest.skipUnless(shutil.which("zstd"),"zstd CLI required")
    def test_real_compressed_archive(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp)
            tar=io.BytesIO()
            data=b"\x7fELF"+bytes(range(256))*64
            with tarfile.open(fileobj=tar,mode="w") as tf:
                entry=tarfile.TarInfo("libEGL_nvidia.so.620.70.06")
                entry.size=len(data)
                tf.addfile(entry,io.BytesIO(data))
                link=tarfile.TarInfo("libEGL_nvidia.so.0")
                link.type=tarfile.SYMTYPE
                link.linkname=entry.name
                tf.addfile(link)
            packed=subprocess.run(["zstd","-q","-c"],input=tar.getvalue(),capture_output=True,check=True).stdout
            archive=root/"driver.run"
            archive.write_bytes(b"#!/bin/sh\nskip=4\nexit\n"+packed)
            dest=root/"out";dest.mkdir()
            self.assertEqual(extract(archive,dest,shutil.which("zstd")),1)
            self.assertEqual((dest/entry.name).read_bytes(),data)
            self.assertTrue((dest/link.name).is_symlink())
            self.assertEqual((dest/link.name).read_bytes(),data)

    def test_data_file_filter(self):
        from prepare_driver import data_candidate
        for name in ("nvoptix.bin","./nvoptix.bin"):
            self.assertEqual(data_candidate(name),Path("nvoptix.bin"))
        for name in ("../nvoptix.bin","/nvoptix.bin","32/nvoptix.bin","x/../nvoptix.bin","nvoptix.bin/x","nvoptix.bin.sig","other.bin","nvidia-installer"):
            self.assertIsNone(data_candidate(name),name)

    @unittest.skipUnless(shutil.which("zstd"),"zstd CLI required")
    def test_data_file_next_to_the_libraries(self):
        # OptiX's denoiser reads its weights from /usr/share/nvidia/nvoptix.bin, which the runtime serves from the
        # driver directory: the file comes out of the archive with the libraries, and nothing else does.
        def pack(root,members):
            tar=io.BytesIO()
            with tarfile.open(fileobj=tar,mode="w") as tf:
                for name,data,link in members:
                    entry=tarfile.TarInfo(name)
                    if link: entry.type=tarfile.SYMTYPE; entry.linkname=link; tf.addfile(entry)
                    else: entry.size=len(data); tf.addfile(entry,io.BytesIO(data))
            packed=subprocess.run(["zstd","-q","-c"],input=tar.getvalue(),capture_output=True,check=True).stdout
            archive=root/"driver.run"; archive.write_bytes(b"#!/bin/sh\nskip=4\nexit\n"+packed)
            return archive
        lib=b"\x7fELF"+bytes(range(256))*8; weights=bytes(reversed(range(256)))*32
        with tempfile.TemporaryDirectory() as tmp:
            root=Path(tmp); dest=root/"out"; dest.mkdir()
            archive=pack(root,[("./libEGL_nvidia.so.620.85.02",lib,None),("./nvoptix.bin",weights,None),
                               ("./32/nvoptix.bin",b"not the top level",None),("./nvidia-installer",b"not a library",None),
                               ("./other.bin",b"not a known data file",None)])
            self.assertEqual(extract(archive,dest,shutil.which("zstd")),2)
            self.assertEqual((dest/"nvoptix.bin").read_bytes(),weights)
            self.assertEqual(sorted(str(p.relative_to(dest)) for p in dest.rglob("*")),["libEGL_nvidia.so.620.85.02","nvoptix.bin"])
        with tempfile.TemporaryDirectory() as tmp:   # a link with that name is not the data file
            root=Path(tmp); dest=root/"out"; dest.mkdir()
            archive=pack(root,[("./libEGL_nvidia.so.620.85.02",lib,None),("./nvoptix.bin",b"","libEGL_nvidia.so.620.85.02")])
            self.assertEqual(extract(archive,dest,shutil.which("zstd")),1)
            self.assertFalse((dest/"nvoptix.bin").exists() or (dest/"nvoptix.bin").is_symlink())

