"""Build disposable legacy office fixtures, convert using YF box, read back every PDF.

Requires Python 3.11+, PyMuPDF, the built office_test.exe and a trusted local
LibreOffice installation. No third-party document or personal profile is read.
"""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import time

import pymupdf

SAMPLES = {
    "docx": "3b987de9573197074a3486822f9b283e758302d6eafa4fbc08e6dac3d93bc47b",
    "xlsx": "b38c4299790a48981c3bf1301692a54d5e985c917b960661eea4f2a8b4bd3bbc",
    "pptx": "3e62f0f3773bbe4328094a94b0f5c5bcf01ce3f2535d474aebca400aca3be930",
}
FORMATS = {"docx": ["doc", "odt", "rtf"], "xlsx": ["xls", "ods"], "pptx": ["ppt", "odp"]}


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    for name in ("test", "soffice", "destination"):
        parser.add_argument(name, type=lambda s: Path(s).resolve())
    args = parser.parse_args()
    if args.soffice.name.lower() not in {"soffice.com", "soffice.exe"} or args.test.name.lower() != "office_test.exe":
        raise ValueError("Choose the supplied test program and a trusted LibreOffice engine")
    samples = Path(__file__).resolve().parents[1] / "samples"
    root = args.destination
    root.mkdir(parents=True, exist_ok=False)
    fixtures = root / "inputs"
    fixtures.mkdir()
    outputs = root / "results"
    originals = {}
    for suffix, formats in FORMATS.items():
        src, = samples.glob("*." + suffix)
        if digest(src) != SAMPLES[suffix]:
            raise ValueError("Fixture hash mismatch. Use only the original sample files.")
        for fmt in formats:
            copy = root / ("sample-" + fmt + "." + suffix)
            shutil.copyfile(src, copy)
            profile = (root / "disposable-profile").as_uri()
            subprocess.run([args.soffice, "-env:UserInstallation=" + profile, "--headless", "--nologo",
                            "--norestore", "--nodefault", "--nofirststartwizard", "--convert-to", fmt,
                            "--outdir", fixtures, copy], check=True, cwd=root, timeout=120,
                           stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
            file = fixtures / (copy.stem + "." + fmt)
            if not file.is_file() or file.stat().st_size < 500 or digest(src) != digest(copy):
                raise ValueError("Cannot generate fixture " + fmt)
            originals[fmt] = (file, digest(file))
            print("Created", fmt, file.stat().st_size, "bytes", flush=True)
    start = time.perf_counter()
    subprocess.run([args.test, "--compat", fixtures, args.soffice, outputs], check=True, timeout=750)
    report = {"conversion_s": round(time.perf_counter() - start, 3), "documents": []}
    for fmt, (file, sha) in originals.items():
        pdf = outputs / (file.stem + ".pdf")
        if digest(file) != sha:
            raise ValueError("Changed input " + fmt)
        with pymupdf.open(pdf) as doc:
            if len(doc) != (2 if fmt in ("ppt", "odp") else 1):
                raise ValueError("Page count " + fmt + ": " + str(len(doc)))
            count = 0
            text = ""
            for page in doc:
                page_text = page.get_text()
                chars = sum("\u4e00" <= c <= "\u9fff" for c in page_text)
                pix = page.get_pixmap(matrix=pymupdf.Matrix(0.55, 0.55), colorspace=pymupdf.csGRAY)
                if chars < 3 or sum(b < 160 for b in pix.samples) < 200:
                    raise ValueError("Page lacks Chinese text or visible marks " + fmt)
                count += chars
                text += page_text
            if fmt in {"xls", "ods"} and "200.00" not in "".join(text.split()):
                raise ValueError("Spreadsheet sum missing " + fmt)
            report["documents"].append({"format": fmt, "pages": len(doc), "chinese_chars": count,
                                        "source_unchanged": True, "bytes": pdf.stat().st_size,
                                        "producer": doc.metadata.get("producer", "")})
    (root / "readback.json").write_text(json.dumps(report, indent=2), encoding="utf8")
    print("PASS", len(originals), "legacy and open formats, Chinese text, page count, bytes and originals")


if __name__ == "__main__":
    main()
