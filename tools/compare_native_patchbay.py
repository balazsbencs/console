#!/usr/bin/env python3
"""Run original five-slot routing, callbacks and anti-click output envelope."""
import argparse
import ctypes as C
import hashlib
from itertools import permutations
import json
import math
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256

class Plan(C.Structure):
    _fields_=[('code',C.c_uint),('slot',C.c_uint*5),('previous',C.c_uint*6),('next',C.c_uint*6)]
class Transition(C.Structure):
    _fields_=[('routing',Plan),('requested',C.c_uint),('length',C.c_int),('remaining',C.c_int),('applied',C.c_int)]

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':raise RuntimeError('Linux x86_64 required')
    data=binary.read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    image=mmap.mmap(-1,len(data),prot=7);image.write(data);base=C.addressof(C.c_char.from_buffer(image))
    image[0x60f750:0x60f755]=bytes.fromhex('f30f1007c3')
    lib=C.CDLL(str(library.resolve()))
    lib.rs_patchbay_set.argtypes=[C.POINTER(Plan),C.c_uint]
    lib.rs_patchbay_prepare.argtypes=[C.POINTER(Transition),C.c_float,C.c_float,C.c_uint]
    lib.rs_patchbay_request.argtypes=[C.POINTER(Transition),C.c_uint]
    lib.rs_patchbay_tick.argtypes=[C.POINTER(Transition)]
    lib.rs_patchbay_gains.argtypes=[C.POINTER(Transition),C.POINTER(C.c_float)]
    native_apply=C.CFUNCTYPE(C.c_bool,C.c_void_p,C.c_int)(base+0x55bfe0)
    native_callback=C.CFUNCTYPE(None,C.c_void_p,C.c_int)(base+0x55c2a0)
    native_prepare=C.CFUNCTYPE(None,C.c_void_p)(base+0x55c640)
    native_audio=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_void_p)(base+0x55c6a0)
    state=C.create_string_buffer(0x300);store=C.create_string_buffer(8);table=C.create_string_buffer(0x40)
    values={1:0,2:12345,3:0}
    getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda _,key:values[key])
    setter=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(lambda _,key,value:values.update({key:value}))
    for off,cb in ((0x38,getter),(0x30,setter)):struct.pack_into('<Q',table,off,C.cast(cb,C.c_void_p).value)
    struct.pack_into('<Q',store,0,C.addressof(table));struct.pack_into('<Q',state,0xf8,C.addressof(store))
    struct.pack_into('<3i',state,0x108,1,2,3);struct.pack_into('<i',state,0x200,5)
    nodes=C.create_string_buffer(5*48);links=[C.create_string_buffer(32) for _ in range(5)];vtable=C.create_string_buffer(0x28);processor=C.create_string_buffer(8)
    struct.pack_into('<Q',processor,0,C.addressof(vtable))
    passthrough=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_void_p)(lambda _,key,context:struct.pack_into('<f',(C.c_char*32).from_address(context),24,1))
    struct.pack_into('<Q',vtable,8,C.cast(passthrough,C.c_void_p).value)
    for i,link in enumerate(links):
        struct.pack_into('<Q',link,0,C.addressof(processor));link[0x1c]=b'\x01'
        struct.pack_into('<QQ',nodes,i*48+32,C.addressof(link),C.addressof(link))
    struct.pack_into('<QQ',state,0x270,C.addressof(nodes),C.addressof(nodes)+5*48)
    struct.pack_into('<Q',state,0x2b0,C.addressof(links[0]))
    def check_plan(p):
        assert struct.unpack_from('<I',state,0x208)[0]==p.code
        assert list(struct.unpack_from('<6I',state,0x20c))==list(p.previous)
        assert list(struct.unpack_from('<6I',state,0x234))==list(p.next)
    orders=[]
    for digits in permutations('12345'):
        code=int(''.join(digits));orders.append(code);struct.pack_into('<I',state,0x204,code)
        native_apply(state,1);p=Plan();assert lib.rs_patchbay_set(C.byref(p),code);check_plan(p)
    cases=samples=0
    for fs in (32000,44100,48000,88200,96000,176400,192000):
        for ms in (0,10,100):
            struct.pack_into('<f',state,0xe8,fs);struct.pack_into('<f',state,0x118,ms)
            struct.pack_into('<I',state,0x204,12345);native_prepare(state)
            p=Transition();assert lib.rs_patchbay_prepare(C.byref(p),fs,ms,12345)
            assert p.length==struct.unpack_from('<i',state,0x260)[0]
            for tick in range(max(96,p.length*3+20)):
                if tick in (1,3,7,23,71):
                    code=orders[(tick*17)%120];values[2]=code;native_callback(state,2)
                    assert lib.rs_patchbay_request(C.byref(p),code)
                values[1]=tick;native_callback(state,1);lib.rs_patchbay_tick(C.byref(p))
                check_plan(p.routing)
                assert p.remaining==struct.unpack_from('<i',state,0x264)[0]
                assert p.applied==state.raw[0x25c]
                arrays=[(C.c_float*64)(*[1]*64) for _ in range(2)]
                pointers=(C.c_void_p*2)(*[C.addressof(a) for a in arrays]);context=C.create_string_buffer(32)
                struct.pack_into('<Qif',context,8,C.addressof(pointers),2,0)
                native_audio(state,1000,context)
                gains=(C.c_float*64)();lib.rs_patchbay_gains(C.byref(p),gains)
                for c in range(2):
                    assert bytes(arrays[c])==bytes(gains),(fs,ms,tick,c)
                    samples+=64
            cases+=1
    image.close()
    return dict(binary_sha256=SHA256,permutations=120,transition_cases=cases,compared_gain_samples=samples,bitwise_equal=True,
        limits='Original routing apply, anti-click prepare, order/batch callbacks and audio envelope with synthetic Store and identity port pulls. Verifies predecessor/successor maps, delayed rewire, reversals and all gains; full cPortData graph and module audio excluded. Invalid CLAP orders are rejected before this native-style layer; native internal invalid values canonicalize to default.')
if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path)
    a=p.parse_args();report=json.dumps(compare(a.binary,a.library),indent=2)+'\n'
    if a.output:a.output.write_text(report)
    print(report,end='')
