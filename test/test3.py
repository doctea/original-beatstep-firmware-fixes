exec(open('test2.py').read().split("ok=True")[0])
ok=True
def check(c,msg):
    global ok; print(('PASS ' if c else 'FAIL ')+msg); ok&=c
p50=(ctypes.c_int*13).in_dll(lib,'p50'); note=(ctypes.c_uint8*16).in_dll(lib,'steps_note'); on=(ctypes.c_uint8*16).in_dll(lib,'steps_on')
def ccs():
    out=bytes(txlog[:txn.value]); txn.value=0; txcount.value=0
    return [(out[i+2],out[i+3]) for i in range(0,len(out),4) if out[i:i+2]==bytes([0x0B,0xBF])]
def run(n=1):
    r=[]
    for _ in range(n): lib.loop_hook(); r+=ccs()
    return r
m=New(); run()
check(run(3)==[], 'notifications off by default')
m.unpack(bytes([0x0B,0xBF,117,0])); check(run()==[(117,10)], 'version query -> CC117=10')
m.unpack(bytes([0x0B,0xBF,118,127])); full=run(10)
check(len(full)==53 and len({c for c,v in full})==53, "enable sends full state once (53 CCs; no sounding step yet, %d)"%len(full))
check(run(3)==[], 'then quiet while nothing changes')
note[5]=70; on[2]=1; p50[6]=8
check(sorted(run())==sorted([(25,70),(38,127),(58,8)]), 'panel-side changes reported as CCs')
m.unpack(bytes([0x0B,0xBF,21,64])+bytes([0x0B,0xBF,40,127])); r=run()
check(r==[], 'host-sent changes are not echoed: %s'%r)
m.unpack(bytes([0x0B,0xBF,58,99])); r=run()   # stub setter ignores 0x50 -> value stays 8, host must hear the real value
check(r==[(58,8)], 'rejected host value is corrected by a report: %s'%r)
for s in range(16): note[s]=100+s
txcount.value=0; r=[]; 
for _ in range(5): lib.loop_hook(); r+=ccs()
check(len(r)==16, 'burst of 16 changes rate-limited over passes (%d)'%len(r))
txcount.value=190; lib.loop_hook(); note[0]=1; lib.loop_hook()
check(txn.value==0, 'no notifications while TX ring is above the headroom limit')
txcount.value=0; check(run()==[(20,1)], 'sent once room frees up')
m.unpack(bytes([0x0B,0xBF,118,0])); note[1]=2; check(run(2)==[], 'disable works')
print('ALL PASS' if ok else 'SOMETHING FAILED')
