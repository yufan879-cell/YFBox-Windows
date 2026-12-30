"""Build an offline YF box component directory from pinned archives.

Run with a local CPython 3.11+ on 64-bit Windows 10/11. No pip, scripts or
installers from the downloaded archives are run. Windows bsdtar reads the
official 7-Zip embedded archive. Its extracted CLI reads the FFmpeg archive.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from zipfile import ZipFile

ARCHIVES = {
    "python-3.13.17-embed-amd64.zip": "9e35319bffedab8b36ad44d8f377cb4f1733bcec257a0b6d04d94f01486ddb38",
    "pillow-13.0.0-cp313-cp313-win_amd64.whl": "9dda0788a9932776a75d8bcc020076edc308ce2508b51f6739a45e3158b3fc42",
    "pillow_heif-1.9.0-cp313-cp313-win_amd64.whl": "82ac7e36788841a933b63ce5621d6cb20631b3e6d82df8a7f934f5271f3a1610",
    "pypdf-7.4.2-py3-none-any.whl": "50c057d2928b337757944aff50d9da4f72666381f9f94f3684f490f1380bd3f7",
    "pypdfium2-5.16.1-py3-none-win_amd64.whl": "90e3484ee3eec10daddf2d1509e7d7bd06e845437b76941e870720633df13391",
    "defusedxml-0.7.1-py2.py3-none-any.whl": "a352e7e428770286cc899e2542b6cdaedb2b4953ff269a210103ec58f6198a61",
    "7z2606-x64.exe": "9b697f65ecc2d9b0152f5ee96d72dde522a7827690349d9307935dacf40f42ec",
    "ffmpeg-9.1.7z": "835b9a733445ba7a56a37a26cf7bde84e2f3ce7da2a8ec984276bb2abb1b922c",
}

def digest(p):
    with p.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()

def assemble(archives, out, standard=False):
    archives, out = archives.resolve(), out.resolve()
    names = [name for name in ARCHIVES
             if not standard or not name.startswith(("ffmpeg-", "pillow_heif-"))]
    for name in names:
        expected = ARCHIVES[name]
        if digest(archives / name) != expected:
            raise ValueError("Incorrect digest: "+name)
    if out.exists():
        raise FileExistsError("Choose a new output folder: "+str(out))
    runtime = out / "Runtime"
    runtime.mkdir(parents=True)
    with ZipFile(archives / "python-3.13.17-embed-amd64.zip") as z:
        z.extractall(runtime)
    for name in names:
        if name.endswith(".whl"):
            with ZipFile(archives / name) as z:
                packages=runtime / "Lib" / "site-packages"
                for member in z.infolist():
                    if member.is_dir():
                        continue
                    name=member.filename
                    if ".data/platlib/" in name:
                        name=name.split(".data/platlib/",1)[1]
                    dest=packages.joinpath(*name.split("/"))
                    if not dest.resolve().is_relative_to(packages.resolve()):
                        raise ValueError(name)
                    dest.parent.mkdir(parents=True,exist_ok=True)
                    with z.open(member) as source, dest.open("xb") as target:
                        shutil.copyfileobj(source,target)
    (runtime/"python313._pth").write_text("python313.zip\n.\nLib/site-packages\n", encoding="ascii")
    seven = out / "SevenZip"
    seven.mkdir()
    with tempfile.TemporaryDirectory(dir=out.parent) as td:
        tmp = Path(td)
        data = (archives/"7z2606-x64.exe").read_bytes()[45568:]
        if not data.startswith(b"7z\xbc\xaf'\x1c"):
            raise RuntimeError("Unexpected 7-Zip SFX container")
        (tmp/"files.7z").write_bytes(data)
        tar = Path(os.environ["SystemRoot"]) / "System32" / "tar.exe"
        subprocess.run([str(tar),"-xf",str(tmp/"files.7z"),"-C",str(seven),"7z.exe","7z.dll","License.txt"],
                       cwd=tmp,check=True)
        if not standard:
            ff = out / "Media"
            ff.mkdir()
            subprocess.run([str(seven/"7z.exe"),"e","-y","-o"+str(ff),str(archives/"ffmpeg-9.1.7z"),
                            "*\\bin\\ffmpeg.exe","*\\LICENSE","*\\README.txt"],check=True,cwd=tmp)
            for required in ("ffmpeg.exe","LICENSE","README.txt"):
                if not (ff/required).is_file():
                    raise ValueError("Missing media file "+required)
    # Hash the component files. Standalone worker source is delivered with the app.
    manifest = {p.relative_to(out).as_posix():digest(p) for p in sorted(out.rglob("*")) if p.is_file()}
    data = json.dumps(manifest, sort_keys=True, separators=(",",":")).encode("utf-8")
    (out/"manifest.json").write_bytes(data)
    print("Payload",len(manifest),"manifest sha256",hashlib.sha256(data).hexdigest())

if __name__ == "__main__":
    p=argparse.ArgumentParser()
    p.add_argument("archives",type=Path)
    p.add_argument("out",type=Path)
    p.add_argument("--standard", action="store_true", help="Portable release without FFmpeg or pillow-heif")
    args=p.parse_args()
    assemble(args.archives,args.out,args.standard)
