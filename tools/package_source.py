"""Pack a clean, reproducible source archive from an explicit, reviewed file list.

Python 3.11+; no third-party packages or repository checkout required.
Use only the manifest beside this script. Never walk build or support directories.
"""
from argparse import ArgumentParser
from pathlib import Path, PurePosixPath
import hashlib
import stat
import zipfile

ROOT = Path(__file__).resolve().parents[1]
MANIFEST = ROOT / "tools/source-files.txt"
FOLDERS = {".github", "engine", "docs", "licenses", "resources", "samples", "src", "tests", "tools"}
ROOT_FILES = {"LICENSE", ".gitignore", ".clang-format", "CMakeLists.txt", "YFBox.pro", "HANDOFF.md", "README.md"}
EXTENSIONS = {".svg", ".yml", ".cpp", ".h", ".md", ".py", ".ps1", ".png", ".jpg", ".txt", ".rc", ".ico",
              ".docx", ".xlsx", ".pptx", ".qrc", ".cs", ".json"}
NAME = "YFBox-0.5.1-source.zip"


def ordinary(path: Path, directory=False):
    node = path.lstat()
    if (not (stat.S_ISDIR if directory else stat.S_ISREG)(node.st_mode)
            or getattr(node,"st_file_attributes",0) & stat.FILE_ATTRIBUTE_REPARSE_POINT
            or (not directory and node.st_nlink != 1)):
        raise ValueError(f"Not a standalone project file or directory: {path.name}")


def files():
    ordinary(MANIFEST.parent,True)
    ordinary(MANIFEST)
    names = MANIFEST.read_text(encoding="utf-8-sig").splitlines()
    allowed = {name.casefold() for name in names}
    if len(allowed)!=len(names) or not ROOT_FILES.issubset(names) or "tools/source-files.txt" not in names:
        raise ValueError("Missing or duplicate entries in source-files.txt")
    for name in sorted(names):
        p = PurePosixPath(name)
        if (p.as_posix() != name or not name or "\\" in name or ".." in name or ":" in name
                or p.name.lower() in {"wechat.png","alipay.png"}):
            raise ValueError(name)
        if name not in ROOT_FILES:
            if len(p.parts)!=2 or p.parts[0] not in FOLDERS or p.suffix not in EXTENSIONS:
                raise ValueError(name)
            if p.parts[0] == ".github" and name != ".github/FUNDING.yml":
                raise ValueError(name)
            ordinary(ROOT/p.parts[0],True)
        path = ROOT / p
        ordinary(path)
        if path.stat().st_size > 8*1024*1024:
            raise ValueError(f"Unexpected file size for {name}")
        yield ("YFBox/"+name, path.read_bytes())
    for name in FOLDERS:
        ordinary(ROOT/name,True)
        for path in (ROOT/name).iterdir():
            if path.suffix in EXTENSIONS and path.relative_to(ROOT).as_posix().casefold() not in allowed:
                raise ValueError(f"Review new file before packaging: {path.name}")


def main():
    parser = ArgumentParser()
    parser.add_argument("destination",type=Path,help="Directory for the source ZIP and SHA-256 file")
    args = parser.parse_args()
    dest = args.destination.resolve()
    dest.mkdir(parents=True,exist_ok=True)
    zip_path = dest/NAME
    hash_path = dest/(NAME+".sha256")
    if zip_path.exists() or hash_path.exists():
        raise FileExistsError("Choose a fresh destination")
    content = dict(files())
    with zipfile.ZipFile(zip_path,"x") as archive:
        for name,data in content.items():
            info=zipfile.ZipInfo(name,date_time=(2026,12,30,0,0,0))
            info.create_system=0
            info.external_attr=32
            archive.writestr(info,data,compress_type=zipfile.ZIP_DEFLATED,compresslevel=9)
    with zipfile.ZipFile(zip_path) as archive:
        if archive.testzip() is not None or archive.namelist()!=list(content):
            raise RuntimeError("Invalid source ZIP")
        for name,data in content.items():
            if data!=archive.read(name):
                raise RuntimeError(name)
    digest=hashlib.sha256(zip_path.read_bytes()).hexdigest()
    with hash_path.open("x",encoding="ascii",newline="\n") as stream:
        stream.write(f"{digest}  {NAME}\n")
    print(f"{len(content)} files, {zip_path.stat().st_size} bytes, SHA-256 {digest}")


if __name__=="__main__":
    main()
