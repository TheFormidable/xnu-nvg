# Usage: python3 -I native/inproc/cubin/gen_nvg_store.py LIBNVRTC.so.12 OUT.cubin  (pip nvidia-cuda-nvrtc-cu12 12.9)
import ctypes,sys
nvrtc=ctypes.CDLL(sys.argv[1]); out=sys.argv[2]
src=b'extern "C" __global__ void nvg_store(unsigned *out, unsigned base){unsigned i=blockIdx.x*blockDim.x+threadIdx.x; out[i]=i^base;}\n'
p=ctypes.c_void_p()
def chk(r,w):
    if r: raise SystemExit(w)
chk(nvrtc.nvrtcCreateProgram(ctypes.byref(p),src,b"nvg_store.cu",0,None,None),'create')
o=(ctypes.c_char_p*1)(b"-arch=sm_120")
r=nvrtc.nvrtcCompileProgram(p,1,o)
n=ctypes.c_size_t(); nvrtc.nvrtcGetProgramLogSize(p,ctypes.byref(n)); l=ctypes.create_string_buffer(n.value); nvrtc.nvrtcGetProgramLog(p,l); print(l.value.decode())
chk(r,'compile'); chk(nvrtc.nvrtcGetCUBINSize(p,ctypes.byref(n)),'size')
b=ctypes.create_string_buffer(n.value); chk(nvrtc.nvrtcGetCUBIN(p,b),'cubin'); open(out,'wb').write(b.raw)
v1=ctypes.c_int();v2=ctypes.c_int(); nvrtc.nvrtcVersion(ctypes.byref(v1),ctypes.byref(v2)); print('nvrtc',v1.value,v2.value,'bytes',n.value)
