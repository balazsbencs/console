#!/usr/bin/env python3
"""Execute original optional offline preparation observer/loading pump."""
import argparse
import ctypes as C
import hashlib
import itertools
import json
import mmap
from pathlib import Path
import platform
import struct
from compare_native_digital_preamp import SHA256

def compare(binary):
 if platform.system()!='Linux' or platform.machine()!='x86_64':raise RuntimeError('Linux x86_64 required')
 data=binary.read_bytes()
 if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
 image=mmap.mmap(-1,len(data)+0x200000,prot=7);image.write(data);base=C.addressof(C.c_char.from_buffer(image))
 keep=[];events=[]
 def patch(a,fn):
  keep.append(fn);image[a:a+12]=b'\x48\xb8'+struct.pack('<Q',C.cast(fn,C.c_void_p).value)+b'\xff\xe0'
 for a in (0x604540,0x14e3ce2,0x603d40):image[a]=0xc3
 image[0x60aa30:0x60aa35]=bytes.fromhex('f30f1007c3')
 patch(0x634690,C.CFUNCTYPE(None,C.c_int)(lambda ms:events.append(('sleep',ms))))
 engine=C.create_string_buffer(0xe00);store=C.create_string_buffer(8);table=C.create_string_buffer(0x78)
 fs=C.create_string_buffer(8);ftable=C.create_string_buffer(0xb0)
 sync=C.create_string_buffer(8);stable=C.create_string_buffer(16)
 values={4:0};pending=0;exists=0
 def get(_,key):
  nonlocal pending
  if key==5:
   result=int(pending>0);pending=max(0,pending-1);events.append(('loading',result));return result
  return values[key]
 def lookup(_,name):return 4
 def set_value(_,key,value):values[key]=value;events.append(('idle',int(value)))
 def flush(_,observer):events.append(('flush',observer-C.addressof(engine)));return 0
 def file_exists(_,root,path,flag):
  events.append(('file',C.string_at(root).decode(),C.string_at(path).decode()));return exists
 getter=C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(get)
 setter=C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_float)(set_value)
 look=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p)(lookup)
 flusher=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p)(flush)
 finder=C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_void_p,C.c_void_p,C.c_int)(file_exists)
 syncer=C.CFUNCTYPE(None,C.c_void_p,C.c_float,C.c_int)(lambda _,rate,enabled:events.append(('sync',rate,enabled)))
 for off,fn in ((8,look),(0x30,setter),(0x38,getter),(0x70,flusher)):struct.pack_into('<Q',table,off,C.cast(fn,C.c_void_p).value)
 for obj,vt in ((store,table),(fs,ftable),(sync,stable)):struct.pack_into('<Q',obj,0,C.addressof(vt))
 struct.pack_into('<Q',ftable,0xa8,C.cast(finder,C.c_void_p).value);struct.pack_into('<Q',stable,8,C.cast(syncer,C.c_void_p).value)
 struct.pack_into('<Q',engine,0x18,C.addressof(store));struct.pack_into('<Q',engine,0xf8,C.addressof(fs))
 struct.pack_into('<f',engine,0x4bc,48000);struct.pack_into('<i',engine,0x514,5)
 wrapper=mmap.mmap(-1,4096,prot=7)
 code=bytes.fromhex('554889e54157415641554154534881ec980000004889fb4189f6')
 code+=b'\x48\xb8'+struct.pack('<Q',base+0x833e5)+b'\xff\xe0';wrapper[:len(code)]=code
 run=C.CFUNCTYPE(None,C.c_void_p,C.c_int)(C.addressof(C.c_char.from_buffer(wrapper)))
 cases=iterations=0
 for offline,exists,delay,has_sync,drive in itertools.product((0,1),(0,1),(0,1,3),(0,1),(0,1)):
  pending=delay;events.clear();values[4]=0xffff00
  struct.pack_into('<Q',engine,0xe0,C.addressof(sync) if has_sync else 0);struct.pack_into('<f',engine,0x2a8,drive)
  run(engine,offline)
  expected=[]
  if offline:
   expected.append(('file','user','Settings/wait_for_loadingdata.txt'))
   if exists:
    idle=0xffff00
    for n in range(delay+1):
     expected += [('flush',0x28),('flush',0x38)];idle=(idle+4096)&0xffffff;expected.append(('idle',idle))
     if has_sync:expected.append(('sync',750.,drive))
     expected.append(('loading',int(n<delay)))
     if n<delay:expected.append(('sleep',10))
    iterations+=delay+1
  assert events==expected,(offline,exists,delay,has_sync,drive,events,expected)
  cases+=1
 wrapper.close();image.close()
 return dict(binary_sha256=SHA256,cases=cases,loading_iterations=iterations,passed=True,
  limits='Original optional offline prepare pump with synthetic filesystem, Store, loading progress and sync callbacks; sleep recorded without waiting. Confirms file gate, observer/idle/sync order, 24-bit tick wrap and loading exit. Real asynchronous loaders, constructor notifications and complete original host excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('--output',type=Path);a=p.parse_args()
 report=json.dumps(compare(a.binary),indent=2)+'\n'
 if a.output:a.output.write_text(report)
 print(report,end='')
