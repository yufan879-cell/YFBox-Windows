"""Check only the synthetic sample PDFs. Requires PyMuPDF, not used by YFBox."""
import argparse
import hashlib
import json
from pathlib import Path
import unicodedata

import pymupdf

p = argparse.ArgumentParser()
p.add_argument("output", type=Path)
p.add_argument("--forward", type=Path)
p.add_argument("--reverse", type=Path)
p.add_argument("--office", type=Path, action="append", default=[])
a = p.parse_args()
a.output.mkdir(parents=True, exist_ok=False)
records = []


def demand(value, label):
    if not value:
        raise RuntimeError(label)


def render(path, entry):
    pages = []
    with pymupdf.open(path) as pdf:
        demand(not pdf.needs_pass and not pdf.is_repaired, entry + " damaged or encrypted")
        for i, page in enumerate(pdf):
            pix = page.get_pixmap(colorspace=pymupdf.csRGB, alpha=False)
            name = f"{entry}-{i+1}"
            pix.save(str(a.output/(name+".png")))
            raw = pix.samples
            width, height = pix.width, pix.height
            blues_rows = [0]*height
            blues_cols = [0]*width
            teal = 0
            for j in range(0, len(raw), 3):
                r, g, b = raw[j:j+3]
                if b>145 and b-r>72 and b-g>46:
                    y, x = divmod(j//3, width)
                    blues_rows[y] += 1
                    blues_cols[x] += 1
                if g>90 and g-r>59 and g>b and b>40:
                    teal += 1
            text = "".join(unicodedata.normalize("NFKC",page.get_text()).split())
            row = dict(page=name, size_pt=[round(page.rect.width,1),round(page.rect.height,1)],
                       text=text, blue_pixels=sum(blues_rows), green_pixels=teal,
                       raster_sha256=hashlib.sha256(raw).hexdigest(),
                       four_blue_edges=(max(blues_rows[:height//5]) > width*.8 and
                                        max(blues_rows[-height//5:]) > width*.8 and
                                        max(blues_cols[:width//5]) > height*.8 and
                                        max(blues_cols[-width//5:]) > height*.8))
            pages.append(row)
            records.append(row)
    return pages


def check_merge(path, entry, reverse):
    pages = render(path, entry)
    demand(len(pages)==2, "two A4 pages")
    for i,row in enumerate(pages):
        demand(row["size_pt"]==[595,842] and row["four_blue_edges"], "A4 or clipped border")
        demand((row["green_pixels"]>500) == (i==int(not reverse)), "wrong graph order")
    return pages


def check_office(root, prefix):
    doc = render(root/"中文公式图表.pdf", prefix+"-docx")
    demand(len(doc)==1 and all(term in doc[0]["text"] for term in
           ["中文物理实验报告","E=0.5mv2","测量值","123.45"]) and doc[0]["blue_pixels"]>2000,
           "missing formula, number or blue square")
    sheet = render(root/"测量数据 求和.pdf", prefix+"-xlsx")
    demand(len(sheet)==1 and all(term in sheet[0]["text"] for term in
           ["数据核对","第一次","123.45","第二次","76.55","合计","200.00"]), "spreadsheet cells")
    slides = render(root/"运动实验 两页.pdf", prefix+"-pptx")
    demand(len(slides)==2 and "直线运动" in slides[0]["text"] and "x=12t" in slides[0]["text"]
           and "匀加速运动" in slides[1]["text"] and "x=6t2" in slides[1]["text"]
           and slides[0]["blue_pixels"]>4000 and slides[1]["green_pixels"]>4000, "slides")


if a.forward:
    forward = check_merge(a.forward,"forward",False)
if a.reverse:
    reverse = check_merge(a.reverse,"reverse",True)
if a.forward and a.reverse:
    demand([r["raster_sha256"] for r in forward] == [r["raster_sha256"] for r in reverse[::-1]],
           "reversed pixels differ")
for n,root in enumerate(a.office):
    check_office(root,f"office{n+1}")
demand(records, "no inputs")
(a.output/"pages.json").write_text(json.dumps(records,indent=2,ensure_ascii=False),encoding="utf8")
print(f"PASS: {len(records)} pages rendered and checked. Renderer PyMuPDF {pymupdf.VersionBind}.")
