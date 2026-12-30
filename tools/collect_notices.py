"""Collect the exact Qt/MinGW notices for the preview kit. Build-time only."""
import json
from pathlib import Path
from argparse import ArgumentParser
import re
import shutil

parser = ArgumentParser()
parser.add_argument('qt', type=Path, help='Qt 6.11.3 kit containing sbom/')
parser.add_argument('sources', type=Path, help='Contents of Qt base and translations source archives')
parser.add_argument('mingw', type=Path, help='Qt MinGW 13.1 compiler root')
options = parser.parse_args()
source = options.sources / 'qtbase-everywhere-src-6.11.3'
ts = options.sources / 'qttranslations-everywhere-src-6.11.3'
notices = Path(__file__).resolve().parents[1] / 'licenses'
notices.mkdir(exist_ok=True)
for name in ['LGPL-3.0-only', 'GPL-3.0-only']:
    shutil.copyfile(source / 'LICENSES' / (name+'.txt'), notices / (name+'.txt'))

packages = json.loads((options.qt / 'sbom' / 'qtbase-6.11.3.spdx.json').read_text('utf-8'))['packages']
selected = {p['name'].split('_Attribution_', 1)[1] for p in packages if '_Attribution_' in p['name']
            and p['name'].startswith(('Core_', 'Gui_', 'Widgets_', 'QJpegPlugin_', 'QWindowsIntegrationPlugin_', 'Bundled'))}
selected.update(['freetype', 'pcre2', 'harfbuzz-ng', 'libjpeg', 'libpng', 'zlib'])
records = {}
for meta in sorted(source.rglob('qt_attribution.json')):
    data = json.loads(meta.read_text(encoding='utf-8'), strict=False)
    for r in data if isinstance(data, list) else [data]:
        if r.get('Id') in selected:
            records[r['Id']] = (meta.parent, r)
missing = selected - set(records)
if missing:
    raise SystemExit('Missing notice records: '+repr(missing))


def read(path):
    data = path.read_bytes()
    try:
        return data.decode('utf-8-sig').strip()
    except UnicodeDecodeError:
        return data.decode('latin1').strip()


parts = ['Qt Base 6.11.3 for Windows x86_64 • notices from qt_attribution.json and SPDX inventory',
         'Copyright (C) The Qt Company Ltd. and other contributors.',
         'This software is based in part on the work of the Independent JPEG Group.']
for key in sorted(selected):
    base, record = records[key]
    title = record['Name']+' '+str(record.get('Version', '') or '')
    part = ['\n'+'='*68, title.strip(), record['Id'], record.get('Homepage', ''), record['LicenseId']]
    copyright_text = record.get('Copyright', '')
    part += copyright_text if isinstance(copyright_text, list) else [copyright_text]
    if record.get('CopyrightFile'):
        part.append(read(base / record['CopyrightFile']))
    files = list(record.get('LicenseFiles', []))
    if record.get('LicenseFile'):
        files.append(record['LicenseFile'])
    if files:
        for file in files:
            part.append(read(base / file))
    else:
        for tag in re.split(r'\s+(?:AND|OR)\s+', record['LicenseId']):
            part.append(read(source / 'LICENSES' / (tag.strip('()')+'.txt')))
    parts.append('\n'.join(p for p in part if p))
parts.extend(['\n'+'='*68, 'Qt Translations 6.11.3 • qtbase_zh_CN.qm',
              'Copyright (C) The Qt Company Ltd. and other contributors.', read(ts / 'LICENSES' / 'BSD-3-Clause.txt')])
(notices / 'Qt-THIRD-PARTY.txt').write_text('\n'.join(parts)+'\n', encoding='utf-8', newline='\n')
tool = options.mingw / 'licenses'
texts = ['MinGW-w64 GCC 13.1.0 x86_64 • libgcc_s_seh-1.dll, libstdc++-6.dll, libwinpthread-1.dll',
         'See also GPL-3.0-only.txt in this directory.']
for name in ['gcc/COPYING.RUNTIME', 'mingw-w64/COPYING', 'mingw-w64/COPYING.MinGW-w64-runtime.txt',
             'mingw-w64/COPYING.MinGW-w64.txt', 'winpthreads/COPYING']:
    texts.extend(['\n'+'='*68, name, read(tool / name)])
(notices / 'MinGW-RUNTIME.txt').write_text('\n'.join(texts)+'\n', encoding='utf-8', newline='\n')
print(f'Included {len(selected)} attribution records, translations, runtime and LGPL/GPL texts.')
