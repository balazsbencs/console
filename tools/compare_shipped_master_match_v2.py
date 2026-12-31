#!/usr/bin/env python3
"""Execute shipped Lua5.1 Match method, compare C control calculation."""
import argparse,ctypes as C,hashlib,json,random,sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'analysis/toolchain/lua-python'))
from lupa.lua51 import LuaRuntime
class State(C.Structure):
 _fields_=[(x,C.c_double) for x in ('held','readout','output_db','gone_time','unlock_time')]+[(x,C.c_bool) for x in ('gated','has_measurement','has_output','has_gone','locked','reset_requested')]
def compare(source,library):
 lua=LuaRuntime();lua.execute('createInstanceWithModelContext=function() end; m={}; cpp={}; clamp=function(x) return math.min(1,math.max(0,x)) end; function cpp:getScaled(_,_) return (m.OutGain_Unscaled*36)-18 end; function cpp:unscaleValue(_,x,_) return (x+18)/36 end')
 lua.execute(source.read_text());lua.execute('object=setmetatable({},{__index=Handler.cLoudnessBalance}); function object:resetMeasurement(x) resetSeen=x end')
 lib=C.CDLL(str(library.resolve()));lib.rs_master_match_v2_init.argtypes=[C.POINTER(State)]
 lib.rs_master_match_v2_apply.argtypes=[C.POINTER(State)]+[C.c_double]*5+[C.POINTER(C.c_double)];lib.rs_master_match_v2_apply.restype=C.c_bool
 rng=random.Random(44);worst=0
 for case in range(4096):
  db=rng.uniform(-18,18);magnitude=rng.choice((0,.01,.1,.25,.5,1));diff=rng.uniform(-12,12)
  s=State();lib.rs_master_match_v2_init(C.byref(s));s.has_measurement=True;s.held=diff;out=C.c_double()
  assert lib.rs_master_match_v2_apply(C.byref(s),7,magnitude,db,-18,18,C.byref(out))
  lua.globals().m.OutGain_Unscaled=(db+18)/36;lua.globals().m.MasterMacroScaler=magnitude
  lua.globals().object.match(lua.globals().object,diff)
  native=lua.globals().m.OutGain_Unscaled*36-18
  worst=max(worst,abs(native-out.value));assert abs(native-out.value)<1e-12
  assert lua.globals().resetSeen and s.reset_requested and s.locked and not s.has_measurement
  assert not lib.rs_master_match_v2_apply(C.byref(s),8,magnitude,out.value,-18,18,C.byref(out))
 return dict(source=str(source),source_sha256=hashlib.sha256(source.read_bytes()).hexdigest(),lua_version=lua.eval('_VERSION'),cases=4096,max_absolute_error=worst,tolerance=1e-12,scope='Executes shipped cLoudnessBalance:match against C apply formula, clamps output physical range -18..18, verifies one-shot lock/reset. GUI event helper is source reconstruction; native peak/presence DSP, GUI idle scheduling and envelope smoothing remain integration obligations.')
if __name__=='__main__':
 p=argparse.ArgumentParser();p.add_argument('source',type=Path);p.add_argument('library',type=Path);p.add_argument('--output',type=Path);a=p.parse_args();r=compare(a.source,a.library)
 if a.output:a.output.write_text(json.dumps(r,indent=2)+'\n')
 print(json.dumps(r,indent=2))
