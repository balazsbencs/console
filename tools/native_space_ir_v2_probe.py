#!/usr/bin/env python3
"""Original IR loader numeric slice: supplied decoded WAV and loader objects."""
import ctypes as C
import hashlib
import mmap
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256
from native_image_v2 import map_image

class NativeSpaceIrV2:
    def __init__(self, binary):
        data,self.image,self.segments=map_image(binary)
        self.base = C.addressof(C.c_char.from_buffer(self.image))
        self.libc, self.libm = C.CDLL(None), C.CDLL('libm.so.6')
        self.libc.free.argtypes = [C.c_void_p]
        for stub,name,lib in ((0x14e3d0c,'malloc',self.libc),(0x14e3d24,'bzero',self.libc),(0x14e3f88,'expf',self.libm)):
            slot=stub+6+struct.unpack_from('<i',data,stub+2)[0]
            struct.pack_into('<Q',self.image,slot,C.cast(getattr(lib,name),C.c_void_p).value)
        self.keep=[]
        def allocate_buffer(pointer):
            channels,frames=struct.unpack_from('<2I',C.string_at(pointer,8))
            buffers=[(C.c_float*frames)() for _ in range(channels)]
            pointers=(C.c_void_p*channels)(*(C.addressof(x) for x in buffers))
            self.keep.extend(buffers+[pointers])
            C.c_void_p.from_address(pointer+0x10).value=C.addressof(pointers)
        self.allocator=C.CFUNCTYPE(None,C.c_void_p)(allocate_buffer)
        self.image[0x8b0a0:0x8b0ac]=b'\x48\xb8'+struct.pack('<Q',C.cast(self.allocator,C.c_void_p).value)+b'\xff\xe0'
        self.shim=mmap.mmap(-1,4096,prot=7);shimbase=C.addressof(C.c_char.from_buffer(self.shim))
        # Supplied ABI frame; original code begins after WAV decoding and ends
        # before FFT partition construction. Heap ownership remains in fixture.
        code=bytes.fromhex('554889e54157415641554154534881ec08230000')
        code+=bytes.fromhex('4889bd00ddffff488b0748898580ddffff4c8b7f084c89bd10deffff4c8b6f104c89ad48deffff')
        code+=b'\x49\xbb'+struct.pack('<Q',self.base+0x4f70eb)+b'\x41\xff\xe3'
        self.shim[:len(code)]=code
        end=bytes.fromhex('488bbd00ddffff488b8570deffff48894718488b8518deffff48894720')
        end+=bytes.fromhex('4881c4082300005b415c415d415e415f5dc3')
        self.shim[256:256+len(end)]=end
        self.image[0x4f7eca:0x4f7ed6]=b'\x48\xb8'+struct.pack('<Q',shimbase+256)+b'\xff\xe0'
        self.function=C.CFUNCTYPE(None,C.c_void_p)(shimbase)
        self.guard = C.c_uint64(1)
        struct.pack_into('<Q', self.image, 0x17e46e0, C.addressof(self.guard))
        struct.pack_into('<Q', self.image, 0x180d9f0 + 0x30, self.base + 0x672980)
        self.open_wav = C.CFUNCTYPE(None, C.c_void_p, C.c_void_p)(self.base + 0x673970)
        self.read_wav = C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int,
                                    C.POINTER(C.c_float))(self.base + 0x673420)

    def decode_pcm24(self, payload, expected_rate, expected_frames):
        source = C.create_string_buffer(payload)
        invalid_reads = []

        @C.CFUNCTYPE(None, C.c_void_p, C.c_int, C.c_int, C.c_void_p)
        def read(_, offset, count, output):
            if offset < 0 or count < 0 or offset + count > len(payload):
                invalid_reads.append((offset, count))
                C.memset(output, 0, max(0, count))
                return
            C.memmove(output, C.addressof(source) + offset, count)

        stream_table = (C.c_void_p * 1)(C.cast(read, C.c_void_p).value)
        stream = (C.c_void_p * 1)(C.addressof(stream_table))
        wav = C.create_string_buffer(0x28)
        self.open_wav(wav, stream)
        rate, frames = struct.unpack_from('<II', wav, 0x10)
        bits, channels, block_bytes = struct.unpack_from('<HHH', wav, 0x1c)
        assert not invalid_reads and (rate, frames, bits, channels, block_bytes) == (
            expected_rate, expected_frames, 24, 2, 6)
        pcm = (C.c_float * (2 * frames))()
        self.read_wav(wav, 0, frames, pcm)
        assert not invalid_reads, invalid_reads
        return pcm

    def prepare(self,left,right,rate=48000,stretch=1,fade_start=0,fade_end=1):
        assert len(left)==len(right) and len(left)>=2
        self.keep.clear()
        source=[(C.c_float*len(left))(*x) for x in (left,right)]
        vectors=C.create_string_buffer(32)
        for i,x in enumerate(source):struct.pack_into('<Q',vectors,i*16,C.addressof(x))
        wav=C.create_string_buffer(64);struct.pack_into('<Q',wav,0x20,C.addressof(vectors));struct.pack_into('<II',wav,0x38,len(left),2)
        config=C.create_string_buffer(128);struct.pack_into('<4f',config,0x40,rate,fade_start,fade_end,stretch)
        worker=C.create_string_buffer(0x700)
        context=C.create_string_buffer(48);struct.pack_into('<3Q',context,0,C.addressof(wav),C.addressof(config),C.addressof(worker))
        self.function(context)
        out,temp=struct.unpack_from('<2Q',context,24)
        channels,frames=struct.unpack_from('<2I',C.string_at(out,8));assert channels==2
        pointers=C.c_void_p.from_address(out+16).value
        result=[list((C.c_float*frames).from_address(C.c_void_p.from_address(pointers+8*c).value)) for c in range(2)]
        fade_frames=max(2,int(C.c_float(C.c_float(len(left)).value*C.c_float(fade_end).value).value))
        self.last_faded=list((C.c_float*fade_frames).from_address(temp))
        self.libc.free(out);self.libc.free(temp)
        return result

if __name__=='__main__':
    import sys
    n=NativeSpaceIrV2(sys.argv[1]);print(n.prepare([1.,0.,0.,0.,0.,0.,0.,0.],[0.]*8))
