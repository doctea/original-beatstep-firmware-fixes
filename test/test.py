import ctypes
lib=ctypes.CDLL('./libunpack.so')

# ---------- faithful model of ORIGINAL 0x0800A640 ----------
class Orig:
    def __init__(s): s.flag=0; s.fifo=[]
    def unpack(s,p):
        n=len(p); r9=0; r11=0; r5=0
        while r5<n:
            c=p[r5]
            if c in (9,8,0xE,0xB,3): r9+=4; r5+=4; continue
            if c in (4,0xF): r5+=4; continue
            r11=1
            if c in (7,6,5): r9=(c-4)+r5+1
            elif c==0: r9=r5
            else: r9=0
            break
        if not r11: r9=n
        for b in p[:r9]:
            if b in (0xF0,0x90,0x80,0xB0) or 0xF8<=b<=0xFC: s.flag=1
            elif b==0xF7:
                if s.flag==1: s.flag=2
                else: s.flag=0; return
        if s.flag==0: return
        r6=0; r5=0
        while r5<r9:
            if r5&3:
                s.push(p[r6]); r6+=1
            else:
                if p[r6]==0x0F:
                    v=p[r6+1]
                    if v<0x80 or v>=0xF8: s.push(v)
                    r6+=4; r5+=4
                else: r6+=1
            r5+=1
        if s.flag==2: s.flag=0
    def push(s,b):
        if len(s.fifo)<127: s.fifo.append(b)
    def drain(s): f=s.fifo; s.fifo=[]; return f

class New:
    def __init__(s): lib.reset()
    def unpack(s,p):
        a=(ctypes.c_uint8*len(p))(*p); lib.unpack(a,len(p))
    def drain(s):
        o=(ctypes.c_uint8*256)(); n=lib.drain(o); return list(o[:n])

# ---------- model of the firmware parser 0x0800BF84 ----------
def parse(buf, ev):
    buf=buf[:128]
    while buf:
        b=buf[0]
        if b==0xF0:
            if len(buf)>1 and buf[1]==0xF7: n=2
            elif 0xF7 in buf: n=buf.index(0xF7)+1; ev.append(('sysex',bytes(buf[:n]).hex()))
            else: ev.append(('DISCARD',len(buf))); return
        elif b in (0xF8,0xFA,0xFB,0xFC): n=1; ev.append(('rt',hex(b)))
        elif b in (0xF1,0xF3): n=2
        elif b==0xF2: n=3
        elif b>=0xF4: n=1
        elif b>=0x80:
            n=2 if (b&0xF0) in (0xC0,0xD0) else 3
            if len(buf)>=n: ev.append(('ch',bytes(buf[:n]).hex()))
        else: n=1; ev.append(('junk',hex(b)))
        if len(buf)<n: ev.append(('DISCARD',len(buf))); return
        buf=buf[n:]

SX=bytes.fromhex('F000206B7F420200 4105 01F7'.replace(' ',''))  # 12-byte set-param
def sx_events(sx):
    ev=[];i=0
    while len(sx)-i>3: ev.append(bytes([4])+sx[i:i+3]); i+=3
    rem=sx[i:]; ev.append(bytes([4+len(rem)])+rem+bytes(3-len(rem)))
    return ev
CLK=bytes([0x0F,0xF8,0,0])
NOTE=bytes([0x09,0x90,0x3C,0x64]); PC=bytes([0x0C,0xC0,0x05,0])
S=sx_events(SX)
scen={
 'sysex then clock, same packet':      [[*S,CLK]],
 'clock then sysex, same packet':      [[CLK,*S]],
 'clock interleaved inside sysex':     [[S[0],CLK,*S[1:]]],
 'sysex split over 2 pkts, clock between':[[S[0],S[1]],[CLK],[S[2],S[3]]],
 'two clocks then note':               [[CLK,CLK,NOTE]],
 'program change + clock':             [[PC,CLK]],
 '4 sysex + 4 clocks interleaved':     [[*S,CLK]]*4,
}
for name,pkts in scen.items():
    print('==',name)
    for M in (Orig,New):
        m=M(); ev=[]
        for p in pkts:
            m.unpack(b''.join(p))
            parse(m.drain(),ev)        # parser runs after every packet (worst case for splits)
        clocks=sum(1 for e in ev if e==('rt','0xf8'))
        sx=sum(1 for e in ev if e[0]=='sysex' and e[1]==SX.hex())
        sent=sum(p.count(CLK) for p in pkts)
        sxsent=sum(1 for p in pkts for e in p if e==S[0])
        bad=[e for e in ev if e[0] in('junk','DISCARD') or (e[0]=='sysex' and e[1]!=SX.hex())]
        print(f'  {M.__name__:4}: clocks {clocks}/{sent}  sysex ok {sx}/{sxsent}  junk/discard {bad[:4]}')
