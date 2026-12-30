"""Offline processor integration. Only synthetic local inputs, silent audio and temporary directories."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
import zipfile
from PIL import Image
import pymupdf as fitz

parser=argparse.ArgumentParser()
parser.add_argument("root",type=Path,help="folder containing the Components directory and YFBoxTools.exe")
parser.add_argument("--scratch",type=Path,default=Path(tempfile.gettempdir()))
parser.add_argument("--ocr",action="store_true")
parser.add_argument("--probe",type=Path)
parser.add_argument("--logs",type=Path)
args=parser.parse_args()
repo=Path(__file__).resolve().parents[1]
base=args.root.resolve()
py=base/"Components"/"Runtime"/"python.exe"
extra=base/"ExtraComponents"
separate=(extra/"manifest.json").is_file()
ff=(extra if separate else base/"Components")/"Media"/"ffmpeg.exe"
worker=repo/"engine"/"worker.py"
first=repo/"samples"/"试卷 01.png"
second=repo/"samples"/"试卷 02.jpg"
events=[]
errors=[]

def check(cond,why):
    if not cond:
        raise RuntimeError(why)

def digest(p):
    return hashlib.sha256(p.read_bytes()).hexdigest()

def task(root,op,inputs,expect_fail=False,**cfg):
    here=root/("case-"+str(len(events)+1))
    out=here/"out"
    out.mkdir(parents=True)
    job={"op":op, "inputs":[str(p) for p in inputs],**cfg}
    hashes=list(map(digest,inputs))
    (here/"request.json").write_text(json.dumps(job,ensure_ascii=False),"utf8")
    start=time.monotonic()
    cmd=[str(py),"-I","-B","-X","utf8",str(worker)]
    if separate:
        cmd.append("--extra-components")
    if op in ("zip","unzip","ocr"):
        cmd=[str(base/"YFBoxTools.exe"),"--"+op]
        if op=="ocr" and not args.ocr: return []
    proc=subprocess.run(cmd,cwd=here,timeout=90,capture_output=True)
    elapsed=round(time.monotonic()-start,3)
    files=sorted(out.iterdir())
    passed=(proc.returncode!=0 if expect_fail else proc.returncode==0 and bool(files))
    check(list(map(digest,inputs))==hashes,"original changed in "+op)
    event={"op":op,"reject":expect_fail,"passed":passed,"seconds":elapsed,"bytes":sum(p.stat().st_size for p in files)}
    events.append(event)
    if not passed:
        print("FAIL",op,(here/"error.txt").read_text("utf8") if (here/"error.txt").is_file() else "",
              proc.stderr.decode("utf8","replace")[-450:],flush=True)
        errors.append(op)
        return []
    print("PASS",op,"expected rejection" if expect_fail else [p.name for p in files[:3]],elapsed,flush=True)
    return files

def main(root):
    def run(op,inputs,**params):return task(root,op,inputs,**params)
    originals=[first,second]
    for fmt in ("webp","avif","tiff","gif","jpg","png","bmp"):
        files=run("image-"+fmt,[first],edge=480,quality=84,rotate=90)
        if files:
            with Image.open(files[0]) as img:
                check(max(img.size)<=480 and img.width>img.height,"picture size or rotation")
                img.load()
    heif=root/"相册 01.heic"
    subprocess.run([py,"-I","-B","-c",
        "import sys;from pathlib import Path;sys.path.append(str(Path(sys.executable).resolve().parents[2]/'ExtraComponents'/'Runtime'/'Lib'/'site-packages'));"
        "from PIL import Image;import pillow_heif;pillow_heif.register_heif_opener();Image.new('RGB',(148,110),(30,94,195)).save(sys.argv[1],format='HEIF')",
        str(heif)],check=True,timeout=40)
    files=run("image-png",[heif])
    if files:
        with Image.open(files[0]) as img: check(img.size==(148,110),"HEIF")
    run("stitch",originals,edge=840)
    run("scan",originals,edge=900)
    exam=run("exam",originals,number=True,deskew=False,name="课堂材料")
    if exam:
        with fitz.open(exam[0]) as doc:
            check(len(doc)==2 and "1 / 2" in doc[0].get_text(),"numbered PDF")
            check(abs(doc[0].rect.height-842)<1,"A4")
        mixed=run("merge",[exam[0],first],pages="3,2,1",name="顺序合并")
        if mixed:
            with fitz.open(mixed[0]) as doc: check(len(doc)==3 and "1 / 2" in doc[2].get_text(),"page order")
        run("pages",exam,pages="1,2,3",expect_fail=True)
        run("pages",exam,pages="2")
        run("split",exam,pages="2-1")
        run("pdf-rotate",exam,rotate=90)
        run("pdf-text",exam)
        run("pdf-small",exam,dpi=100,quality=68)
        run("pdf-optimize",exam)
        run("pdf-png",exam,pages="2",dpi=120)
        run("pdf-jpg",exam,pages="1",dpi=120)
        if args.ocr:
            result=run("pdf-ocr",exam,pages="1")
            if result:check("物理" in result[0].read_text("utf8"),"PDF OCR")
    if args.ocr:
        result=run("ocr",originals)
        if result: check("物理" in result[0].read_text("utf8"),"system OCR")
    packed=run("zip",originals,groups=["试卷","试卷"],number=True,name="作业")
    if packed:
        with zipfile.ZipFile(packed[0]) as archive:
            check(archive.namelist()[0].startswith("试卷/01 "),"group/numeric ZIP")
        plain=run("unzip",packed)
        if plain: check(list(map(digest,plain))==list(map(digest,originals)),"zip roundtrip")
    bad=root/"非法目录.zip"
    for leaf in ("../leave.txt","C:/side.txt","user/file.cmd"):
        with zipfile.ZipFile(bad,"w") as out:out.writestr(leaf,b"data")
        run("unzip",[bad],expect_fail=True)
        run("extract7",[bad],expect_fail=True)
    seven=run("pack7",originals)
    if seven:
        results=run("extract7",seven)
        if results:check(list(map(digest,results))==list(map(digest,originals)),"7z roundtrip")
    video=root/"静音色卡.mp4"
    subprocess.run([ff,"-v","error","-f","lavfi","-i","testsrc2=size=320x240:rate=12:duration=1.5",
                    "-f","lavfi","-i","anullsrc=r=44100:cl=stereo:d=1.5","-threads","2","-c:v","libx264","-c:a","aac","-shortest",video],
                   check=True,timeout=60)
    for op in ("video-small","video-mp4","video-mov","video-mkv","video-webm","video-gif","frame",
               "audio-mp3","audio-wav","audio-m4a","audio-aac","audio-flac","audio-ogg","audio-opus"):
        made=run(op,[video],seconds=1,edge=240,bitrate=128)
        if made:
            subprocess.run([ff,"-v","error","-xerror","-i",made[0],"-t","0.5","-f","null","-"],check=True,timeout=15)
            if args.probe:
                info=json.loads(subprocess.check_output([args.probe,"-v","error","-of","json","-show_streams",made[0]]))
                streams=[o["codec_type"] for o in info["streams"]]
                check(("audio" if op.startswith("audio") else "video") in streams,op+" missing stream")
    run("frame",[video],offset=3600,expect_fail=True)
    print("Summary",len(events),"cases",len(errors),"failures",errors)
    if errors: raise SystemExit(1)

if __name__=="__main__":
    try:
        with tempfile.TemporaryDirectory(dir=args.scratch) as td:
            main(Path(td).resolve())
    finally:
        if args.logs:
            args.logs.write_text(json.dumps(events,ensure_ascii=False,indent=2),"utf-8")
