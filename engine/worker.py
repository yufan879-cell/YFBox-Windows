"""YF box optional, offline file processors. Called in a new private working directory."""
import io
import json
import math
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import warnings

ROOT = Path.cwd()
OUT = ROOT / "out"
MAX_PAGES = 300
MAX_IMAGES = 200
MAX_PIXELS = 48_000_000
MAX_BYTES = 2 * 1024**3
IMAGE_KINDS = {"png","jpg","jpeg","bmp","tif","tiff","webp","gif","heif","heic","avif","ico"}
BAD_EXT = {"lnk","url","website","library-ms","search-ms","scf","cmd","bat","dll","exe","com","vbs","ps1","js","jse","scr","reg","hta","msi","wsf"}

class Failure(Exception):
    pass

def require(test, message):
    if not test:
        raise Failure(message)

def safe_name(s):
    return (isinstance(s, str) and 0 < len(s) <= 192 and not s.endswith((".", " "))
            and not re.search(r'[\\/:*?"<>|\x00-\x1f\u202a-\u202e\u2066-\u2069]', s)
            and not re.match(r"(?i)^(con|prn|aux|nul|conin\$|conout\$|com[1-9¹²³]|lpt[1-9¹²³]) *(\.|$)", s))

def ext(p):
    return p.suffix[1:].lower()

def output(stem, suffix, seen=None):
    if suffix and stem.lower().endswith("." + suffix.lower()):
        stem = stem[:-(len(suffix)+1)]
    candidate = stem + ("."+suffix if suffix else "")
    require(safe_name(candidate),"文件名无效或过长。")
    path = OUT / candidate
    i = 2
    while path.exists() or (seen is not None and path.name.casefold() in seen):
        path = OUT / (stem + " (" + str(i) + ")" + ("."+suffix if suffix else ""))
        i += 1
    if seen is not None:
        seen.add(path.name.casefold())
    return path

def integer(job, key, fallback, low, high):
    try:
        value = int(job.get(key, fallback))
    except (ValueError, TypeError, AttributeError):
        raise Failure("处理参数无效。")
    require(low <= value <= high, "参数超出支持范围。")
    return value

def size_ok(w, h):
    require(0 < w <= 32000 and 0 < h <= 32000 and w*h <= MAX_PIXELS,
            "图片超出上限。单边最大 32000 像素，最多 4800 万像素。")

def progress(done, total):
    p = ROOT / "progress"
    try:
        p.write_text(str(done)+"/"+str(total),encoding="ascii")
    except OSError:
        pass

def photos():
    from PIL import Image
    Image.MAX_IMAGE_PIXELS = MAX_PIXELS
    warnings.filterwarnings("error", category=Image.DecompressionBombWarning)
    return Image

def load_image(path, max_edge=0):
    from PIL import ImageOps
    Image = photos()
    if ext(path) in {"heic","heif"}:
        import pillow_heif
        pillow_heif.register_heif_opener()
    with Image.open(path,formats=["PNG","JPEG","BMP","TIFF","GIF","WEBP","AVIF","ICO"]+
                               (["HEIF"] if ext(path) in {"heic","heif"} else [])) as img:
        size_ok(*img.size)
        if max_edge and img.format=="JPEG":
            img.draft("RGB", (max_edge,max_edge))
        img.seek(0)
        pic = ImageOps.exif_transpose(img)
        if max_edge:
            pic.thumbnail((max_edge,max_edge),Image.Resampling.LANCZOS)
        has_alpha = "A" in pic.getbands() or "transparency" in pic.info
        final = pic.convert("RGBA" if has_alpha else "RGB")
        final.info.clear()
        return final

def matte(img):
    if img.mode == "RGBA":
        flat = photos().new("RGB", img.size, "white")
        flat.paste(img, mask=img.getchannel("A"))
        return flat
    if img.mode == "RGB":
        return img
    return img.convert("RGB")

