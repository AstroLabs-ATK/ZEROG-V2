#!/usr/bin/env python3
"""Emulate VitaShell v2.02 (Jan 2020) checkForUnsafeImports(segment) on a VPK's eboot.bin.
v2.02 assumes the decompressed first segment starts with an ELF header (fixed upstream in #581, Sep 2020)."""
import sys, zipfile, struct, zlib
def segs(e):
    sh=e[4:0x88]; elf1,phoff,sioff=[struct.unpack('<Q',sh[o:o+8])[0] for o in (0x3C,0x44,0x54)]
    eh=e[elf1:elf1+52]; phnum=struct.unpack('<H',eh[44:46])[0]
    ph=[struct.unpack('<8I',e[phoff+i*32:phoff+i*32+32]) for i in range(phnum)]
    si=[struct.unpack('<4Q',e[sioff+i*32:sioff+i*32+32]) for i in range(phnum)]
    out=b''
    for p,s in zip(ph,si):
        c=e[s[0]:s[0]+s[1]]; out+=(zlib.decompress(c) if s[2]==2 else c)[:p[4]].ljust(p[4],b'\0')
    return out
for v in sys.argv[1:]:
    e=zipfile.ZipFile(v).read('eboot.bin'); b=segs(e); print('==',v)
    print('  decompressed segment 0 starts with', b[:4])
    if b[:4]!=b'\x7fELF': print('  -> v2.02 returns INVALID_MAGIC (negative) -> treated as "unsafe": warning dialog, no crash'); continue
    phoff=struct.unpack('<I',b[28:32])[0]; entry=struct.unpack('<I',b[24:28])[0]
    seg=entry>>30; off=entry&0x3FFFFFFF
    p=struct.unpack('<8I',b[phoff+seg*32:phoff+seg*32+32]); text=p[1]; mi=text+off
    print(f'  embedded ELF: e_phoff={phoff:#x} entry={entry:#x} seg{seg} p_offset={p[1]:#x} p_vaddr={p[2]:#x}; modinfo at +{mi:#x} of {len(b):#x}')
    if mi+0x34>len(b): print('  -> MODULE INFO PAST END OF BUFFER: v2.02 reads stray memory (crash risk)'); continue
    impTop,impBtm=struct.unpack('<2I',b[mi+0x2C:mi+0x34]); print(f'  impTop={impTop:#x} impBtm={impBtm:#x}')
    if not impTop<=impBtm<=len(b)-text: print('  -> IMPORT RANGE INVALID: v2.02 walks stray memory (crash risk)')
    else: print('  -> layout readable by v2.02')
