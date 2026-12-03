import unittest
from compare_reference import mac_events, compare, key, verdict
from linux_reference import parse_trace

class ReferenceTests(unittest.TestCase):
    def test_mac_selectors_and_results(self):
        run={"output":"""NVG_ALLOC64 root=0x0 class=0x80 size=0 flags=0x0
NVG_DEVICE_ALLOC64_RESULT guest_object=0xfade0001 status=0x0 source=native_rm
NVG_IOCTL fd=3 request=0xc030462b rc=0 guest_errno=0
NVG_CONTROL cmd=0x20801701 size=16 flags=0x0
NVG_CONTROL_RESULT cmd=0x20801701 status=0x57
NVG_IOCTL fd=3 request=0xc020462a rc=0 guest_errno=0
NVG_IOCTL fd=3 request=0xc0b8464a rc=-1 guest_errno=25
NVG_HEAP32_INPUT function=5
NVG_IOCTL fd=3 request=0xc0b8464a rc=-1 guest_errno=25"""}
        a,b,c,d=list(mac_events(run))
        self.assertEqual(key(a),(0xc030462b,0x80,0,0))
        self.assertEqual(verdict(a),"rm_success")
        self.assertEqual(verdict(b),"rm_error")
        self.assertEqual(key(c),(0xc0b8464a,-1,0,0))
        self.assertEqual(key(d),(0xc0b8464a,5,0,0))
    def test_comparison_unknown_not_success(self):
        l={"matching_target":True,"runs":[{"mode":"egl","returncode":0,"events":[{"request":0xc0b8464a,"selector":5,"rc":0,"status":0}]}]}
        m={"runs":[{"mode":"egl","returncode":2,"output":"NVG_IOCTL fd=3 request=0xc0b8464a rc=-1 guest_errno=25"}]}
        self.assertEqual(compare(l,m)["runs"][0]["operations"][0]["state"],"mac_request_seen_selector_unknown")
    def test_preload_json(self):
        events,bad=parse_trace('NVG_REF {"request":1}\nNVG_REF broken\nnoise')
        self.assertEqual(events,[{"request":1}]);self.assertEqual(bad,1)
    def test_transport_only(self):
        self.assertEqual(verdict({"rc":0,"status":-1}),"transport_only")
if __name__=="__main__":unittest.main()
