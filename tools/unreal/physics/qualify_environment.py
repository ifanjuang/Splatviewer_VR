"""No installation or changes to the active environment. Run in an isolated venv."""
import argparse
import importlib.metadata as md
import json
import platform
import sys
import traceback

def probe(backend):
    result={"backend":backend,"python":sys.version,"platform":platform.platform(),
            "status":"failed","packages":{}}
    try:
        for name in ("newton","warp-lang","torch","kaolin","numpy"):
            try: result["packages"][name]=md.version(name)
            except md.PackageNotFoundError: pass
        if backend=="newton":
            import warp as wp
            import newton
            wp.init()
            device=wp.get_device("cuda:0")
            a=wp.array([1.,2.,3.],dtype=wp.float32,device=device)
            wp.synchronize_device(device)
            if a.numpy().tolist()!=[1.,2.,3.]:
                raise RuntimeError("Warp device round-trip failed")
            result["gpu"]=str(device)
            result["vbd_available"]=callable(newton.solvers.SolverVBD)
            if not result["vbd_available"]:
                raise RuntimeError("VBD missing")
        else:
            import torch
            import kaolin
            from kaolin.physics.simplicits import rkpm
            if not torch.cuda.is_available():
                raise RuntimeError("CUDA unavailable")
            a=torch.arange(3,device="cuda")
            if a.square().cpu().tolist()!=[0,1,4]:
                raise RuntimeError("Torch device calculation failed")
            torch.cuda.synchronize()
            result["gpu"]=torch.cuda.get_device_name(0)
            result["torch_cuda"]=torch.version.cuda
            result["rkpm_module"]=rkpm.__name__
        result["status"]="capability_pass"
    except Exception:
        result["error"]=traceback.format_exc()
    return result

if __name__=="__main__":
    p=argparse.ArgumentParser()
    p.add_argument("backend",choices=("newton","freeform"))
    r=probe(p.parse_args().backend)
    print(json.dumps(r,indent=2))
    sys.exit(0 if r["status"]=="capability_pass" else 1)
