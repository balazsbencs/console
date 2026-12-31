#!/usr/bin/env python3
"""Resolve the prepare guard's model name from its native registration code."""
import argparse
import hashlib
import json
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256
p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('--output',type=Path);a=p.parse_args()
b=a.binary.read_bytes()
if hashlib.sha256(b).hexdigest()!=SHA256:raise ValueError('Reference hash mismatch')
lea=0x810e6
assert b[lea:lea+3]==bytes.fromhex('488d35')
name_address=lea+7+struct.unpack_from('<i',b,lea+3)[0]
name=b[name_address:b.index(b'\0',name_address)].decode()
assert b[0x8111b:0x81122]==bytes.fromhex('4489a3f4040000')
assert b[0x81112:0x81115]==bytes.fromhex('0f57c0')
assert name=='FreeRunningMode'
r=dict(binary_sha256=SHA256,registration='0x810df..0x81121',model=name,model_name_address=hex(name_address),cached_key_offset='0x4f4',created_default=0,
 limits='Static registration identity and zero-default initialization; referenced by the separately executed prepare-entry guard. Complete constructor and Store do not execute in this inspection.')
s=json.dumps(r,indent=2)+'\n'
if a.output:a.output.write_text(s)
print(s,end='')
