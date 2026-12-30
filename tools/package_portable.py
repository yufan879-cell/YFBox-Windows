"""Assemble only verified YF box releases. No download, upload or repository access.

Start with the brand-free lite ZIP produced by build-win.ps1. Supply a fresh
Components directory produced by components.py. Optional donation images and
personal shelves cannot enter these ZIPs.
"""
from argparse import ArgumentParser
from pathlib import Path, PurePosixPath
from hashlib import sha256
import json
import stat
import zipfile
import shutil

APP = "YFBox-0.5.1-win-x64"
MANIFEST = "dbe9e5fd2a90248a84dc8dd069de860ed5b2912d9aa1d6a10411a7cf5337e063"
STANDARD = "0b2cabacf4b7e1174eb990a2f56f65a23df8b595a806a096432229a4c0a5b7cf"
COUNTS = {MANIFEST: 357, STANDARD: 328}
COMMON = """LICENSE qt.conf portable.flag QuickStart.txt YFBox.exe YFBoxTools.exe YFBoxOffice.exe YFBoxAssist.exe
Qt6Core.dll Qt6Gui.dll Qt6Widgets.dll platforms/qwindows.dll imageformats/qgif.dll imageformats/qico.dll
imageformats/qjpeg.dll imageformats/qtiff.dll imageformats/qwebp.dll
licenses/GPL-3.0-only.txt licenses/LGPL-2.1-only.txt licenses/LGPL-3.0-only.txt licenses/NOTICE.txt licenses/Qt-THIRD-PARTY.txt
licenses/Qt-ImageFormats.txt translations/qtbase_zh_CN.qm""".split()
MINGW = "libgcc_s_seh-1.dll libstdc++-6.dll libwinpthread-1.dll licenses/MinGW-RUNTIME.txt".split()


def demand(ok, reason):
    if not ok:
        raise ValueError(reason)


def digest(file):
    with file.open("rb") as data:
        return sha256_file(data)


def sha256_file(data):
    h = sha256()
    while block := data.read(1024 * 1024):
        h.update(block)
    return h.hexdigest()


def regular(node):
    info=node.lstat()
    demand(not getattr(info, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT,
           "Unexpected reparse point " + node.name)
    demand(stat.S_ISDIR(info.st_mode) or (stat.S_ISREG(info.st_mode) and info.st_nlink==1),
           "Expected an ordinary file or directory " + node.name)


def safe_join(path):
    p=PurePosixPath(path)
    demand(p.as_posix()==path and not p.is_absolute() and ".." not in p.parts and "\\" not in path and
           ":" not in path and not path.endswith(".") and not path.endswith(" "), path)


def check_core(path):
    demand(digest(path)==Path(str(path)+".sha256").read_text("ascii").split()[0],"lite hash")
    with zipfile.ZipFile(path) as src:
        names=[item for item in src.namelist() if not item.endswith("/")]
        expected={"YFBox/"+leaf for leaf in COMMON+MINGW}
        demand(len(names)==len(expected) and set(names)==expected,"Unexpected lite inventory: "+str(set(names)^expected))
        for name in names:
            safe_join(name)
        demand(src.testzip() is None, "lite archive CRC")
        return {name:sha256(src.read(name)).hexdigest() for name in names}


def check_components(folder):
    regular(folder)
    meta=folder/"manifest.json"
    regular(meta)
    expected_manifest=digest(meta)
    demand(expected_manifest in COUNTS, "Components manifest is not pinned")
    raw=meta.read_bytes()
    demand(sha256(raw).hexdigest()==expected_manifest,"manifest changed")
    files=json.loads(raw)
    demand(len(files)==COUNTS[expected_manifest], "unexpected number of files")
    files["manifest.json"]=expected_manifest
    for f in folder.rglob("*"):
        regular(f)
        if f.is_file():
            demand(f.relative_to(folder).as_posix() in files,"unexpected extra file "+f.name)
    for rel,expected in files.items():
        safe_join(rel)
        demand(digest(folder/rel)==expected, "altered component "+rel)
    return files


def verify(path, files):
    with zipfile.ZipFile(path) as z:
        demand(set(z.namelist())==set(files) and len(z.namelist())==len(files), "ZIP member list mismatch")
        for name in files:
            with z.open(name) as f:
                demand(sha256_file(f)==files[name],name)
        print(path.name,len(files),"files",path.stat().st_size,"bytes ZIP",sum(z.getinfo(x).file_size for x in files),"bytes raw")
    with Path(str(path)+".sha256").open("x",encoding="ascii",newline="\n") as f:
        f.write(digest(path)+"  "+path.name+"\n")


def assemble(lite, components, destination):
    base=check_core(lite)
    payload=check_components(components)
    destination.mkdir(parents=True, exist_ok=True)
    standard=payload["manifest.json"]==STANDARD
    for full in ([True] if standard else [True,False]):
        label="-portable.zip" if standard else ("-local-full.zip" if full else "-local-components.zip")
        path=destination/(APP+label)
        demand(not path.exists() and not Path(str(path)+".sha256").exists(), "Output exists")
        files={}
        prefix="YFBox/" if full else ""
        with zipfile.ZipFile(path,"x",compression=zipfile.ZIP_DEFLATED,compresslevel=6) as out:
            if full:
                with zipfile.ZipFile(lite) as z:
                    for member in sorted(base):
                        out.writestr(member,z.read(member))
                        files[member]=base[member]
            for rel in sorted(payload):
                member=prefix+"Components/"+rel
                files[member]=payload[rel]
                with (components/rel).open("rb") as src, out.open(member,"w") as output:
                    shutil.copyfileobj(src,output,1024*1024)
        verify(path,files)


if __name__=="__main__":
    parser=ArgumentParser()
    parser.add_argument("lite",type=Path)
    parser.add_argument("components",type=Path)
    parser.add_argument("destination",type=Path)
    a=parser.parse_args()
    assemble(a.lite.resolve(),a.components.absolute(),a.destination.resolve())
