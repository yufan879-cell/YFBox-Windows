"""Optional media support, invoked only after the user's in-app confirmation.

The helper has no file selection or URL arguments. It writes only to a new
private staging directory. The parent independently verifies the resulting
file set and publishes the directory in a single rename.
"""
import hashlib
import json
from pathlib import Path, PurePosixPath
import shutil
import subprocess
import sys
import urllib.request
from zipfile import ZipFile

FFMPEG = (
    "https://www.gyan.dev/ffmpeg/builds/packages/ffmpeg-9.1-essentials_build.7z",
    36671021,
    "835b9a733445ba7a56a37a26cf7bde84e2f3ce7da2a8ec984276bb2abb1b922c",
)
HEIF = (
    "https://files.pythonhosted.org/packages/ac/3b/617a2479e8d0b834efebefb63f153b144c9d44424c78e99642522f9ef28f/"
    "pillow_heif-1.9.0-cp313-cp313-win_amd64.whl",
    6633917,
    "82ac7e36788841a933b63ce5621d6cb20631b3e6d82df8a7f934f5271f3a1610",
)
MANIFEST = "011a2d1c206df7db381aaecaa222c8a171d33fb40fdc9b77c29af228021866aa"


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *args, **kwargs):
        return None


def download(spec, destination, before):
    url, length, expected = spec
    request = urllib.request.Request(url, headers={"User-Agent": "YFBox-Optional-Components/0.5.1"})
    size = 0
    digest = hashlib.sha256()
    opener = urllib.request.build_opener(NoRedirect())
    with opener.open(request, timeout=35) as response, destination.open("xb") as out:
        if response.status != 200 or response.geturl() != url:
            raise ValueError("unexpected server")
        while block := response.read(256 * 1024):
            size += len(block)
            if size > length:
                raise ValueError("size")
            out.write(block)
            digest.update(block)
            total = FFMPEG[1] + HEIF[1]
            Path("progress").write_text(f"{int(92 * (before + size) / total)}/100", "ascii")
    if size != length or digest.hexdigest() != expected:
        raise ValueError("digest")


def extract(archive, wheel, tool, target):
    # Recheck on disk immediately before extraction. Never run the downloaded programs.
    for path, spec in ((archive, FFMPEG), (wheel, HEIF)):
        with path.open("rb") as f:
            if path.stat().st_size != spec[1] or hashlib.file_digest(f, "sha256").hexdigest() != spec[2]:
                raise ValueError("changed package")
    target.mkdir()
    media = target / "Media"
    media.mkdir()
    subprocess.run([str(tool), "e", "-y", "-o" + str(media), str(archive),
                    "*\\bin\\ffmpeg.exe", "*\\LICENSE", "*\\README.txt"],
                   check=True, timeout=100, creationflags=subprocess.CREATE_NO_WINDOW,
                   stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    packages = target / "Runtime" / "Lib" / "site-packages"
    with ZipFile(wheel) as z:
        for member in z.infolist():
            if member.is_dir():
                continue
            path = PurePosixPath(member.filename)
            if (path.is_absolute() or ".." in path.parts or "\\" in member.filename or ":" in member.filename
                    or path.as_posix() != member.filename):
                raise ValueError("wheel path")
            if path.parts[:2] == ("pillow_heif-1.9.0.data", "platlib"):
                path = PurePosixPath(*path.parts[2:])
            dest = packages.joinpath(*path.parts)
            dest.parent.mkdir(parents=True, exist_ok=True)
            with z.open(member) as src, dest.open("xb") as out:
                shutil.copyfileobj(src, out)
    files = {}
    for item in target.rglob("*"):
        if item.is_file():
            with item.open("rb") as f:
                files[item.relative_to(target).as_posix()] = hashlib.file_digest(f, "sha256").hexdigest()
    manifest = json.dumps(files, sort_keys=True, separators=(",", ":")).encode("utf-8")
    if len(files) != 29 or hashlib.sha256(manifest).hexdigest() != MANIFEST:
        raise ValueError("file list")
    (target / "manifest.json").write_bytes(manifest)


def main():
    work = Path.cwd()
    components = Path(sys.executable).resolve().parents[1]
    if components.name != "Components" or work.parent != components.parent:
        raise ValueError("working directory")
    archive, wheel = work / "media.7z", work / "heif.whl"
    download(FFMPEG, archive, 0)
    download(HEIF, wheel, FFMPEG[1])
    extract(archive, wheel, components / "SevenZip" / "7z.exe", work / "ExtraComponents")


if __name__ == "__main__":
    try:
        main()
    except Exception as e:
        message = ("扩展组件校验失败。请检查是否有新版 YF box。" if isinstance(e, ValueError)
                   else "无法获取可选组件。请检查网络、目录写入权限和磁盘空间后再试。")
        Path("error.txt").write_text(message, "utf-8")
        sys.exit(1)
