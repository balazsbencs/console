#!/usr/bin/env python3
"""Compare graph gate primitives with original v2 driver/port control flow.

Linux x86-64 only. Getter/mark callbacks and source processors are synthetic;
original gain driver and cPortData::process machine instructions execute.
"""
import argparse
import ctypes as C
import hashlib
import json
import math
import mmap
import platform
import struct
import subprocess
import tempfile
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('binary', type=Path)
parser.add_argument('--output', type=Path)
args = parser.parse_args()
if (platform.system(), platform.machine()) != ('Linux', 'x86_64'):
    raise RuntimeError('Linux x86-64 required')
sha = '6d74a315f4ccb55ce5aafb100586718a4b2283443a635475e7c43909f7a34f02'
data = args.binary.read_bytes()
assert hashlib.sha256(data).hexdigest() == sha, 'Reference hash mismatch'
image = mmap.mmap(-1, len(data) + 0x200000, prot=7)
image.write(data)
base = C.addressof(C.c_char.from_buffer(image))
keep = []
def put(obj, offset, fmt, value):
    struct.pack_into('<' + fmt, obj, offset, value)
def get(obj, offset, fmt):
    return struct.unpack_from('<' + fmt, obj, offset)[0]
def pointer(obj):
    return C.addressof(obj)
def patch(address, cb):
    keep.append(cb)
    image[address:address+12] = b'\x48\xb8' + struct.pack('<Q', C.cast(cb,C.c_void_p).value) + b'\xff\xe0'
root = Path(__file__).resolve().parents[1]
tmp = tempfile.TemporaryDirectory(prefix='graph-wake-')
libpath = str(Path(tmp.name)/'graph.so')
subprocess.run(['cc','-std=c11','-shared','-fPIC','-O2','-Wall','-Wextra','-Werror','-ffp-contract=off',str(root/'src/dsp/graph_wake.c'),'-lm','-o',libpath],check=True)
lib = C.CDLL(libpath)
lib.rs_graph_gain_drive.argtypes = [C.c_float,C.c_float,C.c_int,C.POINTER(C.c_uint8)]
lib.rs_graph_gain_drive.restype = C.c_int
class Term(C.Structure):
    _fields_ = [('value',C.c_float),('invert',C.c_uint8),('polarity',C.c_uint8)]
lib.rs_graph_gain_product.argtypes = [C.POINTER(Term),C.c_size_t]
lib.rs_graph_gain_product.restype = C.c_float
lib.rs_graph_link_activity.argtypes = [C.c_float]
lib.rs_graph_link_activity.restype = C.c_uint8
class Clock(C.Structure):
    _fields_ = [('timestamp',C.c_int32),('evaluating',C.c_uint8)]
lib.rs_graph_port_begin.argtypes = [C.POINTER(Clock),C.c_int32]
lib.rs_graph_port_begin.restype = C.c_int
lib.rs_graph_port_end.argtypes = [C.POINTER(Clock)]

# Keep the real parameter-load ABI but replace external model getter/manager.
image[0x60f750:0x60f755] = b'\xf3\x0f\x10\x07\xc3'
marks = []
patch(0x527e60,C.CFUNCTYPE(C.c_int,C.c_void_p,C.c_int)(lambda p,v: marks.append(v) or 1))
drives = []
cb = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int)(lambda p,port,stamp: drives.append((port,stamp)))
keep.append(cb)
vt = C.create_string_buffer(0x28)
put(vt,0x20,'Q',C.cast(cb,C.c_void_p).value)
processor = C.create_string_buffer(8)
put(processor,0,'Q',pointer(vt))
link = C.create_string_buffer(0x20)
put(link,0x10,'Q',pointer(processor)); put(link,0x18,'i',17)
state = C.create_string_buffer(0x1b0)
put(state,0x150,'Q',pointer(link))
driver = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int)(base+0x528000)
gate_cases = 0
for current in (0.,-0.,1.,-0.25,float('nan')):
    for previous in (0.,-0.,1.,float('nan')):
        for index in (-1,0,42):
            for marked in (0,1):
                put(state,0x124,'B',1); put(state,0x120,'f',current)
                put(state,0x158,'f',previous); put(state,0x160,'i',index)
                put(link,0x1c,'B',marked)
                flag = C.c_uint8(marked)
                expected = lib.rs_graph_gain_drive(current,previous,index,C.byref(flag))
                drives.clear(); marks.clear(); driver(state,0,192)
                assert len(drives) == expected
                assert get(link,0x1c,'B') == flag.value
                assert marks == [1]
                if drives: assert drives == [(17,192)]
                gate_cases += 1

