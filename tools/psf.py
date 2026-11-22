import gzip, struct, sys
def load(path):
    d=gzip.open(path).read()
    if d[:4]==b'\x72\xb5\x4a\x86':
        hl,flags,n,cs,h,w=struct.unpack('<6I',d[8:32]); hdr=struct.unpack('<I',d[8:12])[0]
        off=struct.unpack('<I',d[8:12])[0]
        glyphs=[d[off+i*cs:off+(i+1)*cs] for i in range(n)]
        m={}
        p=off+n*cs
        if flags&1:
            for i in range(n):
                # utf8 seqs separated by 0xFE (seq start), terminated 0xFF
                end=d.index(b'\xff',p); ent=d[p:end]; p=end+1
                parts=ent.split(b'\xfe')
                for ch in parts[0].decode('utf8'):
                    m.setdefault(ord(ch),i)
        return glyphs,m,w,h
    else:
        mode,cs=d[2],d[3]; n=512 if mode&1 else 256
        glyphs=[d[4+i*cs:4+(i+1)*cs] for i in range(n)]
        m={}; p=4+n*cs
        if mode&2:
            for i in range(n):
                while True:
                    u=struct.unpack('<H',d[p:p+2])[0]; p+=2
                    if u==0xFFFF: break
                    if u==0xFFFE: continue
                    m.setdefault(u,i)
        return glyphs,m,8,cs
if __name__=='__main__':
    for f in sys.argv[1:]:
        g,m,w,h=load(f)
        need=[0x2550,0x2551,0x2554,0x2591,0x2592,0x2593,0x25B2,0x25BC,0x25C4,0x25BA,0x263A,0x2302,0x221A,0x2190,0x2195,0x266A,0x25A0,0x2022]
        print(f.split('/')[-1],len(g),w,h,len(m),'missing',[hex(x) for x in need if x not in m])
