"""Audit one isolated 480-frame Development D3D12 CSV per evidence folder."""
import csv,math,json,re,statistics,sys
from pathlib import Path

def need(ok,message):
    if not ok: raise ValueError(message)

def describe(path):
    log,=path.glob("Bench-*.log")
    tag=log.stem
    height=int(tag.split("-")[1])
    width={720:1280,1080:1920}[height]
    mode=tag.split("-")[2]
    text=log.read_text(encoding="utf-8-sig")
    for marker in ["Chosen D3D12 Adapter","RTX 3060 Laptop GPU","Capture Ended"]:
        need(marker in text,marker)
    need(not re.search("Ensure condition failed|Fatal error:|Unhandled Exception",text),tag)
    lab="PLAYABLE TerraLab director ready" in text
    need(lab==(mode!="Empty") and (lab or "Bringing World /Engine/Maps/Entry" in text),tag)
    need(("SMS_STEP " in text)==(mode=="StandBench"),tag)
    need("exit=0 " in (path/"exit.txt").read_text(encoding="utf-8-sig"),tag)
    raw=log.with_suffix(".csv").read_text(encoding="utf-8-sig").splitlines()
    need(len(raw)==483 and "[HasHeaderRowAtEnd],1" in raw[-1],len(raw))
    need(f"[systemresolution.resx],{width}," in raw[-1] and f"[systemresolution.resy],{height}," in raw[-1],tag)
    header=raw[-2].split(",")
    frames=[line.split(",") for line in raw[241:481]]
    stats={}
    for name in ("GameThreadTime","RenderThreadTime","GPUTime","FrameTime"):
        values=sorted(float(row[header.index(name)]) for row in frames)
        need(all(math.isfinite(x) and x>0 for x in values),name)
        stats[name]=[values[math.ceil(q*len(values))-1] for q in (.5,.95,.99)]
    with (path/(tag+"-memory.csv")).open(encoding="utf-8-sig") as f:
        samples=list(csv.DictReader(f))
    return dict(tag=tag,ms=stats,mean_fps=1000/statistics.mean(values),
        max_ms=max(values),hitches=[sum(v>k for v in values) for k in (33.3,50,100)],
        load_s=float(re.search(r"Took ([\d.]+) seconds to LoadMap",text)[1]),
        init_s=float(re.search(r"Engine Initialization\) Total time: ([\d.]+)",text)[1]),
        wall_s=float(re.search(r"duration=([\d.]+)",(path/"exit.txt").read_text(encoding="utf-8-sig"))[1]),
        ram_MiB=max(int(x["workingBytes"]) for x in samples)/2**20,
        vram_device_MiB=max(int(x["gpuDeviceUsedMiB"]) for x in samples))
if __name__=="__main__":
    need(len(sys.argv)>1,"no captures")
    for directory in sys.argv[1:]:
        print(json.dumps(describe(Path(directory)),allow_nan=False))
