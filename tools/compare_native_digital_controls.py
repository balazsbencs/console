#!/usr/bin/env python3
"""Compare v2 Digital controls, transitions and stereo DSP with a synthetic model."""
import argparse
import ctypes as C
import hashlib
import json
import mmap
from pathlib import Path
import platform
import random
import struct
import subprocess
import tempfile
from compare_native_digital_preamp import SHA256

WRAPPER='''#include "bitcolor.c"
void port_controls(const float *p,float *out,int reset,float *left,float *right) {
 static retro_digital_preamp preamp;
 static retro_digital d;
 if (reset==1) { memset(&d,0,sizeof(d)); retro_digital_prepare(&d,p[0]); }
 retro_digital_params v=retro_digital_defaults();
 v.normalized=1; v.bits=p[1]; v.rate=p[2]; v.smooth=p[3];
 v.low=p[4]; v.high=p[5]; v.focus=p[6]; v.aa2=p[7]; v.aa3=p[8];
 v.mod_rate=p[9]; v.mod_depth=p[10]; v.mix=p[11]; v.feedback=p[12];
 v.round_error=-1;
 retro_digital_set(&d,&v);
 if (reset) {
  retro_digital_reset(&d);
  preamp=(retro_digital_preamp){.gain=p[13],.compensation=p[14],.out_gain=p[15],.knee=.35f,
    .slew=p[16]/p[0],.phase_reversal=p[17],.smooth_pole=d.mix_pole,
    .smooth_feed=d.mix_feed,.gain_target=p[13],.compensation_target=p[14]};
 }
 preamp.gain_target=p[13];preamp.compensation_target=p[14];preamp.out_gain=p[15];
 preamp.slew=p[16]/p[0];preamp.phase_reversal=p[17];
 if (left && p[18]) retro_digital_process_preamp(&d,&preamp,left,right,left,right,64);
 else if (!left) update_controls_mode(&d,1);
 float values[]={d.hp_feed,d.hp_pole,d.lp_feed,d.lp_pole,d.slew_limit,
                 d.output_feed,d.bits_state,d.rate_state,d.mod_phase,d.feedback_gain,d.advance};
 memcpy(out,values,sizeof(values));
}
'''

