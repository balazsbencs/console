#!/usr/bin/env python3
"""Execute the admitted model-sync stage inside original engine preparation."""
import argparse
import ctypes as C
import json
import mmap
from pathlib import Path
import struct
from compare_native_digital_preamp import SHA256
from compare_native_wobble_flux_v2 import Bank,Controls
from compare_native_wobble_flux_audio_v2 import Drive
from native_wobble_v2_probe import NativeWobbleV2

def compare(binary,library):
    lib=C.CDLL(str(library.resolve()))
    lib.rs_wobble_flux_v2_reset.argtypes=[C.POINTER(Bank),C.c_int32]
    lib.rs_wobble_flux_v2_gains.argtypes=[C.POINTER(Controls),C.POINTER(C.c_float)]
    lib.rs_wobble_flux_v2_tick.argtypes=[C.POINTER(Bank),C.c_float,C.POINTER(C.c_float)]
    cases=ticks=outputs=0
    for fs in (32000,44100,48000,88200,96000,176400,192000):
      for offset in (0,100):
       native=NativeWobbleV2(binary,fs);drive=Drive(native,offset)
       engine=C.create_string_buffer(0x500);sync=C.create_string_buffer(8);table=C.create_string_buffer(16)
       bank=Bank();assert lib.rs_wobble_flux_v2_reset(C.byref(bank),offset)
       controls=Controls(.8,.75,.7,.5,.5,.5,1,1,1);gains=(C.c_float*6)()
       assert lib.rs_wobble_flux_v2_gains(C.byref(controls),gains)
       calls=[]
       def do_sync(_,rate,enabled):
           assert rate==C.c_float(fs/64).value
           calls.append(enabled)
           if enabled:drive.tick(gains,fs)
       callback=C.CFUNCTYPE(None,C.c_void_p,C.c_float,C.c_int)(do_sync)
       struct.pack_into('<Q',table,8,C.cast(callback,C.c_void_p).value)
       struct.pack_into('<Q',sync,0,C.addressof(table));struct.pack_into('<Q',engine,0xe0,C.addressof(sync))
       struct.pack_into('<f',engine,0x4bc,fs)
       # Original preparation segment 0x831f8..0x83239, register/stack ABI wrapper.
       native.image[0x8323a:0x83243]=bytes.fromhex('4883c450415f5b5dc3')
       wrapper=mmap.mmap(-1,4096,prot=7)
       code=bytes.fromhex('554889e55341574883ec504889fb4c8bbbe0000000')
       code+=b'\x48\xb8'+struct.pack('<Q',native.base+0x831f8)+b'\xff\xe0'
       wrapper[:len(code)]=code
       prepare=C.CFUNCTYPE(None,C.c_void_p)(C.addressof(C.c_char.from_buffer(wrapper)))
       for enabled in (0,1,1,0,1):
        struct.pack_into('<f',engine,0x2a8,enabled);prepare(engine)
        assert calls[-1]==enabled
        if enabled:assert lib.rs_wobble_flux_v2_tick(C.byref(bank),fs,gains)
        # Ordinary first/subsequent audio ticks follow preparation without a hidden reset.
        for _ in range(3):
         drive.tick(gains,fs);assert lib.rs_wobble_flux_v2_tick(C.byref(bank),fs,gains)
         for i in range(6):
          off=0x20+i*0x70+0x28
          assert bytes(bank.generator[i])==drive.handler.raw[off:off+40]
          assert struct.pack('<f',bank.output[i])==struct.pack('<f',drive.values[14+i*10])
          outputs+=1
         ticks+=1
        cases+=1
       assert len(calls)==5
       wrapper.close();native.image.close()
    return dict(binary_sha256=SHA256,prepare_calls=cases,audio_ticks=ticks,compared_outputs=outputs,bitwise_equal=True,
        limits='Original prepare model-sync segment with supplied engine/sync objects; callback executes original six-stream Drive. Proves sample-rate/64 and DriveEnable arguments and bank continuity around admitted prepare/audio ticks. Earlier graph preparation, constructors, Lua observer initialization, complete reactivation lifecycle and original-host execution excluded.')
if __name__=='__main__':
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('binary',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path)
 a=p.parse_args();report=json.dumps(compare(a.binary,a.library),indent=2)+'\n'
 if a.output:a.output.write_text(report)
 print(report,end='')
