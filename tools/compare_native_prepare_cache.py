#!/usr/bin/env python3
"""Execute original engine prepare entry up to its reuse/rebuild branch."""
import argparse
import ctypes as C
import hashlib
import itertools
import json
import math
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256
class Prepared(C.Structure):
    _fields_=[('rate',C.c_float),('inputs',C.c_int),('outputs',C.c_int),('offline',C.c_int),('free_running',C.c_int)]
def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':raise RuntimeError('Linux x86_64 required')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data)+0x200000,prot=7);image.write(data);base=C.addressof(C.c_char.from_buffer(image))
    # Exclude timing/logging helpers. Enter the ORIGINAL prologue, rate handling
    # and cache tests. Stop before graph preparation; preserve original epilogue.
    for address in (0x14e3ce2,0x604530,0x606430):image[address]=0xc3
    image[0x83568:0x8356d]=b'\xe9'+struct.pack('<i',0x83576-0x8356d)
    code=bytes.fromhex('c683400d000001')
    code+=b'\xe9'+struct.pack('<i',0x83576-(0x82c7d+len(code)+5))
    image[0x82c7d:0x82c7d+len(code)]=code
    state=C.create_string_buffer(0xe00);store=C.create_string_buffer(8);table=C.create_string_buffer(0x40)
    values={}
    getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda _,key:values[key])
    lookup=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p)(lambda _,name:4)
    struct.pack_into('<Q',table,8,C.cast(lookup,C.c_void_p).value)
    struct.pack_into('<Q',table,0x38,C.cast(getter,C.c_void_p).value)
    struct.pack_into('<Q',store,0,C.addressof(table));struct.pack_into('<Q',state,0x18,C.addressof(store))
    for off,key in ((0x4f4,1),(0x500,2),(0x504,3)):struct.pack_into('<i',state,off,key)
    native=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int,C.c_void_p,C.c_int,C.c_float)(base+0x82ab0)
    lib=C.CDLL(str(library.resolve()));port=lib.rs_engine_prepare_needed
    port.argtypes=[C.POINTER(Prepared),C.c_float,C.c_int,C.c_int,C.c_int,C.POINTER(C.c_float)]
    cases=reused=0
    for previous,requested,free_running,oldin,newin,oldout,newout,oldmode,newmode in itertools.product(
        (0,44100,48000,192000),(0,499,500,44100,48000,192000,500000,500001,math.inf),
        (0,1),(1,2),(1,2),(1,2),(1,2),(0,1),(0,1)):
        p=Prepared(previous,oldin,oldout,oldmode,free_running)
        values.update({1:free_running,2:oldin,3:oldout,4:oldmode})
        struct.pack_into('<f',state,0x4bc,previous);state[0xd40]=b'\x00'
        native(state,newin,newout,None,newmode,requested)
        actual=int(state.raw[0xd40]!=0);effective=C.c_float()
        assert port(C.byref(p),requested,newin,newout,newmode,C.byref(effective))==actual,(previous,requested,free_running,oldin,newin,oldout,newout,oldmode,newmode)
        fallback=requested if 500<=requested<=500000 else previous or 44100
        assert effective.value==fallback
        assert state.raw[0xd3c]==0
        cases+=1;reused+=not actual
    image.close()
    return dict(binary_sha256=SHA256,cases=cases,reused=reused,gate_model='FreeRunningMode',gate_default=0,passed=True,
        limits='Original prepare entry, rate fallback and FreeRunningMode-dependent reuse guard execute with synthetic Store values; graph rebuild stopped before side effects. Does not execute constructors, earlier Lua initialization, actual graph preparation, or offline loading wait.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path)
 a=p.parse_args();report=json.dumps(compare(a.binary,a.library),indent=2)+'\n'
 if a.output:a.output.write_text(report)
 print(report,end='')