def compare(binary,library):
    if platform.system()!='Linux' or platform.machine()!='x86_64':
        raise RuntimeError('Probe requires Linux x86_64')
    b=binary.read_bytes()
    if hashlib.sha256(b).hexdigest()!=SHA256: raise ValueError('Reference hash mismatch')
    im=mmap.mmap(-1,len(b),prot=mmap.PROT_READ|mmap.PROT_WRITE|mmap.PROT_EXEC)
    im.write(b); base=C.addressof(C.c_char.from_buffer(im))
    # Capture the final advance register in unused synthetic-state space.
    # Replaces its stack store; safe only with zero audio channels below.
    im[0x4d6e90:0x4d6e98]=bytes.fromhex('f3 0f 11 83 f0 11 00 00')
    # Synthetic model getters replace observer/cache access, retaining DSP math.
    for addr,code in [(0x60aa30,'f3 0f 10 07 c3'),(0x60f750,'f3 0f 10 07 c3'),
                      (0x60f870,'f3 0f 10 47 04 c3'),(0x60f450,'48 89 f8 c3')]:
        code=bytes.fromhex(code);im[addr:addr+len(code)]=code
    libm=C.CDLL('libm.so.6')
    for addr,name in [(0x14e3f82,'exp2f'),(0x14e3f88,'expf'),(0x14e44f2,'powf')]:
        assert b[addr:addr+2]==b'\xff\x25'
        slot=addr+6+struct.unpack_from('<i',b,addr+2)[0]
        struct.pack_into('<Q',im,slot,C.cast(getattr(libm,name),C.c_void_p).value)
    # Native reset fills both rings with a 16-byte pattern.
    def pattern_fill(destination,pattern,size):
        C.memmove(destination,C.string_at(pattern,16)*(size//16),size)
    pattern_callback=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p,C.c_size_t)(pattern_fill)
    stub=0x14e4402
    assert b[stub:stub+2]==b'\xff\x25'
    slot=stub+6+struct.unpack_from('<i',b,stub+2)[0]
    struct.pack_into('<Q',im,slot,C.cast(pattern_callback,C.c_void_p).value)
    native_reset=C.CFUNCTYPE(None,C.c_void_p)(base+0x4d8820)
    lib=C.CDLL(str(library.resolve()))
    fit=lib.retro_scale_fit3;fit.argtypes=[C.c_float]*4;fit.restype=C.c_float
    log=lib.retro_scale_log;log.argtypes=[C.c_float]*3;log.restype=C.c_float
    normalize=lib.retro_log_normalize;normalize.argtypes=[C.c_float]*3;normalize.restype=C.c_float
    prepare=C.CFUNCTYPE(None,C.c_void_p)(base+0x4d5c90)
    process=C.CFUNCTYPE(None,C.c_void_p,C.c_void_p)(base+0x4d5f80)
    root=Path(__file__).resolve().parents[1]
    rng=random.Random(922); cases=0; maximum=0
    fields=('hp_feed','hp_pole','lp_feed','lp_pole','slew_limit','output_feed',
            'bits_state','rate_state','mod_phase','feedback_gain','advance')
    offsets=(0xf28,0xf2c,0xf38,0xf40,0x10d4,0x10d8,0x10f0,0x110c,0xfc0,0xf18,0x11f0)
    rates=(32000,44100,48000,88200,96000,176400,192000)
    with tempfile.TemporaryDirectory(prefix='retro-controls-') as directory:
        work=Path(directory);(work/'port.c').write_text(WRAPPER)
        subprocess.run(['cc','-shared','-fPIC','-O2','-ffp-contract=off','-I',str(root/'src/dsp'),
                        str(work/'port.c'),str(library.resolve()),'-Wl,-rpath,'+str(library.resolve().parent),
                        '-lm','-o',str(work/'probe.so')],check=True)
        port=C.CDLL(str(work/'probe.so')).port_controls
        port.argtypes=[C.POINTER(C.c_float),C.POINTER(C.c_float),C.c_int,C.POINTER(C.c_float),C.POINTER(C.c_float)];port.restype=None
        audio_samples=0;warm_resets=0;disabled_blocks=0;zero_batch_blocks=0
        for mode in ("settled","transitions","unity_audio","driven_audio","lifecycle_audio"):
            trajectory=mode!="settled"
            audio=mode.endswith("audio")
            im[0x4d6e90:0x4d6e98]=b[0x4d6e90:0x4d6e98] if audio else bytes.fromhex("f3 0f 11 83 f0 11 00 00")
            for rate in rates:
                for focus in (0,1):
                    for n in range(64):
                        p=(C.c_float*19)(rate,rng.random(),rng.random(),rng.random(),
                            20*1000**rng.random(),20*1000**rng.random(),focus,.5,.65,
                            rng.random(),rng.random(),rng.random(),rng.random()*.95,1,1,1,200000,0,1)
                        if n < 6:
                            p[1]=(0,.5,1,1,0,.5)[n];p[2]=(0,.5,1,0,1,.5)[n]
                            p[3]=(0,.5,1,1,.5,0)[n]
                            p[4]=20 if n%2 else 20000;p[5]=20000 if n%2 else 20
                            p[9]=n%2;p[10]=0 if n<3 else 1
                        if mode in ("driven_audio","lifecycle_audio"):
                            p[13]=(1,2,8,10)[(n//3)%4];p[14]=(1,.75,.5,.4)[(n//3)%4]
                            p[15]=.85;p[16]=(200000,5000,200)[(n//7)%3];p[17]=.7 if n%5==0 else 0
                        reset = int(not trajectory or n%8 == 0)
                        if reset:
                            state=C.create_string_buffer(0x1200);callbacks=[]
                        def f(off,val): struct.pack_into('<f',state,off,val)
                        def param(off,physical,raw=None,curve=None,limits=None):
                            f(off,physical);f(off+4,physical if raw is None else raw)
                            if curve:
                                cb=C.CFUNCTYPE(C.c_float,C.c_float,C.c_void_p)(lambda x,ctx:curve(x))
                                callbacks.append(cb);struct.pack_into('<Q',state,off+24,C.cast(cb,C.c_void_p).value)
                            if limits:
                                f(off+40,limits[0]);f(off+44,limits[1])
                        if reset:
                            f(0xe8,rate)
                            for off in (0x10f4,0x1110,0x112c,0x1148,0x1164): f(off,-1);f(off+4,1)
                            prepare(state)
                        param(0x158,1);param(0x1c8,1 if audio else 0);param(0xe30,p[15]);param(0xd10,p[12])
                        if audio:
                            param(0x200,p[13]);param(0x2e8,p[14]);param(0x3d0,.35);param(0x4b8,p[16]);param(0x5a0,p[17])
                        param(0x858,fit(p[2],44100,44.1,200),p[2],lambda x:fit(x,44100,44.1,200),(44100,44.1))
                        param(0x940,p[9]);param(0x978,p[10]);param(0x190,p[11]);param(0x9b0,p[3])
                        param(0x9e8,-1);param(0xad0,1);param(0xd48,fit(p[1],24,1,6),p[1],None,(24,1))
                        param(0xca0,p[7]);param(0xcd8,p[8]);param(0xbb8,focus)
                        for off,hz in ((0x688,p[4]),(0x770,p[5])):
                            param(off,hz,normalize(hz,20,20000),
                                  lambda x:log(x,20,20000))
                        state[0xc98]=b'\x01'
                        if reset:
                            f(0xf20,.5);f(0xf34,.5);f(0xf1c,-1);f(0xf30,-1)
                            f(0x110c,p[2]);f(0x10f0,fit(p[1],24,1,6))
                        batch=C.create_string_buffer(32);struct.pack_into('<f',batch,0x18,1)
                        if audio:
                            if reset:
                                struct.pack_into('<I',state,0x14c,2)
                                for off,value in ((0x1128,1),(0x1144,p[11]),(0x1160,p[14]),(0x117c,p[13]),
                                                  (0xf54,1),(0xf6c,1),(0xfcc,.5)):
                                    f(off,value)
                                for i in range(64):f(0xfd4+i*4,1)
                            left=(C.c_float*64)(*[rng.uniform(-.4,.4) for _ in range(64)])
                            right=(C.c_float*64)(*[rng.uniform(-.4,.4) for _ in range(64)])
                            port_left=(C.c_float*64)(*left);port_right=(C.c_float*64)(*right)
                            pointers=(C.c_void_p*2)(C.addressof(left),C.addressof(right))
                            struct.pack_into('<Q',batch,8,C.addressof(pointers))
                            struct.pack_into('<I',batch,0x10,2)
                        else:
                            port_left=port_right=None
                        if mode=="lifecycle_audio":
                            if n%8==2:
                                param(0x158,0);p[18]=0;disabled_blocks+=1
                            elif n%8==3:
                                struct.pack_into('<f',batch,0x18,0);p[18]=0;zero_batch_blocks+=1
                            elif n%8==4:
                                native_reset(state);reset=2;warm_resets+=1
                        frozen=bytes(state) if audio and not p[18] else None
                        process(state,batch)
                        if frozen is not None:assert bytes(state)==frozen
                        out=(C.c_float*11)();port(p,out,reset,port_left,port_right)
                        if audio:
                            assert bytes(left)==bytes(port_left),(mode,'left',rate,focus,n,[(i,a,v) for i,(a,v) in enumerate(zip(left,port_left)) if a!=v][:5])
                            assert bytes(right)==bytes(port_right),('right',rate,focus,n)
                            audio_samples+=128
                        for field,off,actual in zip(fields,offsets,out):
                            if audio and field=="advance":continue
                            expected=struct.unpack_from('<f',state,off)[0]
                            error=abs(expected-actual);maximum=max(maximum,error)

                            if struct.pack('<f',expected)!=struct.pack('<f',actual):
                                raise AssertionError((rate,focus,n,field,expected,actual))
                        cases+=1
    im.close()
    return dict(binary_sha256=SHA256,cases=cases,settled_cases=896,transition_ticks=896,stereo_audio_samples=audio_samples,warm_resets=warm_resets,disabled_blocks=disabled_blocks,zero_batch_blocks=zero_batch_blocks,fields=list(fields),sample_rates=list(rates),
                max_absolute_error=maximum, bitwise_equal=True, limits='Synthetic getters and supplied Fit3/log conversions; covers DSP gates and warm reset; excludes model propagation and host-wrapper lifecycle')

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary',type=Path);parser.add_argument('library',type=Path)
    parser.add_argument('--output',type=Path);args=parser.parse_args()
    report=json.dumps(compare(args.binary,args.library),indent=2)+'\n'
    if args.output:args.output.write_text(report)
    print(report,end='')
