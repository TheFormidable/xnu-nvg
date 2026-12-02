import unittest
from types import SimpleNamespace
from pathlib import Path
from pthread_inventory import candidates
class PthreadInventoryTest(unittest.TestCase):
    def test_candidate_only(self):
        m=SimpleNamespace(path=Path('fixture.so'),image=b'\0pthread_exit\0pthread_unknown_fixture\0pthread_exit\0not_pthread_bad\0')
        row=candidates([m])[0]
        self.assertEqual(row['matched'],2)
        self.assertEqual(row['missing'],['pthread_unknown_fixture'])
        self.assertIn('GLIBC_2.2.5',row['available']['pthread_exit'])
