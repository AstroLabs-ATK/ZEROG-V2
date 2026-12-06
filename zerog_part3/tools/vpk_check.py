#!/usr/bin/env python3
"""Static VPK checker: zip layout, param.sfo fields, SELF/ELF headers. Compare two VPKs with --ref."""
import sys, zipfile, struct, hashlib, io
def sfo(d):
    m,v,kt,dt,n=struct.unpack('<5I',d[:20]); assert m==0x46535000,'bad SFO magic'
    out={}
    for i in range(n):
        ko,fmt,ln,mx,do=struct.unpack('<HHIII',d[20+i*16:36+i*16])
        k=d[kt+ko:d.index(b'\0',kt+ko)].decode(); raw=d[dt+do:dt+do+ln]
        out[k]=struct.unpack('<I',raw[:4])[0] if fmt==0x404 else raw.rstrip(b'\0').decode('latin1')
    return out
def selfinfo(e):
    r={}
    r['magic']=e[:4]; r['size']=len(e)
    if e[:4]!=b'SCE\0': return r
    m,ver,sdk,htype,mdoff,hlen,dlen=struct.unpack('<IIHHIQQ',e[:32]); r.update(ver=ver,htype=htype,hlen=hlen,data_len=dlen)
    flen=struct.unpack('<Q',e[0x20:0x28])[0]; appinfo,elfoff=struct.unpack('<QQ',e[0x38:0x48]); r['file_length']=flen; r['elfoff']=elfoff
    eh=e[elfoff:elfoff+52]; r['elf_magic']=eh[:4]
    if eh[:4]==b'\x7fELF':
        et,em=struct.unpack('<HH',eh[16:20]); r.update(e_type=hex(et),e_machine=em)
    ai=appinfo
    if ai and ai+32<=len(e):
        authid,vendor,stype,ver2=struct.unpack('<QIIQ',e[ai:ai+24]); r.update(authid=hex(authid),self_type=stype)
    return r
def check(p):
    probs=[]; info={}
    raw=open(p,'rb').read(); info['sha256']=hashlib.sha256(raw).hexdigest(); info['bytes']=len(raw)
    z=zipfile.ZipFile(io.BytesIO(raw)); bad=z.testzip()
    if bad: probs.append('CRC error in '+bad)
    names={}
    for i in z.infolist():
        names[i.filename]=i
        if i.compress_type not in (0,8): probs.append(f'{i.filename}: compression {i.compress_type}')
        if i.flag_bits&1: probs.append(f'{i.filename}: encrypted')
        if '\\' in i.filename or i.filename.startswith('/'): probs.append(f'bad path {i.filename}')
    info['files']={n:(i.file_size,i.compress_type,hex(i.flag_bits)) for n,i in names.items()}
    for need in ('eboot.bin','sce_sys/param.sfo'):
        if need not in names: probs.append('missing '+need)
    if 'sce_sys/param.sfo' in names:
        s=sfo(z.read('sce_sys/param.sfo')); info['sfo']=s
        t=s.get('TITLE_ID','')
        if len(t)!=9 or not (t[:4].isalpha() and t[:4].isupper() and t[4:].isdigit()): info['note']=f'TITLE_ID {t!r} is not the retail AAAA00000 form (homebrew such as VITASHELL works anyway)'
        if s.get('CATEGORY')!='gd': probs.append('CATEGORY '+str(s.get('CATEGORY')))
        for k in ('APP_VER','VERSION'):
            v=s.get(k,'')
            if len(v)!=5 or v[2]!='.': probs.append(f'{k} {v!r} not NN.NN')
    if 'eboot.bin' in names:
        si=selfinfo(z.read('eboot.bin')); info['self']=si
        if si['magic']!=b'SCE\0': probs.append('eboot not a SELF')
        elif si.get('elf_magic')!=b'\x7fELF': probs.append('no ELF inside SELF')
        elif si.get('file_length',0)>si['size']: probs.append(f"SELF truncated: header says {si['file_length']} bytes, file has {si['size']}")
    return info,probs
if __name__=='__main__':
    args=sys.argv[1:]; ref=None
    if '--ref' in args: i=args.index('--ref'); ref=args[i+1]; del args[i:i+2]
    res={}
    for p in args+([ref] if ref else []):
        info,probs=check(p); res[p]=info
        print('==',p); [print(' ',k,v) for k,v in info.items()]
        print('  PROBLEMS:' if probs else '  no structural problems', *probs, sep='\n    ')
    if ref:
        R=res[ref]
        for p in args:
            A=res[p]; print(f'== diff {p} vs ref')
            for k in sorted(set(A.get('sfo',{}))|set(R.get('sfo',{}))):
                if A['sfo'].get(k)!=R['sfo'].get(k): print(f'  sfo {k}: {A["sfo"].get(k)!r} vs {R["sfo"].get(k)!r}')
            for k in set(A['self'])|set(R['self']):
                if k!='size' and A['self'].get(k)!=R['self'].get(k): print(f'  self {k}: {A["self"].get(k)} vs {R["self"].get(k)}')
            if set(A['files'])!=set(R['files']): print('  files differ', set(A['files'])^set(R['files']))
