"""Create the matching third-party source asset, offline and without any local paths."""
from argparse import ArgumentParser
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZipInfo, ZIP_STORED

PINS = {
    "qtbase-everywhere-src-6.11.3.tar.xz": "46de0710b594945a5d446ae44354daa386141c6903c53781b2ca547bc62f8f8f",
    "qtimageformats-everywhere-src-6.11.3.tar.xz": "2759929c7abbc5376120394d1ccac1abbb816bc2791b34ece6c1412d323e6213",
    "qttranslations-everywhere-src-6.11.3.tar.xz": "499e3067b91e53675eead7a54a3cd771c30939d04d03b4e67f12167484e290f2",
    "7z2606-src.tar.xz": "a4e374c8f864f51df48c2cfd0e1413ec3b2ea030deae852d6a655402ebb61ac4",
}
INFO = """YF box Windows 0.5.1 Beta | Third-party source code
软件用户请下载 YFBox-0.5.1-win-x64-portable.zip。本附件仅含依赖源码和说明。

These are the original unmodified source distributions for the Qt 6.11.3
modules and 7-Zip 26.06 used in the x64 portable build. Each source archive
includes its own license files. See NOTICE.txt for upstream locations.
The MIT license of YF box applies to the application, not to these components.

YF box sources, CMake files and build instructions
https://github.com/yufan879-cell/YFBox-Windows/tree/v0.5.1-beta

Qt Base, Qt Image Formats and Qt Translations
https://download.qt.io/archive/qt/6.11/6.11.3/submodules/
https://doc.qt.io/qt-6/windows-building.html

Extract the archives separately. Use the Qt 6.11 x64 MinGW toolchain
(GCC 13.1.0, CMake, Ninja, Python and Perl) in a 64-bit Windows shell.
Use qtbase/configure.bat in a clean shadow build with -platform win32-g++
-shared -release -opensource -confirm-license -prefix <install-dir>.
Build and install with cmake --build . and cmake --install .
Build qtimageformats against that installation with its bin/qt-configure-module.bat
and CMake. The qttranslations archive contains the translation sources.
If rebuilding the .qm message catalog, use Qt Linguist lrelease.
For the application, point tools/build-win.ps1 at the resulting Qt SDK.
Alternatively, close YF box and replace the ABI-compatible DLLs, plugins and
translations in the extracted portable folder. No relinking, signing, vendor
key or network service is required to use modified libraries.

7-Zip
https://github.com/ip7z/7zip/releases/download/26.06/7z2606-src.tar.xz
See DOC/readme.txt, DOC/License.txt, DOC/copying.txt and DOC/unRarLicense.txt
in the archive. 7-Zip runs as a standalone process. The portable ZIP contains
the x64 7z.exe and 7z.dll together with their license notice.
"""


def main():
    parser = ArgumentParser()
    parser.add_argument("archives", type=Path)
    parser.add_argument("destination", type=Path)
    args = parser.parse_args()
    contents = {}
    for name, expected in PINS.items():
        data = (args.archives / name).read_bytes()
        if sha256(data).hexdigest() != expected:
            raise ValueError(name)
        contents[name] = data
    contents["README.txt"] = INFO.encode("utf-8")
    contents["NOTICE.txt"] = (Path(__file__).resolve().parents[1] / "licenses" / "NOTICE.txt").read_bytes()
    contents["SHA256SUMS.txt"] = "".join(f"{h}  {k}\n" for k, h in PINS.items()).encode("ascii")
    args.destination.mkdir(parents=True, exist_ok=True)
    output = args.destination / "YFBox-0.5.1-third-party-sources.zip"
    with ZipFile(output, "x", compression=ZIP_STORED) as archive:
        for name, data in contents.items():
            info = ZipInfo(name, date_time=(2026, 12, 30, 0, 0, 0))
            info.create_system = 0
            info.external_attr = 32
            archive.writestr(info, data)
    with ZipFile(output) as archive:
        if archive.namelist() != list(contents) or any(archive.read(k) != v for k, v in contents.items()):
            raise ValueError("Source archive mismatch")
    digest = sha256(output.read_bytes()).hexdigest()
    with Path(str(output) + ".sha256").open("x", encoding="ascii", newline="\n") as f:
        f.write(f"{digest}  {output.name}\n")
    print(output.name, output.stat().st_size, digest)


if __name__ == "__main__":
    main()
