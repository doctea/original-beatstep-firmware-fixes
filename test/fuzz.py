import random, ctypes
exec(open('test.py').read().split("SX=bytes")[0])   # reuse New, parse
random.seed(1)
def rnd_msg():
    r=random.random()
    if r<0.35: return ('clk',[bytes([0x0F,0xF8,0,0])])
    if r<0.6:
        L=random.randint(2,30); body=[random.randint(0,127) for _ in range(L)]
        return ('sx',sx_events(bytes([0xF0]+body+[0xF7])))
    st=random.choice([0x80,0x90,0xA0,0xB0,0xC0,0xD0,0xE0])|random.randint(0,15)
    if st&0xF0 in (0xC0,0xD0): return ('ch',[bytes([st>>4,st,random.randint(0,127),0])])
    return ('ch',[bytes([st>>4,st,random.randint(0,127),random.randint(0,127)])])
exec(open('test.py').read().split("SX=bytes")[1].split("CLK=")[0].replace("SX=","_=") if False else "")
def sx_events(sx):
    ev=[];i=0
    while len(sx)-i>3: ev.append(bytes([4])+sx[i:i+3]); i+=3
    rem=sx[i:]; ev.append(bytes([4+len(rem)])+rem+bytes(3-len(rem)))
    return ev
bad=0; tot_clk=got_clk=0; tot_sx=got_sx=0
for trial in range(3000):
    m=New(); ev=[]
    msgs=[rnd_msg() for _ in range(random.randint(1,12))]
    # flatten events; clocks may be interleaved inside sysex event streams
    stream=[]
    for kind,evs in msgs:
        if kind=='sx' and random.random()<0.3 and len(evs)>1:
            k=random.randint(1,len(evs)-1); evs=evs[:k]+[bytes([0x0F,0xF8,0,0])]+evs[k:]; tot_clk+=1
        stream+=evs
        tot_clk+= kind=='clk'; tot_sx+= kind=='sx'
    # random packetisation up to 16 events/packet, parser after random packets
    i=0
    while i<len(stream):
        k=random.randint(1,16); m.unpack(b''.join(stream[i:i+k])); i+=k
        if random.random()<0.5: parse(m.drain(),ev)
    parse(m.drain(),ev)
    got_clk+=sum(1 for e in ev if e==('rt','0xf8')); got_sx+=sum(1 for e in ev if e[0]=='sysex')
    if any(e[0] in('junk','DISCARD') for e in ev): bad+=1
print('trials with junk/discard:',bad,' clocks',got_clk,'/',tot_clk,' sysex',got_sx,'/',tot_sx)

# burst: 20 sysex + clocks with no draining -> clocks must survive, extra sysex dropped whole
m=New(); ev=[]
for j in range(20): m.unpack(b''.join(sx_events(bytes.fromhex('F000206B7F4202004105'+'01F7')))+bytes([0x0F,0xF8,0,0]))
parse(m.drain(),ev)
print('burst: clocks',sum(e==('rt','0xf8') for e in ev),'/20  sysex',sum(e[0]=='sysex' for e in ev),'/20  junk',[e for e in ev if e[0] in('junk','DISCARD')])
# over-long sysex is dropped cleanly
m=New(); ev=[]; m.unpack(b''.join(sx_events(bytes([0xF0]+[1]*200+[0xF7])))[:64]); 
for c in range(0,len(b''.join(sx_events(bytes([0xF0]+[1]*200+[0xF7])))),64): pass
