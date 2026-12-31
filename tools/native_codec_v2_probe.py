#!/usr/bin/env python3
"""Hash-pinned Codec v2 channel fixture; supplies state and Linux imports."""
import ctypes as C
import hashlib
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256
from native_image_v2 import map_image


def imports(data):
    p=32;stubs=[]
    for _ in range(struct.unpack_from('<I',data,16)[0]):
        command,size=struct.unpack_from('<II',data,p)
        if command==2:symbols,count,strings,string_size=struct.unpack_from('<4I',data,p+8)
        if command==0xb:indirect,indirect_count=struct.unpack_from('<2I',data,p+56)
        if command==0x19:
            for i in range(struct.unpack_from('<I',data,p+64)[0]):
                section=p+72+i*80
                if data[section:section+16].split(b'\0')[0]==b'__stubs':
                    address,length=struct.unpack_from('<QQ',data,section+32)
                    first,width=struct.unpack_from('<2I',data,section+68)
                    stubs.append((address,length,first,width))
        p+=size
    for address,length,first,width in stubs:
        for i in range(length//width):
            index=struct.unpack_from('<I',data,indirect+(first+i)*4)[0]
            string=struct.unpack_from('<I',data,symbols+index*16)[0]
            name=data[strings+string:data.index(b'\0',strings+string)].decode()
            yield address+i*width,name


class NativeCodecV2:
    def __init__(self,binary):
        if platform.system()!='Linux' or platform.machine()!='x86_64':raise RuntimeError('Linux x86_64 required')
        data,self.image,self.segments=map_image(binary)
        self.base=C.addressof(C.c_char.from_buffer(self.image));self.keep=[]
        self.libc=C.CDLL(None);self.libm=C.CDLL('libm.so.6')
        for stub,name in imports(data):
            function=None;symbol=name[1:]
            if symbol.startswith(('_Znwm','_Znam')):function=self.libc.malloc
            elif symbol.startswith(('_ZdlPv','_ZdaPv')):function=self.libc.free
            else:
                for library in (self.libc,self.libm):
                    try:function=getattr(library,symbol);break
                    except AttributeError:pass
            if function is not None:
                slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
                struct.pack_into('<Q',self.image,slot,C.cast(function,C.c_void_p).value)
        guard=C.c_uint64(0x12345678);self.keep.append(guard)
        struct.pack_into('<Q',self.image,0x17e46e0,C.addressof(guard))
        self.prepare_fn=C.CFUNCTYPE(None,C.c_void_p,C.c_size_t,C.c_size_t,C.c_size_t,C.c_float)(self.base+0x51e980)
        self.process_fn=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p,C.c_size_t)(self.base+0x520770)
        self.reset_fn=C.CFUNCTYPE(None,C.c_void_p)(self.base+0x51f8e0)
        self.state=C.create_string_buffer(0x438)

    def prepare(self,rate=48000,size=1024,hop=None,kept_bins=512):
        self.prepare_fn(self.state,size,hop or size//4,kept_bins,rate)
        self.size=size;self.hop=hop or size//4
        # Supplied neutral physical targets, independent of original constructors.
        for offset,value in ((0x28c,1),(0x294,1),(0x29c,1),(0x2b4,20000),(0x2bc,20),(0x2cc,.5)):
            struct.pack_into('<f',self.state,offset,value)
        self.state[0x2a9]=b'\1'
        self.state[0x2aa]=b'\0' # LossyEnable
        self.state[0x2d4]=b'\0' # hard-bin filter
        self.state[0x2d5]=b'\0' # soft prefilter
        self.state[0x3b8]=b'\0' # FreezeEnable
        self.reset_fn(self.state)
        # Outer SoftResetAudio primes channel cursors after clearing buffers.
        struct.pack_into("<4Q", self.state, 0x238, self.size-self.hop, 0, 0, 2*self.size-self.hop)

    def process(self,values):
        a=(C.c_float*len(values))(*values)
        self.process_fn(self.state,a,len(values))
        return list(a)


if __name__=='__main__':
    import sys
    n=NativeCodecV2(sys.argv[1]);print('mapped',flush=True)
    n.prepare();print('prepared',flush=True)
    for i in range(24):
        out=n.process([1 if i==0 and j==0 else 0 for j in range(64)])
        if any(out):print(i,out[:5],max(abs(x) for x in out),flush=True)