expression_cases = 0
for values in ([],[(.25,0,0)],[(.25,1,0)],[(.25,0,0),(.5,1,0),(.5,0,1)],[(.499,0,1)],[(.5,0,1)],[(.75,1,1)],[(float('nan'),0,1)]):
    terms = C.create_string_buffer(max(1,len(values)*24))
    params = []
    for i,(value,invert,polarity) in enumerate(values):
        param = C.create_string_buffer(0xe8); params.append(param)
        put(param,0,'f',value); put(param,0xe0,'B',1); put(param,0xe1,'B',1)
        put(terms,i*24,'B',invert); put(terms,i*24+1,'B',polarity)
        put(terms,i*24+8,'Q',pointer(param))
    put(state,0x108,'Q',pointer(terms)); put(state,0x110,'Q',pointer(terms)+len(values)*24)
    put(state,0x124,'B',0); put(state,0x160,'i',0); put(link,0x1c,'B',0)
    driver(state,0,256)
    expected = lib.rs_graph_gain_product((Term*len(values))(*(Term(*v) for v in values)),len(values))
    assert get(state,0x120,'f') == expected
    assert get(state,0x124,'B') == 1
    assert all(get(p,0xe0,'B') == 0 and get(p,0xe1,'B') == 0 for p in params)
    expression_cases += 1

# Port context backing arrays are 16-byte aligned; cache supplied in advance.
class Context(C.Structure):
    _fields_ = [('data',C.c_void_p),('channels',C.POINTER(C.POINTER(C.c_float))),('count',C.c_int),('capacity',C.c_int),('activity',C.c_float),('stamp',C.c_int),('flag',C.c_uint8)]
def context(count=2):
    samples = [(C.c_float*64)() for _ in range(count)]
    assert all(pointer(s)%16 == 0 for s in samples)
    ptrs = (C.POINTER(C.c_float)*count)(*(C.cast(s,C.POINTER(C.c_float)) for s in samples))
    ctx = Context(None,ptrs,count,count,0.,0,1)
    keep.extend([samples,ptrs,ctx]); return ctx,samples
port = C.create_string_buffer(0xd8)
cache, cache_samples = context()
C.memmove(pointer(port)+0x88,C.byref(cache),C.sizeof(cache))
# Two downstream registrations force the native port to cache completed output.
put(port,0x20,'Q',0x100); put(port,0x28,'Q',0x110)
put(port,0x80,'i',-1)
connection = C.create_string_buffer(0x20)
put(port,8,'Q',pointer(connection)); put(port,0x10,'Q',pointer(connection)+0x20)
source_vt = C.create_string_buffer(16); source = C.create_string_buffer(8)
put(source,0,'Q',pointer(source_vt)); put(connection,0,'Q',pointer(source))
put(connection,8,'i',3); put(connection,0x1c,'B',1)
port_fn = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.POINTER(Context))(base+0x4d8fc0)
activity = 1.; calls = []; recurse = False; cycle_checks = []
clock = Clock(-1,0)
def pull_source(p,index,ctxp):
    global recurse
    ctx = ctxp.contents; calls.append((index,ctx.stamp))
    if recurse:
        inner, channels = context()
        inner.stamp = ctx.stamp
        for ch in channels:
            for i in range(64): ch[i] = 9.
        assert lib.rs_graph_port_begin(C.byref(clock),ctx.stamp) == 2
        port_fn(port,0,C.byref(inner))
        assert inner.activity == 1. and all(v == 0. for ch in channels for v in ch)
        cycle_checks.append(True)
    ctx.activity = activity
    if activity != 0:
        for ch in range(ctx.count):
            for i in range(64): ctx.channels[ch][i] = (ch+1)*0.25+i/256.
