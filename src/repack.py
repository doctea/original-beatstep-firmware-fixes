import sys, struct
BASE=0x08002000
def frames(b):
    out=[];p=0
    while p<len(b):
        L=int.from_bytes(b[p:p+2],'big'); out.append(bytearray(b[p+2:p+2+L])); p+=2+L
    return out
def cmds(f):
    """yield (cmd, pos, addr, n) for commands in a frame body (excl. checksum)"""
    p=4; end=len(f)-2
    while p<end:
        c=f[p]
        if c in (0x09,0x0A,0x0B):
            a=int.from_bytes(f[p+1:p+4],'big'); n=int.from_bytes(f[p+4:p+6],'big')
            yield c,p,a,n
            p+=6+(n if c==0x0A else 0)
        else: break          # 0D/0E tail / pad byte
def fix_ck(f):
    f[-2:]=((-sum(f[:-2]))&0xffff).to_bytes(2,'little')
def image_of(fr):
    img=bytearray(b'\xff'*(0xD800-0x2000)); buf=bytearray(b'\xff'*0x400)
    for f in fr:
        for c,p,a,n in cmds(f):
            if c==0x0A: buf[a:a+n]=f[p+6:p+6+n]
            elif c==0x0B: img[a-0x2000:a-0x2000+n]=buf[:n]; buf=bytearray(b'\xff'*0x400)
    return img
def apply_image(fr,new):
    pend=[]
    for f in fr:
        for c,p,a,n in cmds(f):
            if c==0x0A: pend.append((f,p,a,n))
            elif c==0x0B:
                for (g,q,off,m) in pend:
                    src=a-0x2000+off; g[q+6:q+6+m]=new[src:src+m]
                pend=[]
    for f in fr: fix_ck(f)
def serialize(fr):
    return b''.join(len(f).to_bytes(2,'big')+bytes(f) for f in fr)
def img_sum_fix(img):
    img[-2:]=((-sum(img[:-2]))&0xffff).to_bytes(2,'little')
if __name__=='__main__':
    src,out=sys.argv[1],sys.argv[2]
    patches=sys.argv[3:]        # addr:file
    raw=bytes.fromhex(open(src).read().strip())
    fr=frames(raw)
    img=image_of(fr)
    assert serialize(fr)==raw
    new=bytearray(img)
    for pa in patches:
        a,fn=pa.split(':'); a=int(a,16); d=open(fn,'rb').read()
        new[a-BASE:a-BASE+len(d)]=d
    img_sum_fix(new)
    apply_image(fr,new)
    data=serialize(fr)
    assert image_of(frames(data))==new
    open(out,'w').write(data.hex().upper())
    print('frames',len(fr),'bytes changed in image',sum(x!=y for x,y in zip(img,new)),
          'image cksum',hex(int.from_bytes(new[-2:],'little')))
