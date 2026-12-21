from __future__ import annotations
import hashlib, json, sys, tempfile, unittest
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(ROOT))
sys.path.insert(0,str(ROOT/"kernel"/"k1"))
from driver_versions import DEFAULT_VERSION,get_driver_info
from gen_firmware_profile import FirmwareProfileError,load_firmware_profile,render_header

class DriverVersionTests(unittest.TestCase):
    def test_default_is_620_85_02(self): self.assertEqual(DEFAULT_VERSION,"620.85.02")
    def test_pinned_runfile_hash(self):
        self.assertEqual(get_driver_info("620.85.02")["archive_sha256"],"7e4d8a1e690ca3d4b9bd5650d19450b864ef970eb4d0a8b3a74dfcb84395e534")
    def test_unknown_version_rejected(self):
        with self.assertRaises(ValueError): get_driver_info("620.99.99")

class FirmwareProfileTests(unittest.TestCase):
    def make_fixture(self,root,version="620.85.02"):
        root.mkdir(parents=True)
        files={"gsp_ga10x.bin":b"fake GSP","ucodes_ga10x.bin":b"fake ucode"}
        records={}
        for name,data in files.items():
            (root/name).write_bytes(data)
            records[name]={"size":len(data),"sha256":hashlib.sha256(data).hexdigest(),"sha1":hashlib.sha1(data).hexdigest()}
        manifest={"schema":1,"driver_version":version,"archive_sha256":get_driver_info(version)["archive_sha256"],"files":records}
        (root/"manifest.json").write_text(json.dumps(manifest))
        return root
    def test_without_manifest_pinned_release_checks_contents(self):
        with tempfile.TemporaryDirectory() as d:
            root=Path(d)/"fw"; root.mkdir()
            (root/"gsp_ga10x.bin").write_bytes(b"not the real GSP"); (root/"ucodes_ga10x.bin").write_bytes(b"x")
            with self.assertRaises(FirmwareProfileError): load_firmware_profile(root,"620.70.06")
    def test_without_manifest_unpinned_release_refused(self):
        with tempfile.TemporaryDirectory() as d:
            root=self.make_fixture(Path(d)/"fw"); (root/"manifest.json").unlink()
            with self.assertRaises(FirmwareProfileError): load_firmware_profile(root,"620.85.02")
    def test_valid_profile_generates_header(self):
        with tempfile.TemporaryDirectory() as d:
            rows=load_firmware_profile(self.make_fixture(Path(d)/"fw"),"620.85.02")
            self.assertIn("#define NVXNU_FW_FILE_COUNT 2u",render_header("620.85.02",rows))
    def test_rejects_wrong_version(self):
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(FirmwareProfileError):
                load_firmware_profile(self.make_fixture(Path(d)/"fw","620.70.06"),"620.85.02")
    def test_rejects_tampered_file(self):
        with tempfile.TemporaryDirectory() as d:
            root=self.make_fixture(Path(d)/"fw"); (root/"gsp_ga10x.bin").write_bytes(b"tampered")
            with self.assertRaises(FirmwareProfileError): load_firmware_profile(root,"620.85.02")
    def test_rejects_symlink(self):
        with tempfile.TemporaryDirectory() as d:
            root=self.make_fixture(Path(d)/"fw")
            p=root/"gsp_ga10x.bin"; q=root/"actual.bin"; p.rename(q); p.symlink_to(q)
            with self.assertRaises(FirmwareProfileError): load_firmware_profile(root,"620.85.02")

if __name__=="__main__": unittest.main()