def save_photo(img, path, quality=88):
    kind = ext(path)
    if kind in {"jpg","jpeg","bmp"}:
        img=matte(img)
    if kind in {"jpg","jpeg"}:
        img.save(path, "JPEG",quality=quality,subsampling=0 if quality>=90 else 2)
    elif kind=="webp":
        img.save(path,"WEBP",quality=quality,method=4)
    elif kind=="avif":
        img.save(path,"AVIF",quality=quality,speed=7,max_threads=3)
    elif kind in ("tif","tiff"):
        img.save(path,"TIFF",compression="tiff_lzw")
    elif kind=="gif":
        img.save(path,"GIF",optimize=True)
    else:
        require(kind in {"png","bmp"},"不支持此图片输出格式。")
        img.save(path,kind.upper())

def skew_angle(gray):
    # Search for the strongest horizontal text projection on a small preview.
    from PIL import ImageOps
    small=gray.copy()
    small.thumbnail((490,490))
    mono=ImageOps.autocontrast(small).point(lambda p:255 if p<145 else 0)
    if mono.histogram()[255] < 45:
        return 0.
    def score(angle):
        test=mono.rotate(angle,expand=False,fillcolor=0)
        columns=test.resize((1,test.height),resample=photos().Resampling.BOX).tobytes()
        return sum((a-b)**2 for a,b in zip(columns,columns[1:]))
    start=score(0)
    best=max(((score(i/2),i/2) for i in range(-14,15)),key=lambda pair:pair[0])
    return best[1] if best[0] > start*1.08 else 0.

def scan(img, job):
    from PIL import ImageOps,ImageFilter
    img=matte(img)
    gray=ImageOps.grayscale(img)
    if job.get("deskew", True):
        angle=skew_angle(gray)
        if angle:
            a=math.radians(abs(angle))
            size_ok(math.ceil(math.cos(a)*img.width+math.sin(a)*img.height)+2,
                    math.ceil(math.cos(a)*img.height+math.sin(a)*img.width)+2)
            img=img.rotate(angle,photos().Resampling.BICUBIC,expand=True,fillcolor="white")
            gray=ImageOps.grayscale(img)
    if job.get("trim", True):
        mask=gray.point(lambda x:255 if x<212 else 0)
        box=mask.getbbox()
        if box:
            x,y,r,b=box
            pad=max(18,int(.022*max(img.size)))
            # Retain margins, notes and page numbers. Never trim sparse pages to one small mark.
            if (r-x)*(b-y) >= .18*img.width*img.height:
                box=(max(0,x-pad),max(0,y-pad),min(r+pad,img.width),min(b+pad,img.height))
                img=img.crop(box)
                gray=gray.crop(box)
    if job.get("white",True):
        clean=ImageOps.autocontrast(gray,cutoff=(0,1)).point(lambda x: min(255,round(x*1.08)))
        return clean.filter(ImageFilter.UnsharpMask(radius=1,percent=82,threshold=5))
    return img

