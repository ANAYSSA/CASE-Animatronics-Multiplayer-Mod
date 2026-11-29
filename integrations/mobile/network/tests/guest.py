"""Join an actual CASE LAN host with a native test client and report its captured state."""
import argparse
import ctypes
import json
import time
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--library", required=True, type=Path)
p.add_argument("--address", default="127.0.0.1")
p.add_argument("--port", type=int, default=47772)
p.add_argument("--name", default="Interop guest")
p.add_argument("--password", default="")
p.add_argument("--seconds", type=int, default=30)
p.add_argument("--command", help="optional game command string sent once, after the host starts")
p.add_argument("--world-out", type=Path, help="write the last received world snapshot")
args = p.parse_args()
api = ctypes.CDLL(str(args.library.resolve()))
api.case_net_new.argtypes=[]; api.case_net_new.restype=ctypes.c_uint64
api.case_net_call.argtypes=[ctypes.c_uint64,ctypes.c_char_p]; api.case_net_call.restype=ctypes.c_void_p
api.case_net_next.argtypes=[ctypes.c_uint64]; api.case_net_next.restype=ctypes.c_void_p
api.case_net_free.argtypes=[ctypes.c_void_p]; api.case_net_free.restype=None
api.case_net_close.argtypes=[ctypes.c_uint64]; api.case_net_close.restype=None

def read(ptr):
    if not ptr: return None
    try: return json.loads(ctypes.string_at(ptr))
    finally: api.case_net_free(ptr)

handle=api.case_net_new()
def call(**request):
    response = read(api.case_net_call(handle,json.dumps(request).encode()))
    if not response["ok"]: raise RuntimeError(response["error"])
    return response["state"]

try:
    call(op="join",address=args.address,port=args.port,name=args.name,password=args.password)
    deadline=time.monotonic()+args.seconds
    snapshots=0; last_world=None; sent=False; connected=False
    while time.monotonic()<deadline:
        e=read(api.case_net_next(handle))
        if not e:
            time.sleep(.02)
            continue
        if e["kind"]=="changed":
            s=call(op="state",brief=True)
            print(json.dumps(s,ensure_ascii=False),flush=True)
            connected |= s["connected"]
            if not s["connected"] and not s["connecting"]: break
            if s["started"] and args.command and not sent:
                call(op="command",data=args.command);sent=True
        elif e["kind"]=="world":
            snapshots+=1;last_world=e.get("data","")
            if snapshots==1:
                print(f"First world snapshot received ({len(last_world.encode())} bytes)",flush=True)
    if args.world_out and last_world is not None: args.world_out.write_text(last_world)
    print(f"Completed with {snapshots} world snapshots; command sent={sent}")
    if not connected or (args.world_out and last_world is None): raise SystemExit(1)
finally: api.case_net_close(handle)
