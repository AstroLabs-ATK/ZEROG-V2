#!/usr/bin/env python3
"""Read a VPK with libarchive (the library VitaShell uses), the way VitaShell's archiveOpen does:
support_format_all + filter_all, walk every header, read every entry's data. Reports any non-OK result."""
import ctypes, sys
la=ctypes.CDLL('libarchive.so.13')
la.archive_read_new.restype=ctypes.c_void_p
la.archive_entry_pathname.restype=ctypes.c_char_p; la.archive_entry_pathname.argtypes=[ctypes.c_void_p]
la.archive_entry_size.restype=ctypes.c_int64; la.archive_entry_size.argtypes=[ctypes.c_void_p]
la.archive_entry_mode.restype=ctypes.c_uint; la.archive_entry_mode.argtypes=[ctypes.c_void_p]
la.archive_error_string.restype=ctypes.c_char_p; la.archive_error_string.argtypes=[ctypes.c_void_p]
la.archive_read_data.restype=ctypes.c_ssize_t; la.archive_read_data.argtypes=[ctypes.c_void_p,ctypes.c_void_p,ctypes.c_size_t]
for f in ('archive_read_support_filter_all','archive_read_support_format_all','archive_read_free','archive_read_has_encrypted_entries'):
    getattr(la,f).argtypes=[ctypes.c_void_p]
la.archive_read_open_filename.argtypes=[ctypes.c_void_p,ctypes.c_char_p,ctypes.c_size_t]
la.archive_read_next_header.argtypes=[ctypes.c_void_p,ctypes.POINTER(ctypes.c_void_p)]
for p in sys.argv[1:]:
    a=la.archive_read_new(); la.archive_read_support_filter_all(a); la.archive_read_support_format_all(a)
    print('==',p)
    r=la.archive_read_open_filename(a,p.encode(),0x10000)
    if r!=0: print('  OPEN FAILED',r,la.archive_error_string(a)); continue
    print('  encrypted entries:',la.archive_read_has_encrypted_entries(a))
    e=ctypes.c_void_p(); buf=ctypes.create_string_buffer(0x10000); n=0
    while True:
        r=la.archive_read_next_header(a,ctypes.byref(e))
        if r==1: break
        if r!=0: print('  HEADER NOT OK',r,la.archive_error_string(a)); break
        tot=0
        while True:
            k=la.archive_read_data(a,buf,len(buf))
            if k<0: print('  DATA ERROR',la.archive_error_string(a)); break
            if k==0: break
            tot+=k
        n+=1
        if n<=4: print(f'  {la.archive_entry_pathname(e).decode()} size={la.archive_entry_size(e)} read={tot} mode={oct(la.archive_entry_mode(e))}')
    print(f'  {n} entries, end ok' if r==1 else '  stopped early'); la.archive_read_free(a)
