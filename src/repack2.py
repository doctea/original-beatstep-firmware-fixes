import sys, subprocess
sys.path.insert(0,'.')
from repack import frames, image_of, serialize, cmds
BASE=0x08002000
src, elf, out = sys.argv[1:4]
raw=bytes.fromhex(open(src).read().strip()); fr=frames(raw)
assert serialize(fr)==raw
img=image_of(fr); new=bytearray(img)
secs=['.hook7','.tramp','.hook2','.hook4','.hook','.hook8','.hook6','.hook5','.hook3','.hook9','.text2','.text3','.text']
have=subprocess.check_output(['llvm-readelf','-S',elf]).decode()
# the reused dead-code regions (v11): each must stay inside the code it replaces
REUSED={'.text3':(0x080088F4,0x08008AC0),'.text2':(0x0800A644,0x0800A7C0)}
for sec in [x for x in secs if ' '+x+' ' in have]:
    subprocess.check_call(['llvm-objcopy','-O','binary','--only-section='+sec,elf,'/tmp/sec.bin'])
    d=open('/tmp/sec.bin','rb').read()
    addr=int(subprocess.check_output(['llvm-readelf','-S',elf]).decode().split(sec+' ')[1].split()[1],16)
    assert 0x08002000<=addr and addr+len(d)<=0x0800D7FE, (sec,hex(addr))
    if sec in REUSED: assert REUSED[sec][0]<=addr and addr+len(d)<=REUSED[sec][1], (sec,hex(addr),len(d))
    if sec=='.text': assert addr>=0x0800CA60 and addr+len(d)<=0x0800D7FE and all(b==0xFF for b in img[addr-BASE:addr-BASE+len(d)])
    new[addr-BASE:addr-BASE+len(d)]=d
    print(sec,hex(addr),len(d))
new[-2:]=((-sum(new[:-2]))&0xffff).to_bytes(2,'little')
# keep frames 0..82 but re-take their data from the new image (hook/tramp pages change)
from repack import apply_image
head=fr[:83]
apply_image(head,new)            # also fixes their checksums
# the last kept frame's buffer write (page 0xC400) is committed by the 0B in the
# regenerated tail, so apply_image() can't see its target: patch it explicitly
from repack import fix_ck
last=head[-1]
for op,p,a,n in cmds(last):
    if op==0x0A:
        src=0xC400-0x2000+a; last[p+6:p+6+n]=new[src:src+n]
fix_ck(last)
tail=fr[83]
TAILCMD=bytes.fromhex('0DEF000060320E00542215A1')
assert TAILCMD in tail
MAGIC=bytes.fromhex('6A04DA31')
def c(op,a,n,data=b''): return bytes([op])+a.to_bytes(3,'big')+n.to_bytes(2,'big')+data
def frame(body):
    f=bytearray(MAGIC+body+b'\x00\x00\x00'); f[-2:]=((-sum(f[:-2]))&0xffff).to_bytes(2,'little'); return f
page=lambda a: bytes(new[a-0x2000:a-0x2000+0x400])
fl=[]
pages=[0xC800,0xCC00,0xD000,0xD400]
used=[p for p in pages[:3] if any(b!=0xFF for b in page(p))]
d400_code=any(b!=0xFF for b in new[0xD400-0x2000:0xD7FE-0x2000])
if d400_code:
    used=[p for p in pages if p==0xD400 or any(b!=0xFF for b in page(p))]
assert used==pages[:len(used)], 'code pages must be contiguous from 0xC800'
prev=0xC400
for p in used:
    fl.append(frame(c(0x0B,prev,0x400)+c(0x09,p,0x400)))
    fl.append(frame(c(0x0A,0,0x400,page(p))))
    prev=p
if d400_code:
    # the last page carries code and the image checksum: program it whole
    fl.append(frame(c(0x0B,0xD400,0x400)+TAILCMD))
else:
    rest=b''.join(c(0x09,p,0x400) for p in pages if p not in used)
    fl.append(frame(c(0x0B,prev,0x400)+rest+c(0x0A,0x3FE,2,bytes(new[-2:]))+c(0x0B,0xD400,0x400)+TAILCMD))
allf=head+fl
data=serialize(allf)
got=image_of(frames(data))
assert got==new, 'image mismatch'
assert max(len(f) for f in allf)<=1037
assert all(((-sum(f[:-2]))&0xffff)==int.from_bytes(f[-2:],'little') for f in allf)
open(out,'w').write(data.hex().upper())
diff=[i for i in range(len(img)) if img[i]!=new[i]]
print('frames',len(allf),'max frame',max(len(f) for f in allf),'image cksum',hex(int.from_bytes(new[-2:],'little')))
print('changed bytes',len(diff),'ranges:',sorted({hex(BASE+i & ~0xff) for i in diff}))
