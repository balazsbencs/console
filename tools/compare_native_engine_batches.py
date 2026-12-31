#!/usr/bin/env python3
"""Execute original engine batching using synthetic sync/render callbacks."""
import argparse
import platform
import ctypes as C
import struct
import json
import mmap
import hashlib
from types import SimpleNamespace
from pathlib import Path
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('binary', type=Path)
parser.add_argument('--output', type=Path)
args = parser.parse_args()
if platform.system() != 'Linux' or platform.machine() != 'x86_64':
    raise RuntimeError('Probe requires Linux x86_64')
data = args.binary.read_bytes()
if hashlib.sha256(data).hexdigest() != '6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02':
    raise ValueError('Reference hash mismatch')
image=mmap.mmap(-1,len(data)+0x200000,prot=7);image.write(data)
n=SimpleNamespace(image=image,base=C.addressof(C.c_char.from_buffer(image)))
keep=[]
def patch(address,callback):
 keep.append(callback);n.image[address:address+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(callback,C.c_void_p).value)+b'\xff\xe0'
for address in (0x604530,0x604540,0x3b3ae0):n.image[address]=0xc3
n.image[0x1a26710]=1 # avoid first-overflow log; preserve the loop's 20-pass cap
patch(0x14e3ce2,C.CFUNCTYPE(C.c_uint64)(lambda:0))

# Original host batching, with the wet graph and model notifications as callbacks.
for address in (0x3a9530,0x3a9560):n.image[address]=0xc3
n.image[0x60aa30:0x60aa35]=bytes.fromhex('f30f1007c3')
store=C.create_string_buffer(8);table=C.create_string_buffer(0x40)
struct.pack_into('<Q',store,0,C.addressof(table))
values={1:2.,2:2.}
getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda _,key:values.get(key,0.))
setter=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(lambda _,key,value:values.update({key:value}))
keep.extend([getter,setter])
for off,cb in ((0x38,getter),(0x30,setter)):struct.pack_into('<Q',table,off,C.cast(cb,C.c_void_p).value)
events=[]
sync=C.create_string_buffer(8);stable=C.create_string_buffer(0x10)
struct.pack_into('<Q',sync,0,C.addressof(stable))
scb=C.CFUNCTYPE(None,C.c_void_p,C.c_float,C.c_int)(lambda _,rate,enabled:events.append(('sync',rate,enabled)))
keep.append(scb);struct.pack_into('<Q',stable,8,C.cast(scb,C.c_void_p).value)
engine=C.create_string_buffer(0xe00)
# Two 64-frame planar blocks followed by their pointer arrays.
inbuf=C.create_string_buffer(528);outbuf=C.create_string_buffer(528)
for buf in (inbuf,outbuf):
 for c in range(2):struct.pack_into('<Q',buf,512+8*c,C.addressof(buf)+256*c)
for off,value in ((0x18,C.addressof(store)),(0xe0,C.addressof(sync)),(0x130,C.addressof(inbuf)),(0x138,C.addressof(inbuf)+512),(0x110,C.addressof(outbuf)+512)):
 struct.pack_into('<Q',engine,off,value)
for off,value in ((0x144,2),(0x140,2),(0x118,2),(0x520,2),(0x524,2),(0x500,1),(0x504,2)):
 struct.pack_into('<i',engine,off,value)
for off,value in ((0x270,1),(0x2a8,1),(0x4bc,48000)):
 struct.pack_into('<f',engine,off,value)
engine[0x180]=b'\x01'
def render(p):
 assert p==C.addressof(engine)
 events.append(('render',))
 for c in range(2):
  src=(C.c_float*64).from_buffer(inbuf,256*c);dst=(C.c_float*64).from_buffer(outbuf,256*c)
  for i in range(64):dst[i]=src[i]*2
patch(0x86270,C.CFUNCTYPE(None,C.c_void_p)(render))
fn=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.POINTER(C.c_void_p),C.c_int,C.c_int,C.c_int,C.c_void_p)(n.base+0x84850)
cases=[]
for partitions in ((1,),(7,),(63,),(64,),(65,),(127,),(512,),(1,7,63,64,65,127,512)):
 C.memset(C.addressof(inbuf),0,512);C.memset(C.addressof(outbuf),0,512)
 struct.pack_into('<i',engine,0x158,0);events.clear()
 pos=0;outputs=[[],[]]; schedule_index=0
 while pos<2053:
  count=min(partitions[schedule_index%len(partitions)],2053-pos)
  arrays=[(C.c_float*count)(*[(pos+i+1)*(c+1)/4096 for i in range(count)]) for c in range(2)]
  ptrs=(C.c_void_p*2)(*(C.addressof(a) for a in arrays))
  fn(engine,count,ptrs,2,2,0,None)
  for c in range(2):outputs[c].extend(list(arrays[c]))
  pos+=count; schedule_index+=1
 for c in range(2):
  expected=[0.]*64+[(i+1)*(c+1)/2048 for i in range(2053-64)]
  assert outputs[c]==expected,(partitions,c,next((i for i in range(2053) if outputs[c][i]!=expected[i]),None))
 assert events==[x for _ in range((2053-1)//64) for x in (('sync',750.,1),('render',))],(partitions,events[:4])
 cases.append({'partitions':partitions,'frames':2053,'batches':32,'delay_samples':64})
report = json.dumps({'binary_sha256':hashlib.sha256(data).hexdigest(),'native_procedure':'0x84850','cases':cases,'compared_audio_samples':sum(c['frames']*2 for c in cases),'passed':True,'limits':'Original host process buffer-copy and control scheduler, synthetic prepared buffers/getters and sync/render callbacks. Initial output memory supplied zero; constructor preparation and real wet graph excluded.'},indent=2) + '\n'
if args.output: args.output.write_text(report)
print(report, end='')
