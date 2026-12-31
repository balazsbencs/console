"""Map pinned thin Mach-O segments including virtual zero-fill for numeric fixtures.

Does not emulate dyld: callers retain explicit import/rebase/ABI obligations.
"""
import ctypes as C
import hashlib
import mmap
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256

def map_image(path):
    data=Path(path).read_bytes()
    if hashlib.sha256(data).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
    if struct.unpack_from('<I',data)[0]!=0xfeedfacf:raise ValueError('Expected thin Mach-O64')
    cursor=32;segments=[]
    for _ in range(struct.unpack_from('<I',data,16)[0]):
        command,size=struct.unpack_from('<II',data,cursor)
        if size<8 or cursor+size>len(data):raise ValueError('Invalid load command')
        if command==0x19:
            name=data[cursor+8:cursor+24].split(b'\0')[0].decode()
            address,virtual,offset,length=struct.unpack_from('<4Q',data,cursor+24)
            if offset+length>len(data) or length>virtual:raise ValueError('Invalid segment')
            if name!='__PAGEZERO':segments.append(dict(name=name,address=address,virtual_size=virtual,file_offset=offset,file_size=length))
        cursor+=size
    if not segments:raise ValueError('No loadable segments')
    extent=max(s['address']+s['virtual_size'] for s in segments)
    if extent>128*1024*1024:raise ValueError('Unsupported fixture extent')
    image=mmap.mmap(-1,extent,prot=7)
    for s in segments:
        start=s['address'];size=s['file_size'];off=s['file_offset']
        image[start:start+size]=data[off:off+size]
    return data,image,segments
