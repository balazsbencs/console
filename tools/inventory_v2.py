#!/usr/bin/env python3
"""Evaluate shipped v2 configuration declarations using a bounded Lua host shim.

Requires lupa (tested2.6); no original native plugin/ModelStore executes.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
try:
    from lupa.lua51 import LuaRuntime, lua_type
except ImportError:
    sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'analysis/toolchain/lua-python'))
    from lupa.lua51 import LuaRuntime, lua_type
from unpack_xpak import catalog, decode_stream
ROOT=Path(__file__).resolve().parents[1]

def inventory(target):
    lua=LuaRuntime(unpack_returned_tuples=True);loaded={};sources={}
    archive=next(target.rglob('Sounds.xpak'));data=archive.read_bytes();entries={e['name']:e for e in catalog(data)}
    def source(name):
        for folder in ('Resources','LuaSystem'):
            p=target/folder/name
            if p.is_file():return p.read_text(),str(p.relative_to(target))
        e=entries[name];return decode_stream(data[e['offset']:e['offset']+e['size']]).decode(),f'Sounds.xpak/{name}'
    def include(name):
        if name=='Utils.lua':return None
        if name in loaded:return loaded[name]
        text,origin=source(name);sources[origin]=hashlib.sha256(text.encode()).hexdigest()
        result=lua.execute(text);loaded[name]=result;return result
    lua.globals().INCLUDE=include
    lua.execute('''
    unpack=unpack or table.unpack
    math.pow=function(a,b) return a^b end
    globalModel={meta={}}; m={ProductId="RC20v2 inventory context"}
    function bool(v) return v~=nil and v~=false and v~=0 end
    function assertTable(v) if type(v)=='table' then return v else return {defaultValue=v} end end
    function deepcopy(v) if type(v)~='table' then return v end local t={} for k,x in pairs(v) do t[k]=deepcopy(x) end return t end
    function mergeTables(...) local t={} for _,s in ipairs({...}) do for k,v in pairs(s) do t[k]=v end end return t end
    function findInArray(a,p) for i,v in ipairs(a) do if p(v) then return i,v end end end
    function FromDecibel(x) return 10^(x/20) end
    ''')
    include('MathUtils.lua')
    include('TableUtils.lua')
    model,_=source('Model.lua');lua.execute(model[model.index('function createBoolOptionSpec'):model.index('local makroCount')])
    include('RC20v2_Config.lua')
    def convert(v):
        if lua_type(v)=='table':
            keys=list(v.keys())
            if keys and all(isinstance(k,int) for k in keys) and set(keys)==set(range(1,len(keys)+1)):
                return [convert(v[i]) for i in range(1,len(keys)+1)]
            return {str(k):convert(v[k]) for k in keys}
        if lua_type(v)=='function':return {'unresolved':'Lua function'}
        return v
    config=convert(lua.globals().Config)
    automation=convert(include('RC20v2_AutomationConfig.lua').getAutomationList())
    return dict(lua_version=str(lua.eval('_VERSION')),scope='Executed shipped Config/FxModules declaration expansion in Lua with explicit pure helper shim; not original ModelStore/constructor runtime.',sources=sources,config=config,automation=automation)

if __name__=='__main__':
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--target',type=Path,default=ROOT/'analysis/rc20-v2.0.1.z8GKU5');ap.add_argument('--output',type=Path,default=ROOT/'docs/re/v2-feature-inventory.json');a=ap.parse_args()
    r=inventory(a.target);a.output.write_text(json.dumps(r,indent=2,sort_keys=True)+'\n');print('Wrote',a.output)
