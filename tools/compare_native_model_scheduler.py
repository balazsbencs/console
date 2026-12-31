#!/usr/bin/env python3
"""Execute original doSync control flow using synthetic Drive/Store callbacks."""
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
events=[]
patch(0x3b39b0,C.CFUNCTYPE(None,C.c_void_p,C.c_float)(lambda p,rate:events.append(('drive',(p-C.addressof(state)-8)//0x15030,rate))))
state=C.create_string_buffer(0x150340);store=C.create_string_buffer(8);table=C.create_string_buffer(0x78)
struct.pack_into('<Q',state,0x150308,C.addressof(store));struct.pack_into('<Q',store,0,C.addressof(table))
flush_remaining=0
def flush(_,observer):
 global flush_remaining
 events.append(('flush',observer-C.addressof(state)))
 flush_remaining-=1
 return int(flush_remaining>=0)
cb=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p)(flush);keep.append(cb)
struct.pack_into('<Q',table,0x70,C.cast(cb,C.c_void_p).value)
fn=C.CFUNCTYPE(None,C.c_void_p,C.c_float,C.c_int)(n.base+0x3b3810)
cases=[]
for handler_count in (0,1,6,16):
 for enabled in (0,1):
  for notifications in (0,1,3,15,19,25):
   for i in range(16):struct.pack_into('<i',state,0x10+i*0x15030,i if i<handler_count else -1)
   events.clear();flush_remaining=notifications
   fn(state,750,enabled)
   expected=[('drive',i,750.) for i in range(handler_count)] if enabled else []
   expected += [('flush',0x150318)]*min(notifications+1,20)
   assert events==expected,(handler_count,enabled,notifications,events)
   cases.append({'handlers':handler_count,'drive_enabled':bool(enabled),'pending_passes':notifications,'drives':handler_count if enabled else 0,'flushes':min(notifications+1,20)})
report = json.dumps({'binary_sha256':'6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02','native_procedure':'0x3b3810','cases':cases,'passed':True,'limits':'Original doSync loop with synthetic Drive and Store callbacks; logging/time helper calls replaced. Verifies handler ordering, drive gate, first-invalid termination and flush cap, not relation arithmetic or real observer scheduling.'},indent=2) + '\n'
if args.output: args.output.write_text(report)
print(report, end='')
