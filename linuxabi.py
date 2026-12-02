"""Offline Linux x86-64 ioctl envelope decoder. Never forwards a request."""
import struct
from dataclasses import dataclass
@dataclass(frozen=True)
class Envelope:
    command:int
    size:int
    direction:int
    kind:int
def decode(request:int, payload:bytes)->Envelope:
    if not isinstance(request,int) or not 0<=request<=0xffffffff:
        raise ValueError("invalid Linux ioctl word")
    # Linux asm-generic ioctl ABI, not Darwin's sys/ioctl.h encoding.
    nr=request&255; kind=(request>>8)&255; size=(request>>16)&0x3fff; direction=request>>30
    if kind!=ord("F") or direction!=3 or size!=len(payload):
        raise ValueError("wrong type, direction or payload length")
    if nr==211:
        if size!=16: raise ValueError("wrong XFER envelope size")
        cmd,n,ptr=struct.unpack("<IIQ",payload)
        if cmd>255 or cmd==211 or n>16384 or (n and not ptr):
            raise ValueError("invalid nested envelope")
        # Offline inspection cannot dereference pointers or establish ownership.
        raise ValueError("XFER needs separately validated nested payload")
    return Envelope(nr,size,direction,kind)
