"""Generate original XLSX / PPTX test cases. Requires openpyxl and python-pptx."""
from datetime import datetime
from pathlib import Path
import sys
from openpyxl import Workbook
from openpyxl.styles import Font, PatternFill, Alignment
from openpyxl.worksheet.page import PageMargins
from pptx import Presentation
from pptx.dml.color import RGBColor
from pptx.util import Inches, Pt
from pptx.enum.shapes import MSO_SHAPE


def make_book(dest):
    book = Workbook()
    book.properties.creator = "YFBox"
    book.properties.lastModifiedBy = "YFBox"
    sheet = book.active
    sheet.title = "测量结果"
    sheet.merge_cells("A1:C1")
    sheet["A1"] = "运动实验 · 数据核对"
    for row in [("项目", "时间（秒）", "位移（米）"), ("第一次", 1, 123.45),
                ("第二次", 2, 76.55), ("合计", "=SUM(B3:B4)", "=SUM(C3:C4)")]:
        sheet.append(row)
    for letter in "ABC":
        sheet.column_dimensions[letter].width = 23
    for i in range(1, 6):
        sheet.row_dimensions[i].height = 48 if i == 1 else 34
        for cell in sheet[i]:
            bg = ["2353CB", "DBE8FE", "F5F8FF", "F5F8FF", "D9F8EC"][i-1]
            cell.fill = PatternFill("solid", fgColor=bg)
            cell.font = Font(name="微软雅黑", bold=i in (1, 2, 5), size=17 if i == 1 else 13,
                             color="FFFFFF" if i == 1 else "132951")
            cell.alignment = Alignment(vertical="center", horizontal="center")
    for i in range(3, 6):
        sheet[f"C{i}"].number_format = "0.00"
    sheet.print_area = "A1:C5"
    sheet.page_setup.paperSize = sheet.PAPERSIZE_A4
    sheet.page_margins = PageMargins(left=.45, right=.45, top=.6, bottom=.5, header=.1, footer=.1)
    with (dest / "测量数据 求和.xlsx").open("xb") as f:
        book.save(f)


def make_slides(dest):
    deck = Presentation()
    deck.core_properties.author = "YFBox"
    deck.core_properties.last_modified_by = "YFBox"
    deck.core_properties.created = datetime(2026, 1, 1)
    deck.slide_width, deck.slide_height = Inches(12), Inches(6.75)
    for number, (title, formula, color) in enumerate([
        ("直线运动", "x = 12t", "205ADB"), ("匀加速运动", "x = 6t²", "007E72")], 1):
        slide = deck.slides.add_slide(deck.slide_layouts[6])
        for x, y, txt, size, ink in [
            (0.74, 0.61, f"运动实验  /  0{number}", 19, color),
            (0.74, 1.55, title, 40, "16294C"), (0.74, 2.68, formula, 30, color),
            (0.74, 5.55, f"YFBox   ·   {number} / 2", 16, "4C607E")]:
            t = slide.shapes.add_textbox(Inches(x), Inches(y), Inches(6.5), Inches(1))
            r = t.text_frame.paragraphs[0].add_run()
            r.text = txt
            r.font.name = "Microsoft YaHei"
            r.font.size = Pt(size)
            r.font.bold = size >= 30
            r.font.color.rgb = RGBColor.from_string(ink)
        for k in range(1, 6):
            height = 3.65 * (k/5)**number
            rect = slide.shapes.add_shape(MSO_SHAPE.RECTANGLE, Inches(6.1+k*.83),
                                          Inches(5.0-height), Inches(.52), Inches(height))
            rect.fill.solid()
            rect.fill.fore_color.rgb = RGBColor.from_string(color)
            rect.line.fill.background()
    with (dest / "运动实验 两页.pptx").open("xb") as f:
        deck.save(f)


if __name__ == "__main__":
    root = Path(sys.argv[1])
    root.mkdir(exist_ok=True, parents=True)
    make_book(root)
    make_slides(root)