def render_image_ops(inputs, op, job):
    require(len(inputs)<=MAX_IMAGES and all(ext(p) in IMAGE_KINDS for p in inputs),
            "请选择不超过 200 张支持的图片。")
    limit=integer(job,"edge",0,0,10000)
    quality=integer(job,"quality",88,10,100)
    base=job.get("name","")
    Images=photos()
    if op=="stitch":
        require(2<=len(inputs)<=80,"拼图需要 2 到 80 张图片。")
        vertical=not job.get("horizontal",False)
        sizes=[]
        for p in inputs:
            img=load_image(p,limit or 2600)
            sizes.append(img.size)
            img.close()
        w=max(a for a,b in sizes) if vertical else sum(a for a,b in sizes)
        h=sum(b for a,b in sizes) if vertical else max(b for a,b in sizes)
        size_ok(w,h)
        canvas=Images.new("RGB",(w,h),"white")
        pos=0
        for i,p in enumerate(inputs):
            pic=matte(load_image(p,limit or 2600))
            canvas.paste(pic,((w-pic.width)//2,pos) if vertical else (pos,(h-pic.height)//2))
            pos+=pic.height if vertical else pic.width
            progress(i+1,len(inputs))
        save_photo(canvas,output(base or "拼接长图","png"))
        return
    for i,p in enumerate(inputs):
        img=load_image(p,limit)
        if op=="scan":
            img=scan(img,job)
            suffix="png"
        else:
            suffix=op.removeprefix("image-")
        if job.get("rotate"):
            angle=integer(job,"rotate",0,0,270)
            require(angle in (0,90,180,270),"旋转角度错误。")
            img=img.rotate(-angle,expand=True)
        name=(base if len(inputs)==1 else base+" "+str(i+1).zfill(2)) if base else p.stem
        if job.get("dated",False):
            name=time.strftime("%Y%m%d",time.localtime(p.stat().st_mtime))+"-"+str(i+1).zfill(3)
        save_photo(img,output(name,suffix),quality)
        img.close()
        progress(i+1,len(inputs))

def order(text,total):
    require(total>0 and total<=MAX_PAGES,"页数超过上限，单个任务最多 300 页。")
    text=(text or "").replace("，",",").strip()
    if not text:
        return list(range(total))
    result=[]
    for token in text.split(","):
        m=re.fullmatch(r"\s*([1-9]\d{0,3})(?:\s*-\s*([1-9]\d{0,3}))?\s*",token)
        require(m,"页码示例为 3,1-2,5，不能留空或输入 0。")
        a=int(m[1])
        b=int(m[2] or a)
        require(max(a,b)<=total,"指定的页码超出了文件总页数。")
        step=1 if b>=a else -1
        result.extend(k-1 for k in range(a,b+step,step))
        require(len(result)<=MAX_PAGES,"选取页数超过上限。")
    return result

def page_numbers(writer):
    from pypdf.generic import NameObject as N,DictionaryObject as D,DecodedStreamObject,ArrayObject
    font=D({N("/Type"):N("/Font"),N("/Subtype"):N("/Type1"),N("/BaseFont"):N("/Helvetica")})
    ref=writer._add_object(font)
    count=len(writer.pages)
    for i,page in enumerate(writer.pages):
        if page.rotation:
            page.transfer_rotation_to_content()
        resources=page.setdefault(N("/Resources"),D()).get_object()
        fonts=resources.setdefault(N("/Font"),D()).get_object()
        key="/YFBoxNum"
        while key in fonts:
            key+="N"
        fonts[N(key)]=ref
        box=page.cropbox
        x=(float(box.left)+float(box.right))/2-13
        y=float(box.bottom)+13
        code=("q 0.28 0.34 0.44 rg BT %s 9 Tf %.2f %.2f Td (%d / %d) Tj ET Q\n"%
              (key,x,y,i+1,count)).encode("ascii")
        footer=DecodedStreamObject()
        footer.set_data(code)
        prev=page.get("/Contents")
        if prev is None:
            seq=ArrayObject()
        elif isinstance(prev.get_object(),ArrayObject):
            seq=ArrayObject(prev.get_object())
        else:
            seq=ArrayObject([prev])
        seq.append(writer._add_object(footer))
        page[N("/Contents")]=seq

def pdf_image(img, directory, index, quality):
    from PIL import Image
    dest=directory/("sheet-%04d.pdf"%index)
    pic=matte(img)
    pic.thumbnail((1540,2170),Image.Resampling.LANCZOS)
    canvas=Image.new("RGB",(1654,2339),"white")
    canvas.paste(pic,((1654-pic.width)//2,(2339-pic.height)//2))
    canvas.save(dest,"PDF",resolution=200.,quality=quality,title="YF box")
    return dest

def merge_pdf(inputs, op, job):
    from pypdf import PdfReader,PdfWriter
    from pypdf.generic import NameObject
    quality=integer(job,"quality",90,15,100)
    work=ROOT/"pages"
    work.mkdir()
    name=job.get("name") or (inputs[0].stem if len(inputs)==1 else "合并资料")
    all_pages=[]
    readers=[]
    for i,p in enumerate(inputs):
        if ext(p) in IMAGE_KINDS:
            require(op in {"merge","exam"},"请为该操作选取 PDF。")
            img=load_image(p,3000)
            if op=="exam":
                img=scan(img,job)
            p=pdf_image(img,work,i,quality)
            img.close()
        else:
            require(ext(p)=="pdf","请选择 PDF 或图片。")
        require(p.stat().st_size<512*1024*1024,"单个 PDF 体积超出 512 MiB。")
        reader=PdfReader(p,strict=False)
        require(not reader.is_encrypted,"不接收加密的 PDF，请先从原应用导出一份可读取的副本。")
        readers.append(reader)
        require(0<len(reader.pages)<=MAX_PAGES-len(all_pages),"空文档或总页数超过 300 页。")
        all_pages.extend(reader.pages)
        progress(i+1,len(inputs)+1)
    chosen=order(job.get("pages",""),len(all_pages))
    groups=[[page] for page in chosen] if op=="split" else [chosen]
    for g,selected in enumerate(groups):
        writer=PdfWriter()
        for index in selected:
            page=writer.add_page(all_pages[index],excluded_keys=("/AA","/Annots","/PresSteps"))
            if op=="pdf-rotate":
                angle=integer(job,"rotate",90,0,270) or 90
                require(angle in (90,180,270),"旋转角度错误。")
                page.rotate(angle)
            if op=="pdf-optimize":
                page.compress_content_streams()
        if job.get("number",False):
            page_numbers(writer)
        writer.add_metadata({"/Creator":"YF box","/Title":name})
        path=output(name+(" · "+str(selected[0]+1).zfill(3) if op=="split" else ""),"pdf")
        with path.open("xb") as dst:
            writer.write(dst)
        writer.close()
    for doc in readers:
        doc.close()
    progress(1,1)

def run_local_ocr(paths, target, job):
    work=ROOT/"ocr"
    (work/"out").mkdir(parents=True)
    payload={"inputs":[str(p) for p in paths],"name":"ocr","language":job.get("language","")}
    (work/"request.json").write_text(json.dumps(payload,ensure_ascii=False),encoding="utf-8")
    helper=Path(sys.executable).resolve().parents[2]/"YFBoxTools.exe"
    require(helper.is_file(),"请检查便携版的 Windows OCR 助手。")
    proc=subprocess.run([helper,"--ocr"],cwd=work,stdin=subprocess.DEVNULL,stdout=subprocess.DEVNULL,
                        stderr=subprocess.DEVNULL,timeout=360,creationflags=subprocess.CREATE_NO_WINDOW)
    err=work/"error.txt"
    if proc.returncode and err.is_file():
        raise Failure(err.read_text("utf8")[:300])
    require(proc.returncode==0 and (work/"out"/"ocr.txt").is_file(),"系统 OCR 没有返回文本。")
    target.write_bytes((work/"out"/"ocr.txt").read_bytes())

def raster_pdf(inputs, op, job):
    import pypdfium2 as pdfium
    work=ROOT/"rendered"
    work.mkdir()
    total=0
    for file_no,p in enumerate(inputs):
        require(ext(p)=="pdf","请选择 PDF 文件。")
        name=job.get("name") or p.stem
        if job.get("name") and len(inputs)>1: name+=" "+str(file_no+1).zfill(2)
        with pdfium.PdfDocument(p) as doc:
            pages=order(job.get("pages",""),len(doc))
            total+=len(pages)
            require(total<=MAX_PAGES,"超过 300 页，请拆分任务。")
            scale=integer(job,"dpi",150,72,300)/72
            quality=integer(job,"quality",80,15,100)
            images=[]
            lines=[]
            if op=="pdf-small":
                from pypdf import PdfReader,PdfWriter
                writer=PdfWriter()
            for i,index in enumerate(pages):
                page=doc[index]
                if op=="pdf-text":
                    layer=page.get_textpage()
                    try:
                        lines.append("第 %d 页\n"%(index+1)+layer.get_text_bounded().replace("\r\n","\n"))
                    finally:
                        layer.close()
                else:
                    w,h=page.get_size()
                    size_ok(math.ceil(w*scale),math.ceil(h*scale))
                    bitmap=page.render(scale=scale)
                    photo=bitmap.to_pil()
                    try:
                        label="-%03d"%(index+1)
                        if op in {"pdf-png","pdf-jpg"}:
                            save_photo(photo,output(name+label,op[4:]),quality)
                        elif op=="pdf-small":
                            dest=work/("page-%04d.pdf"%i)
                            matte(photo).save(dest,"PDF",quality=quality,resolution=scale*72)
                            reader=PdfReader(dest)
                            writer.add_page(reader.pages[0])
                            reader.close()
                        elif op=="pdf-ocr":
                            dest=work/("page-%04d-%04d.png"%(file_no,i))
                            save_photo(photo,dest)
                            images.append(dest)
                    finally:
                        photo.close()
                        bitmap.close()
                page.close()
                progress(i+1,len(pages))
            if op=="pdf-text":
                require(any(line.split("\n",1)[1].strip() for line in lines),
                        "没有可提取的文本层，请改用扫描 PDF 文字识别。")
                output(name,"txt").write_text("\n\n".join(lines),"utf-8")
            elif op=="pdf-ocr":
                run_local_ocr(images,output(name,"txt"),job)
            elif op=="pdf-small":
                if job.get("number"):
                    page_numbers(writer)
                with output(name+" · 压缩","pdf").open("xb") as file:
                    writer.write(file)
                writer.close()

def execute(argv,timeout=180):
    try:
        return subprocess.run([str(s) for s in argv],cwd=ROOT,stdin=subprocess.DEVNULL,timeout=timeout,
                              stdout=subprocess.PIPE,stderr=subprocess.PIPE,creationflags=subprocess.CREATE_NO_WINDOW)
    except subprocess.TimeoutExpired:
        raise Failure("处理超时，已停止本次任务。")

def media(inputs, op, job, parts):
    encoder=parts/"Media"/"ffmpeg.exe"
    require(encoder.is_file(),"请检查音视频组件。")
    edge=integer(job,"edge",0,0,7680) or 1280
    edge=max(64,edge//2*2)
    crf=integer(job,"crf",25,16,38)
    offset=integer(job,"offset",0,0,86400)
    clip=integer(job,"seconds",5,1,30)
    for i,p in enumerate(inputs):
        require(ext(p) in {"mp4","m4v","mov","mkv","avi","webm","flv","mpeg","mpg","mp3","wav",
                           "m4a","flac","ogg","opus","aac","wma","gif"},"不支持此音视频容器。")
        # Only local inputs, with an explicit demuxer allowlist. No playlists, URLs or shell.
        cmd=[encoder,"-hide_banner","-v","error","-nostdin","-n","-threads","3","-filter_threads","2",
             "-protocol_whitelist","file","-format_whitelist",
             "mov,mp4,m4a,3gp,3g2,mj2,matroska,webm,avi,flv,mpeg,mpegvideo,mp3,wav,flac,ogg,aac,asf,gif"]
        if op in {"video-gif","frame"}:
            cmd+=["-ss",str(offset)]
        cmd+=["-i",p,"-map_metadata","-1","-map_chapters","-1","-sn","-dn"]
        scale="scale=w='min(iw,%d)':h='min(ih,%d)':force_original_aspect_ratio=decrease:force_divisible_by=2"%(edge,edge)
        if op in {"video-mp4","video-mov","video-mkv","video-webm","video-small"}:
            suffix="mp4" if op=="video-small" else op[6:]
            cmd+=["-map","0:v:0","-map","0:a:0?","-vf",scale+",setsar=1","-threads","4","-pix_fmt","yuv420p"]
            if suffix=="webm":
                cmd+=["-c:v","libvpx-vp9","-crf",str(crf+4),"-b:v","0","-deadline","realtime","-cpu-used","5",
                      "-c:a","libopus","-b:a","112k"]
            else:
                cmd+=["-c:v","libx264","-preset","veryfast","-crf",str(crf),"-c:a","aac","-b:a","128k"]
                if suffix in ("mov","mp4"): cmd+=["-movflags","+faststart"]
        elif op=="video-gif":
            suffix="gif"
            width=min(edge,800)
            cmd+=["-map","0:v:0","-an","-t",str(clip),"-vf",
                  "fps=12,scale='min(%d,iw)':-1:flags=lanczos,split[a][b];[a]palettegen[p];[b][p]paletteuse"%width]
        elif op=="frame":
            suffix="png"
            cmd+=["-map","0:v:0","-an","-frames:v","1","-update","1"]
        elif op.startswith("audio-"):
            suffix=op[6:]
            codec={"mp3":"libmp3lame","flac":"flac","m4a":"aac","aac":"aac","wav":"pcm_s16le",
                   "ogg":"libvorbis","opus":"libopus"}.get(suffix)
            require(codec,"没有相应的音频编码器。")
            cmd+=["-map","0:a:0","-vn","-c:a",codec]
            if suffix not in {"wav","flac"}:
                cmd+=["-b:a",str(integer(job,"bitrate",192,64,320))+"k"]
        else:
            raise Failure("未知媒体操作。")
        name=job.get("name") or p.stem
        if job.get("name") and len(inputs)>1: name+=" "+str(i+1).zfill(2)
        if op=="video-small" and not job.get("name"): name+=" · 分享"
        dest=output(name,suffix)
        cmd.extend(["-fs",str(8*1024**3),dest])
        result=execute(cmd,timeout=1700)
        err=result.stderr.decode("utf8",errors="replace")
        if result.returncode!=0 or not dest.exists() or dest.stat().st_size==0:
            if "matches no streams" in err or "Stream map" in err:
                raise Failure("没有找到所选的音轨或视频轨道。")
            if "Unknown encoder" in err or "Encoder (codec" in err:
                raise Failure("当前媒体组件不包含该编码器。")
            raise Failure("音视频处理未完成，请检查文件、起始时间和可用空间。")
        require(dest.stat().st_size<8*1024**3-1048576,"输出文件过大，已停止以避免截断。")
        progress(i+1,len(inputs))

def sevenzip(inputs, op, job, parts):
    tool=parts/"SevenZip"/"7z.exe"
    require(tool.is_file(),"找不到 7-Zip 组件。")
    common=["-y","-bd","-bsp0","-sccUTF-8","-mmt=2"]
    if op=="pack7":
        # The CLI receives exact absolute paths. Avoid line-based list files and wildcard expansion.
        require(len(inputs)<=200 and sum(len(str(p)) for p in inputs)<24000,"一次打包的路径过多。")
        require(len({p.name.casefold() for p in inputs})==len(inputs),"同名文件请先改名或选用 ZIP。")
        dest=output(job.get("name") or "文件合辑","7z")
        proc=execute([tool,"a","-t7z","-mx=5","-spd",*common,dest,"--",*inputs],450)
        require(proc.returncode==0 and dest.is_file(),"7z 打包未完成。")
        return
    total=count=0
    for source in inputs:
        fmt=ext(source)
        require(fmt in ("7z","rar","zip"),"请选择完整的 ZIP、7z 或 RAR 文件。")
        # Parse a listing, then stream each member explicitly. The tool is never
        # allowed to create folders, symlinks or unnamed paths from the archive.
        args=["-spd","-t"+fmt,*common]
        listed=execute([tool,"l","-slt","-ba",*args,"--",source])
        require(not listed.returncode and len(listed.stdout)<4*1024*1024,"无法读取目录，请检查是否加密或缺少分卷。")
        raw=listed.stdout.decode("utf8",errors="strict").replace("\r\n","\n").strip()
        seen=set()
        queued=[]
        for block in re.split(r"\n{2,}",raw):
            if not block: continue
            fields={}
            for line in block.splitlines():
                key,sep,value=line.partition(" = ")
                require(sep and key not in fields,"压缩目录存在歧义，已停止。")
                fields[key]=value
            name=fields.get("Path","")
            path=name.replace("\\","/").split("/")
            require(len(path)<=32 and all(safe_name(part) for part in path),"压缩包内含不安全路径。")
            require(name.casefold() not in seen and not name.startswith(("@","-")),"压缩包存在重名或歧义路径。")
            seen.add(name.casefold())
            if fields.get("Folder")=="+" or fields.get("Attributes","").startswith("D"):continue
            require(fields.get("Encrypted")!="+" and not fields.get("Symbolic Link") and
                    not fields.get("Hard Link") and not fields.get("Alternate Stream")=="+","不接收加密内容或链接。")
            n=int(fields.get("Size","-1"))
            require(0<=n<=512*1024**2 and total+n<=MAX_BYTES and count<500,"超出解压容量上限。")
            total+=n
            count+=1
            leaf=Path(path[-1])
            require(ext(leaf) not in BAD_EXT,"暂不解包程序、脚本或快捷方式。")
            queued.append((name,leaf,n))
        require(total<=max(64*1024**2,sum(p.stat().st_size for p in inputs)*300),"压缩比过高。")
        for i,(name,leaf,n) in enumerate(queued):
            dest=output(leaf.stem,ext(leaf))
            with dest.open("xb") as target:
                # Read via a bounded pipe. A corrupt directory cannot expand beyond declared size.
                proc=subprocess.Popen([str(x) for x in [tool,"x","-so",*args,"--",source,name]],
                                    stdin=subprocess.DEVNULL,stdout=subprocess.PIPE,stderr=subprocess.DEVNULL,
                                    creationflags=subprocess.CREATE_NO_WINDOW,cwd=ROOT)
                try:
                    copied=0
                    while True:
                        buf=proc.stdout.read(131072)
                        if not buf: break
                        copied+=len(buf)
                        require(copied<=n,"解压长度异常。")
                        target.write(buf)
                    require(proc.wait(timeout=25)==0 and copied==n,"压缩包文件校验失败。")
                finally:
                    if proc.poll() is None: proc.kill()
                    proc.wait()
                    proc.stdout.close()
            progress(i+1,len(queued))
    require(count>0,"未找到可解压的文件。")

def main():
    job=json.loads((ROOT/"request.json").read_text("utf8"))
    inputs=[Path(p) for p in job["inputs"]]
    require(0<len(inputs)<=500 and all(p.is_absolute() and not str(p).startswith("\\\\")
            and p.is_file() and not p.is_symlink() for p in inputs),"输入文件不可用。")
    require(OUT.is_dir() and not OUT.is_symlink() and not any(OUT.iterdir()),"输出目录不为空。")
    parts=Path(sys.executable).resolve().parents[1]
    require(parts.name=="Components","组件目录不匹配。")
    op=job["op"]
    if sys.argv[1:] == ["--extra-components"]:
        # This flag comes only from the native host after it has validated the pinned tree.
        extras = parts.parent / "ExtraComponents"
        sys.path.append(str(extras / "Runtime" / "Lib" / "site-packages"))
        if op.startswith(("audio-", "video-")) or op == "frame":
            parts = extras
    if op.startswith("image-") or op in {"stitch","scan"}:
        render_image_ops(inputs,op,job)
    elif op in {"merge","exam","split","pdf-rotate","pdf-optimize","pages"}:
        merge_pdf(inputs,op,job)
    elif op in {"pdf-png","pdf-jpg","pdf-text","pdf-ocr","pdf-small"}:
        raster_pdf(inputs,op,job)
    elif op.startswith(("audio-","video-")) or op=="frame":
        media(inputs,op,job,parts)
    elif op in {"pack7","extract7"}:
        sevenzip(inputs,op,job,parts)
    else:
        raise Failure("未知的转换类型。")
    files=list(OUT.iterdir())
    require(files and all(p.is_file() and not p.is_symlink() for p in files),"没有生成结果。")

if __name__=="__main__":
    try:
        main()
    except Exception as error:
        if isinstance(error,Failure):
            text=str(error)
        elif isinstance(error,OSError) and getattr(error,"errno",0)==28:
            text="磁盘空间不足，请另存重要文件后重试。"
        else:
            text="组件无法完成此任务，请检查文件格式、是否加密及可用内存。"+type(error).__name__
        (ROOT/"error.txt").write_text(text[:400],encoding="utf8")
        print(str(error)[:400],file=sys.stderr)
        raise SystemExit(1)