source_cb = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.POINTER(Context))(pull_source)
keep.append(source_cb); put(source_vt,8,'Q',C.cast(source_cb,C.c_void_p).value)
port_cases=[]
def run(stamp, level, reentrant=False, wake=False):
    global activity,recurse
    activity = level; recurse = reentrant
    if wake: put(connection,0x1c,'B',1)
    ctx, samples = context(); ctx.stamp = stamp
    for ch in samples:
        for i in range(64): ch[i] = 7.
    action = lib.rs_graph_port_begin(C.byref(clock),stamp)
    before = len(calls)
    port_fn(port,0,C.byref(ctx))
    if action == 0: lib.rs_graph_port_end(C.byref(clock))
    assert get(connection,0x1c,'B') == lib.rs_graph_link_activity(ctx.activity)
    port_cases.append({'timestamp':stamp,'activity':ctx.activity,'source_calls':len(calls)-before,'action':action,'reentrant':reentrant})
    return ctx,samples
ctx,samples = run(64,1.)
assert len(calls) == 1 and samples[0][0] == .25
ctx,samples = run(64,1.)
assert len(calls) == 1 and samples[1][63] == .5+63/256
ctx,samples = run(128,0.)
assert len(calls) == 2 and ctx.activity == 0. and samples[0][0] == 7.
ctx,samples = run(192,1.)
assert len(calls) == 2 and ctx.activity == 0. # sleeping link is not pulled
ctx,samples = run(192,1.)
assert len(calls) == 2 and ctx.activity == 0.
ctx,samples = run(256,1.,reentrant=True,wake=True)
assert len(calls) == 3 and cycle_checks == [True] and ctx.activity == 1.
# Downstream wake propagator visits each output registration only once.
registrations = C.create_string_buffer(8)
put(registrations,0,'Q',pointer(link))
put(port,0x20,'Q',pointer(registrations)); put(port,0x28,'Q',pointer(registrations)+8)
port_drive = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int)(base+0x4da290)
drives.clear(); put(link,0x1c,'B',0)
port_drive(port,0,320); port_drive(port,0,320)
assert drives == [(17,320)] and get(link,0x1c,'B') == 1

# Gain model observer: timestamp-key notices take a different virtual slot.
notify_events = []
gain_vt = C.create_string_buffer(0x28)
stamp_cb = C.CFUNCTYPE(None,C.c_void_p,C.c_int)(lambda p,t: notify_events.append(('timestamp',t)))
notify_drive_cb = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.c_int)(lambda p,unused,t: notify_events.append(('drive',t)))
keep.extend([stamp_cb,notify_drive_cb])
put(gain_vt,0x18,'Q',C.cast(stamp_cb,C.c_void_p).value)
put(gain_vt,0x20,'Q',C.cast(notify_drive_cb,C.c_void_p).value)
put(state,0,'Q',pointer(gain_vt))
store = C.create_string_buffer(8); store_vt = C.create_string_buffer(0x40)
model_reads = []
get_stamp = C.CFUNCTYPE(C.c_float,C.c_void_p,C.c_int)(lambda p,key: model_reads.append(key) or 384.)
keep.append(get_stamp); put(store_vt,0x38,'Q',C.cast(get_stamp,C.c_void_p).value)
put(store,0,'Q',pointer(store_vt)); put(state,0xf8,'Q',pointer(store)); put(state,0x164,'i',11)
notify = C.CFUNCTYPE(None,C.c_void_p,C.c_int)(base+0x527c40)
lib.rs_graph_gain_notify.argtypes = [C.POINTER(C.c_uint8),C.c_uint8,C.c_int,C.c_int]
lib.rs_graph_gain_notify.restype = C.c_int
notify_cases = 0
for valid in (0,1):
    for input_active in (0,1):
        for changed in (11,29):
            cached = C.c_uint8(valid)
            result = lib.rs_graph_gain_notify(C.byref(cached),input_active,changed,11)
            put(state,0x124,'B',valid); put(state,0x144,'B',input_active)
            notify_events.clear(); model_reads.clear(); notify(state,changed)
            expected = [] if result == 0 else [('drive' if result == 1 else 'timestamp',384)]
            assert notify_events == expected and model_reads == [11]
            assert get(state,0x124,'B') == cached.value
            notify_cases += 1

