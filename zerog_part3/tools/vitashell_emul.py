#!/usr/bin/env python3
"""Emulate VitaShell's archiveCheckFilesForUnsafeFself() + uncompressBuffer() + checkForUnsafeImports()
(archive.c / elf.c, VitaShell master) on the eboot.bin inside a VPK, with bounds checks where VitaShell has none."""
import sys, zipfile, struct, zlib
def run(vpk):
    z=zipfile.ZipFile(vpk); e=z.read('eboot.bin'); out=[]
    say=lambda *a: out.append(' '.join(str(x) for x in a))
    if e[:4]!=b'SCE\0': return ['not SCE']
    sh=e[4:4+0x84]                      # VitaShell reads magic, then 0x84 bytes
    elf1,phoff,sioff=[struct.unpack('<Q',sh[o:o+8])[0] for o in (0x3C,0x44,0x54)]
    authid=struct.unpack('<Q',sh[0x7C:0x84])[0]
    say(f'elf1_offset={elf1:#x} phdr_offset={phoff:#x} section_info_offset={sioff:#x} authid={authid:#x}')
    buf=e[elf1:]                         # buffer = data from elf1_offset on
    eh=buf[:52]; ok_elf=eh[:4]==b'\x7fELF'; say('ELF magic ok' if ok_elf else 'ELF magic BAD')
    e_entry=struct.unpack('<I',eh[24:28])[0]; e_phnum=struct.unpack('<H',eh[44:46])[0]
    ph=[struct.unpack('<8I',buf[phoff-elf1+i*32:phoff-elf1+i*32+32]) for i in range(e_phnum)]
    si=[struct.unpack('<4Q',buf[sioff-elf1+i*32:sioff-elf1+i*32+32]) for i in range(e_phnum)]
    for i,(p,s) in enumerate(zip(ph,si)):
        say(f' seg{i}: type={p[0]:#x} vaddr={p[2]:#x} filesz={p[4]:#x} memsz={p[5]:#x} | info off={s[0]:#x} len={s[1]:#x} comp={s[2]} enc={s[3]}')
    seg0=buf[si[0][0]-elf1:]
    data=seg0
    if seg0[:1]==b'\x78':
        total=sum(p[4] for p in ph); outb=bytearray(); fail=None
        for i,(p,s) in enumerate(zip(ph,si)):
            off=s[0]-si[0][0]; chunk=seg0[off:off+s[1]]
            if s[2]==1: outb+=chunk[:p[4]].ljust(p[4],b'\0'); continue
            try:
                d=zlib.decompressobj(); r=d.decompress(chunk, p[4])
                if not d.eof: raise zlib.error('output larger than p_filesz or stream incomplete')
                if len(r)>p[4]: raise zlib.error('overflow')
                outb+=r.ljust(p[4],b'\0')
            except zlib.error as ex: fail=f'seg{i}: {ex}'; break
        if fail: say('UNCOMPRESS FAILS ->',fail,'-> VitaShell parses COMPRESSED bytes as code (wild pointers, possible crash)'); 
        else: data=bytes(outb); say(f'uncompress ok, {len(data)} bytes')
    else: say('segment not zlib (first byte',seg0[:1],'), used as-is')
    seg=e_entry>>30; off=e_entry&0x3FFFFFFF
    text=seg*ph[seg][4]                  # VitaShell's loop adds phdr[segment].p_filesz 'segment' times
    say(f'e_entry={e_entry:#x} -> segment {seg}, modinfo at data+{text+off:#x} (data len {len(data):#x})')
    mi=text+off
    if mi+0x34>len(data): say('MODULE INFO OUT OF BOUNDS -> crash risk'); return out
    name=data[mi+4:mi+31].split(b'\0')[0]
    expTop,expBtm,impTop,impBtm=struct.unpack('<4I',data[mi+0x24:mi+0x34])
    say(f'module name {name!r} impTop={impTop:#x} impBtm={impBtm:#x}')
    if not (impTop<=impBtm<=len(data)-text): say('IMPORT RANGE OUT OF BOUNDS -> crash risk'); return out
    i=impTop; libs=[]; vaddr=ph[seg][2]
    while i<impBtm:
        size=struct.unpack('<H',data[text+i:text+i+2])[0]
        if size==0x34:   # 3.xx table: size,ver,attr,nfunc,nvar,ntls,res, module_nid, lib_name, ...
            nfunc=struct.unpack('<H',data[text+i+6:text+i+8])[0]; ln=struct.unpack('<I',data[text+i+0x14:text+i+0x18])[0]
        elif size==0x24:
            nfunc=struct.unpack('<H',data[text+i+6:text+i+8])[0]; ln=struct.unpack('<I',data[text+i+0x10:text+i+0x14])[0]
        else: say(f'unknown import size {size:#x} at {i:#x} -> walk would go wrong'); break
        lo=text+ln-vaddr
        if not 0<=lo<len(data): say(f'lib name ptr out of bounds ({ln:#x})'); break
        libs.append((data[lo:data.index(b'\0',lo)].decode('latin1'),nfunc)); i+=size
        if size==0: break
    say('imports:',', '.join(f'{l}({n})' for l,n in libs))
    unsafe=[l for l,_ in libs if l in('ScePromoterUtil','SceShellSvc','SceVshBridge')]
    say('unsafe libs:',unsafe or 'none', '| authid safe' if authid==0x2F00000000000002 else '| authid UNSAFE')
    return out
for v in sys.argv[1:]:
    print('==',v); [print(' ',l) for l in run(v)]
