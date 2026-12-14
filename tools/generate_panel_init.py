#!/usr/bin/env python3
"""Convert data from a locally obtained, officially published DFRobot demo."""
import argparse
import hashlib
import pathlib
import re
import subprocess

SHA256 = '1842a95e86769286697720bba79107244f52435a2edf5b9d4949b8e79d943b33'
ENTRY = 'ST77916_LVGL_DEMO/scr_st77916.h'
OUTPUT = pathlib.Path(__file__).resolve().parent.parent / 'MayloQuotaDial' / 'DFR1221NativeInit.h'

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('official_rar', type=pathlib.Path)
    p.add_argument('--bsdtar', default='bsdtar',
                   help='libarchive bsdtar executable (use tar on macOS)')
    args = p.parse_args()
    if args.official_rar.stat().st_size > 8_000_000:
        p.error('Unexpected archive size')
    if hashlib.sha256(args.official_rar.read_bytes()).hexdigest() != SHA256:
        p.error('Archive checksum differs; stop and review the vendor download')
    src = subprocess.check_output(
        [args.bsdtar, '-xOf', str(args.official_rar.resolve()), ENTRY],
        text=True, encoding='utf-8',
    )
    table = re.search(r'\blcd_init_cmd\s*\[\s*\]\s*=\s*\{(.*?)^\s*\};', src, flags=re.M | re.S)
    if table is None:
        p.error('Vendor table not found')
    row = re.compile(r'\{\s*(0[xX][\da-fA-F]+)\s*,\s*\(\s*uint8_t\s*\[\s*\]\s*\)\s*\{([^{}]*)\}\s*,\s*(\d+)\s*,\s*(\d+)\s*\}\s*,?')
    payload=[]
    for match in row.finditer(table.group(1)):
        cmd, data, count, delay=match.groups()
        values=[int(x.strip(),0) for x in data.split(',') if x.strip()]
        if len(values)!=int(count) or len(values)>14 or not all(0<=x<=255 for x in values):
            p.error('Unexpected table row')
        payload.append(f'  {{0x{int(cmd,16):02X}, {count}, {delay}, {{'+', '.join(f'0x{b:02X}' for b in values)+'}},')
    if len(payload)<100 or re.sub(r'//[^\n]*|\s+','',row.sub('',table.group(1))):
        p.error('Table is incomplete or contains unrecognized syntax')
    OUTPUT.write_text('#pragma once\n#include <cstdint>\n'
        '// Generated from the separately downloaded DFRobot official demo; do not redistribute.\n'
        'struct DFR1221InitCommand { uint8_t cmd, count; uint16_t waitMs; uint8_t data[14]; };\n'
        'static constexpr DFR1221InitCommand dfr1221NativeInit[] = {\n'+'\n'.join(payload)+'\n};\n')
    print(f'Generated {OUTPUT.name}: {len(payload)} initialization commands')

if __name__=='__main__':
    main()