# Gain timestamp activity callback pulls an active source at most once/stamp.
put(state,0x128,'Q',pointer(source)); put(state,0x130,'i',3)
activity_ctx, activity_samples = context()
C.memmove(pointer(state)+0x178,C.byref(activity_ctx),C.sizeof(activity_ctx))
put(state,0x168,'i',-1); put(state,0x144,'B',1)
activity_fn = C.CFUNCTYPE(None,C.c_void_p,C.c_int)(base+0x527f70)
calls.clear(); marks.clear(); recurse = False; activity = 0.
activity_fn(state,448); activity_fn(state,448); activity_fn(state,512)
assert calls == [(3,448)] and marks == [0,0] and get(state,0x144,'B') == 0
put(state,0x144,'B',1); activity = 1.
activity_fn(state,576)
assert calls == [(3,448),(3,576)] and marks == [0,0,1]

# Stable-zero gain still requests a timestamp driver. That driver pulls its
# active upstream input even when the final audio connection has gone silent.
# This distinguishes audio-root sleep from actual wet-state freezing.
# Supply an existing manager map record so the original mark helper executes
# without allocation; registration/allocation are not synthesized as evidence.
image[0x527e60:0x527e6c] = data[0x527e60:0x527e6c]
manager = C.create_string_buffer(0x30); manager_node = C.create_string_buffer(0x38)
manager_records = C.create_string_buffer(0x10)
put(manager,0x10,'Q',pointer(manager_node)); put(manager,0x20,'Q',pointer(manager_records))
put(manager_node,0x20,'i',42); put(manager_node,0x2c,'i',0)
put(state,0xd8,'Q',pointer(manager)); put(state,0x170,'B',0)
put(state,0x124,'B',1); put(state,0x125,'B',1)
put(state,0x120,'f',0.); put(state,0x158,'f',0.)
put(state,0x160,'i',42); put(state,0x168,'i',-1); put(state,0x144,'B',1)
gain_process = C.CFUNCTYPE(None,C.c_void_p,C.c_int,C.POINTER(Context))(base+0x528120)
zero_ctx, zero_samples = context(); zero_ctx.stamp = 640
calls.clear(); marks.clear(); activity = 1.
gain_process(state,0,C.byref(zero_ctx))
assert calls == [(3,640)] and zero_ctx.activity == 0. and get(manager_records,0,'B') == 1
assert get(state,0x144,'B') == 1 and get(state,0x158,'f') == 0.
# The zero-activity context retains source samples: zero is metadata here.
assert zero_samples[0][0] == .25
activity_fn(state,704); activity_fn(state,768)
assert calls == [(3,640),(3,704),(3,768)] and get(manager_records,0,'B') == 1
zero_gain_driver_pulls = len(calls)
activity = 0.
activity_fn(state,832)
assert calls[-1] == (3,832) and get(manager_records,0,'B') == 0
assert get(state,0x144,'B') == 0
activity_fn(state,896)
assert len(calls) == 4 and get(manager_records,0,'B') == 0

