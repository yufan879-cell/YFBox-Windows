"""Synthetic, non-user documents for the local integration checks."""
import sys, zipfile, pathlib, struct, zlib
root = pathlib.Path(sys.argv[1]).resolve()
root.mkdir(parents=True, exist_ok=True)
def chunk(name, data):
    return struct.pack('>I', len(data)) + name + data + struct.pack('>I', zlib.crc32(name + data))
image = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB',100,100,8,2,0,0,0)) + chunk(b'IDAT', zlib.compress((b'\0' + b'\x06\x76\xee'*100)*100)) + chunk(b'IEND',b'')
xml = '<?xml version="1.0" encoding="UTF-8"?>'
ns = 'http://schemas.openxmlformats.org/'
docrel = ns + 'officeDocument/2006/relationships'
rels = ns + 'package/2006/relationships'
with zipfile.ZipFile(root / '中文公式图表.docx','x',zipfile.ZIP_DEFLATED) as f:
    f.writestr('[Content_Types].xml',xml+f'<Types xmlns="{ns}package/2006/content-types"><Default Extension="rels" ContentType="application/vnd.openxmlformats-package.relationships+xml"/><Default Extension="xml" ContentType="application/xml"/><Default Extension="png" ContentType="image/png"/><Override PartName="/word/document.xml" ContentType="application/vnd.openxmlformats-officedocument.wordprocessingml.document.main+xml"/></Types>')
    f.writestr('_rels/.rels',xml+f'<Relationships xmlns="{rels}"><Relationship Id="r1" Type="{docrel}/officeDocument" Target="word/document.xml"/></Relationships>')
    f.writestr('word/_rels/document.xml.rels',xml+f'<Relationships xmlns="{rels}"><Relationship Id="r2" Type="{docrel}/image" Target="media/figure.png"/></Relationships>')
    f.writestr('word/media/figure.png',image)
    f.writestr('word/document.xml',xml+f'''<w:document xmlns:w="{ns}wordprocessingml/2006/main" xmlns:m="{ns}officeDocument/2006/math" xmlns:r="{docrel}" xmlns:wp="{ns}drawingml/2006/wordprocessingDrawing" xmlns:a="{ns}drawingml/2006/main" xmlns:pic="{ns}drawingml/2006/picture"><w:body>
<w:p><w:r><w:t>中文物理实验报告</w:t></w:r></w:p>
<w:p><m:oMath><m:r><m:t>E=0.5m</m:t></m:r><m:sSup><m:e><m:r><m:t>v</m:t></m:r></m:e><m:sup><m:r><m:t>2</m:t></m:r></m:sup></m:sSup></m:oMath></w:p>
<w:tbl><w:tblPr><w:tblW w:w="6000" w:type="dxa"/><w:tblBorders><w:top w:val="single" w:sz="8"/><w:bottom w:val="single" w:sz="8"/></w:tblBorders></w:tblPr><w:tblGrid><w:gridCol w:w="3000"/><w:gridCol w:w="3000"/></w:tblGrid><w:tr><w:tc><w:p><w:r><w:t>测量值</w:t></w:r></w:p></w:tc><w:tc><w:p><w:r><w:t>123.45</w:t></w:r></w:p></w:tc></w:tr></w:tbl>
<w:p><w:r><w:drawing><wp:inline><wp:extent cx="914400" cy="914400"/><wp:docPr id="1" name="figure"/><a:graphic><a:graphicData uri="{ns}drawingml/2006/picture"><pic:pic><pic:nvPicPr><pic:cNvPr id="1" name="figure"/><pic:cNvPicPr/></pic:nvPicPr><pic:blipFill><a:blip r:embed="r2"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill><pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="914400" cy="914400"/></a:xfrm><a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr></pic:pic></a:graphicData></a:graphic></wp:inline></w:drawing></w:r></w:p></w:body></w:document>''')
