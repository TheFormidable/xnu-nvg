import ctypes as C
import platform
import unittest
from import_trace import Trace
@unittest.skipUnless(platform.machine().lower() in ('x86_64','amd64'),'x86-64 required')
class TraceTest(unittest.TestCase):
    def test_integer_float_and_overflow(self):
        integer=C.CFUNCTYPE(C.c_uint64,*([C.c_uint64]*7))
        floating=C.CFUNCTYPE(C.c_double,C.c_double,C.c_double)
        @integer
        def fn(*v):return sum((i+1)*x for i,x in enumerate(v))
        @floating
        def fp(a,b):return a*2+b
        trace=Trace([C.cast(fn,C.c_void_p).value,C.cast(fp,C.c_void_p).value],capacity=2)
        self.assertEqual(integer(trace.addresses[0])(1,2,3,4,5,6,7),140)
        self.assertEqual(floating(trace.addresses[1])(1.5,2.25),5.25)
        self.assertEqual(integer(trace.addresses[0])(1,2,3,4,5,6,7),140)
        n,rows=trace.snapshot()
        self.assertEqual(n,3)
        self.assertEqual([r[1] for r in rows],[1,2])
        self.assertTrue(all(r[2] for r in rows))
    def test_variadic(self):
        libc=C.CDLL(None);fn=libc.snprintf
        trace=Trace([C.cast(fn,C.c_void_p).value],capacity=4)
        call=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_size_t,C.c_char_p,C.c_double,C.c_int)(trace.addresses[0])
        # Fixed ctypes prototype is not a portable variadic caller on every
        # ABI; on x86-64 libffi supplies the vector argument count.
        buf=C.create_string_buffer(64)
        n=call(buf,64,b'%.2f %d',1.25,7)
        self.assertEqual((n,buf.value),(6,b'1.25 7'))