# Compare native cAudioConnectionGain::process (0x528120) 64-frame 2-sample-step
# ramp against rs_graph_gain_conn_process64 across 7 sample rates (1->0 and 0->1).
class GainConn(C.Structure):
    _fields_ = [('previous',C.c_float),('coeff',C.c_float),('driver_index',C.c_int),('silent_start',C.c_uint8),('driver_marked',C.c_uint8)]
lib.rs_graph_gain_conn_prepare.argtypes = [C.POINTER(GainConn),C.c_float,C.c_int]
lib.rs_graph_gain_conn_prepare.restype = C.c_int
lib.rs_graph_gain_conn_reset.argtypes = [C.POINTER(GainConn),C.c_float]
lib.rs_graph_gain_conn_process64.argtypes = [C.POINTER(GainConn),C.c_float,C.c_float,C.POINTER(C.c_float),C.POINTER(C.c_float)]
lib.rs_graph_gain_conn_process64.restype = C.c_float
ramp_batches = 0
for rate in (32000.,44100.,48000.,88200.,96000.,176400.,192000.):
    for start_g, end_g in ((1.,0.),(0.,1.),(1.,0.25)):
        gc = GainConn()
        assert lib.rs_graph_gain_conn_prepare(C.byref(gc),rate,42) == 1
        lib.rs_graph_gain_conn_reset(C.byref(gc),start_g)
        put(state,0x15c,'f',gc.coeff)
        put(state,0x158,'f',start_g)
        put(state,0x124,'B',1); put(state,0x125,'B',1)
        put(state,0x160,'i',42); put(state,0x168,'i',-1); put(state,0x144,'B',1)
        put(manager_records,0,'B',0)
        stamp = 1000
        for step, target_g in enumerate((start_g, end_g, end_g, end_g, end_g)):
            put(state,0x120,'f',target_g)
            r_ctx, r_samples = context(); r_ctx.stamp = stamp + step * 64
            cl = (C.c_float*64)(*(0.25 + i/256. for i in range(64)))
            cr = (C.c_float*64)(*(0.50 + i/256. for i in range(64)))
            # Source callback writes 0.25 / -0.5 with activity 1.0
            activity = 1.
            gain_process(state,0,C.byref(r_ctx))
            c_act = lib.rs_graph_gain_conn_process64(C.byref(gc),target_g,1.,cl,cr)
            assert math.isnan(r_ctx.activity) == math.isnan(c_act) and r_ctx.activity == c_act
            assert get(state,0x158,'f') == gc.previous
            assert get(manager_records,0,'B') == gc.driver_marked
            if c_act != 0.:
                for k in range(64):
                    assert struct.pack('<f',r_samples[0][k]) == struct.pack('<f',cl[k])
                    assert struct.pack('<f',r_samples[1][k]) == struct.pack('<f',cr[k])
            ramp_batches += 1

report = {'binary_sha256' :sha,'native_gain_driver':'0x528000','native_port_process':'0x4d8fc0','gain_gate_cases':gate_cases,'gain_expression_cases':expression_cases,'gain_observer_cases':notify_cases,'gain_ramp_batches_bitwise':ramp_batches,'port_drive_dedup_checks':1,'gain_activity_sleep_wake_checks':4,'stable_zero_gain_upstream_pulls':zero_gain_driver_pulls,'stable_zero_manager_original_helper':True,'port_cases':port_cases,'reentrant_zero_active_checks':len(cycle_checks),'passed':True,'limits':'Synthetic source callbacks and model getter; mark callback substituted except stable-zero and ramp cases, which execute original manager update with a supplied existing map record. Gain driver/process/observer/activity and port process/drive are original instructions. Stable-zero follow-up manually invokes the original timestamp callback as the engine driver list would. No original Store, graph constructor, whole-plugin bypass or wet-state lifetime exercised.'}
text = json.dumps(report,indent=2)+'\n'
if args.output: args.output.write_text(text)
print(text,end='')
