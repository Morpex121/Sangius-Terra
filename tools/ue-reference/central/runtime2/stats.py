from pathlib import Path
import math, csv, sys, json, statistics, re
base=Path(sys.argv[1])
def check(cond):
    if not cond:
        raise ValueError(str(path))

for path in sorted(base.glob(sys.argv[2] if len(sys.argv)>2 else "Bench-*[0-9].csv")):
    tag=path.stem
    height=int(tag.split("-")[1])
    width={720:1280,1080:1920}[height]
    log=path.with_suffix(".log").read_text(encoding="utf-8-sig")
    check(all(s in log for s in ("PLAYABLE TerraLab director ready","Chosen D3D12 Adapter Id = 0","RTX 3060 Laptop GPU","Capture Ended")))
    lines=path.read_text(encoding="utf-8-sig").splitlines()
    check(len(lines)==483 and "[HasHeaderRowAtEnd],1" in lines[-1])
    check(f"[systemresolution.resx],{width}," in lines[-1] and f"[systemresolution.resy],{height}," in lines[-1])
    columns=lines[-2].split(",")
    rows=[line.split(",") for line in lines[241:481]]
    check(all(len(row)<=len(columns) for row in rows))
    info={"tag":tag}
    for key in ("GameThreadTime","RenderThreadTime","GPUTime","FrameTime"):
        a=sorted(float(row[columns.index(key)]) for row in rows)
        check(min(a)>0 and all(map(math.isfinite,a)))
        info[key]=[a[math.ceil(p*len(a))-1] for p in (.5,.95,.99)]
    info["fps"]=round(1000/statistics.mean(a),2)
    info["hitches"]=[sum(v>t for v in a) for t in (33.3,50,100)]
    info["max_ms"]=max(a)
    with (base/(tag+"-memory.csv")).open(encoding="utf-8-sig") as f:
        samples=list(csv.DictReader(f))
    info["peak_ws_MiB"]=round(max(int(r["workingBytes"]) for r in samples)/2**20)
    info["peak_device_MiB"]=max(int(r["gpuDeviceUsedMiB"]) for r in samples)
    print(json.dumps(info))
