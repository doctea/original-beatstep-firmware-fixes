import ctypes, random
lib=ctypes.CDLL('./libbs.so')
src=open('test.py').read()
exec(src.split("class New")[0].split("lib=ctypes")[0])      # imports
exec("class Orig"+src.split("class Orig")[1].split("class New")[0])
exec("def parse"+src.split("def parse")[1].split("SX=bytes")[0])
def sx_events(sx):
    ev=[];i=0
    while len(sx)-i>3: ev.append(bytes([4])+sx[i:i+3]); i+=3
    rem=sx[i:]; ev.append(bytes([4+len(rem)])+rem+bytes(3-len(rem)))
    return ev
class New:
    def __init__(s): lib.reset()
    def unpack(s,p): a=(ctypes.c_uint8*len(p))(*p); lib.unpack2(a,len(p))
    def drain(s): o=(ctypes.c_uint8*256)(); n=lib.drain(o); return list(o[:n])
calls=(ctypes.c_int*4*64).in_dll(lib,'calls'); ncalls=ctypes.c_int.in_dll(lib,'ncalls')
txn=ctypes.c_int.in_dll(lib,'txn'); txlog=(ctypes.c_uint8*4096).in_dll(lib,'txlog')
txcount=ctypes.c_uint16.in_dll(lib,'t_txcount')
def getcalls():
    r=[tuple(calls[i][:4]) for i in range(ncalls.value)]; ncalls.value=0; return r
CLK=bytes([0x0F,0xF8,0,0]); SX=bytes.fromhex('F000206B7F42020041050 1F7'.replace(' ',''))
ok=True
def check(c,msg):
    global ok; print(('PASS ' if c else 'FAIL ')+msg); ok&=c

# 1. regression: SysEx/clock packet layouts
S=sx_events(SX)
for name,pkts in {'sx+clk':[[*S,CLK]],'clk+sx':[[CLK,*S]],'interleaved':[[S[0],CLK,*S[1:]]],
                  'split':[[S[0],S[1]],[CLK],[S[2],S[3]]]}.items():
    m=New(); ev=[]
    for p in pkts: m.unpack(b''.join(p)); parse(m.drain(),ev)
    check(ev.count(('rt','0xf8'))==1 and sum(e[0]=='sysex' for e in ev)==1 and not any(e[0] in('junk','DISCARD') for e in ev), 'unpack2 '+name)

# 2. ch16 CC diverted, others untouched
m=New(); ev=[]
m.unpack(CLK+bytes([0x0B,0xBF,20,60])+bytes([0x09,0x90,0x3C,0x64])+bytes([0x0B,0xBF,40,127])+bytes([0x0B,0xB0,20,5]))
parse(m.drain(),ev)
check(ev==[('rt','0xf8'),('ch','903c64'),('ch','b01405')], 'ch16 CC removed from MIDI stream, ch1 CC kept: %s'%ev)
lib.loop_hook(); c=getcalls()
check(c==[(2,0x52,0,60),(2,0x53,4,127),(1,0,0,0)], 'ch16 CC -> step note/on set, then parser: %s'%c)

# 3. PC ch16 -> recall mem p+1 ; seq param CC ; ignored idx1
New(); m=New()
m.unpack(bytes([0x0C,0xCF,5,0])+bytes([0x0B,0xBF,58,16])+bytes([0x0B,0xBF,53,9])+bytes([0x0C,0xCF,20,0]))
lib.loop_hook(); c=getcalls()
check(c==[(3,6,3,0),(2,0x50,6,16),(1,0,0,0)], 'PC5->recall 6, CC58->param 6, CC53 & PC20 ignored: %s'%c)

# 4. dump
m=New()
for st in range(16): m.unpack(bytes([0x0B,0xBF,20+st,36+st])+bytes([0x0B,0xBF,36+st,127*(st%2)]))
lib.loop_hook(); getcalls(); txn.value=0; txcount.value=0
m.unpack(bytes([0x0B,0xBF,119,0])); lib.loop_hook()
out=bytes(txlog[:txn.value])
# decode usb-midi events back to sysex streams
data=[];
for i in range(0,len(out),4):
    cin=out[i]&15; n={4:3,5:1,6:2,7:3}[cin]; data+=out[i+1:i+1+n]
msgs=[];cur=[]
for b in data:
    cur.append(b)
    if b==0xF7: msgs.append(bytes(cur)); cur=[]
print('  dump msgs:'); [print('   ',x.hex(' ')) for x in msgs]
exp_notes=bytes([0xF0,0,0x20,0x6B,0x7F,0x42,2,0,0x52]+sum(([s,36+s] for s in range(16)),[])+[0xF7])
exp_on=bytes([0xF0,0,0x20,0x6B,0x7F,0x42,2,0,0x53]+sum(([s,0x7F*(s%2)] for s in range(16)),[])+[0xF7])
check(len(msgs)==3 and msgs[1]==exp_notes and msgs[2]==exp_on and msgs[0][8]==0x50 and len(msgs[0])==34,'dump = 3 replayable set messages')
# replay dump into the device model: must parse as valid SysEx through unpack2 + parser model
m=New(); ev=[]
for x in msgs:
    m.unpack(b''.join(sx_events(x))); parse(m.drain(),ev)
check(sum(e[0]=='sysex' for e in ev)==3 and not any(e[0] in ('junk','DISCARD') for e in ev),'dump replays cleanly')
# 5. dump defers when TX ring busy
m=New(); txn.value=0; txcount.value=230
m.unpack(bytes([0x0B,0xBF,119,1])); lib.loop_hook(); a=txn.value
txcount.value=0; lib.loop_hook(); b=txn.value
check(a==0 and b==48+56+56,'dump waits for TX space (%d then %d bytes)'%(a,b))
print('ALL PASS' if ok else 'SOMETHING FAILED')
