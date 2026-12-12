# v10: phase-locked, quantised step size / length changes
exec(open('test4.py').read().split("p50[6]=16; tps.value=150")[0])
tim=ctypes.c_uint16.in_dll(lib,'t_tim1cnt'); period=I('t_period')
def setup(stepsize=2, length=16):
    p50[5]=stepsize; p50[6]=length; t=600>>stepsize
    tps.value=t; period.value=t*length; sync.value=2; rtrun.value=1; run_.value=1; rp.value=0
    flog(); lib.rt_hook(0xFA); rtcnt.value=-1; tim.value=0
def clock():
    """one MIDI clock; the stock handler's work is simulated when the patch passes it on"""
    flog(); lib.rt_hook(0xF8); lg=flog()
    if (10,0xF8,0) in lg:
        if rtcnt.value==-1: rtcnt.value=0; tim.value=0
        else: rtcnt.value+=1; tim.value=(tim.value+25)%period.value
    return lg
def clocks_until_applied(limit=2000):
    for i in range(limit):
        lg=clock()
        if rp.value==0 and (16,posset.value,0) in lg: return rtcnt.value, lg
    return None, None
def cc(n,v): m.unpack(bytes([0x0B,0xBF,n,v])); lib.loop_hook()

m=New(); run()
m.unpack(bytes([0x0B,0xBF,118,127])); full=dict(run(12))
check(full.get(73)==1 and full.get(74)==0 and full.get(76)==0, 'defaults reported: phase lock, at the end of the step, nothing pending: %s'%{k:full.get(k) for k in (73,74,76)})

# phase lock, end of step: 1/16 -> 1/8 at clock 10
setup()
for i in range(10): clock()
check(rtcnt.value==9 and tim.value==225, 'clock simulation: clock 9 at pos 225')
p50[5]=1; rp.value=1; check(dict(run()).get(76)==127, 'pending change reported (CC 76 = 127)')
c,lg=clocks_until_applied()
check(c==12 and tps.value==300 and period.value==4800 and posset.value==300 and step.value==0,
      '1/16 -> 1/8 lands on clock 12 at step 2 (pos 300), as if it had always been 1/8: c=%s pos=%s'%(c,posset.value))
check(dict(run()).get(76)==0, 'pending cleared (CC 76 = 0)')
check(not any(e[0]==12 for e in lg), 'phase lock does not stop/start the transport')
# back to 1/16
for i in range(5): clock()
p50[5]=2; rp.value=1
c,lg=clocks_until_applied()
check(c==24 and posset.value==4*150, 'back to 1/16 at the end of the 1/8 step: clock 24, step 5 (pos 600): c=%s pos=%s'%(c,posset.value))
# slowing down waits for the new grid: 1/16 -> 1/4 asked at clock 30
while rtcnt.value<29: clock()
p50[5]=0; rp.value=1
c,lg=clocks_until_applied()
check(c==48 and posset.value==2*600, '1/16 -> 1/4 waits for the next 1/4 boundary: clock 48, step 3: c=%s pos=%s'%(c,posset.value))

# quantise to bar, length change
setup(); cc(74,2); check(74 not in dict(run()), 'quantise set to bar by the host, not echoed')
while rtcnt.value<30: clock()
p50[6]=8; rp.value=1
c,lg=clocks_until_applied()
check(c==96 and posset.value==0 and period.value==1200, 'length 16 -> 8 applied on the bar (clock 96), step 1: c=%s pos=%s'%(c,posset.value))
# quantise 4 bars and 8 bars
for q,expect in ((4,384),(5,768),(1,792)):
    cc(74,q); p50[6]=16 if p50[6]==8 else 8; rp.value=1
    c,lg=clocks_until_applied()
    check(c==expect, 'quantise %d applies at clock %d: %s'%(q,expect,c))
# quantise pattern end: 1/16 x 16 (96 clocks); change at clock 10 -> applies at 96
setup(); cc(74,3)
while rtcnt.value<10: clock()
p50[5]=1; rp.value=1
c,lg=clocks_until_applied()
check(c==96 and posset.value==(96//12)%16*300, 'pattern end: applied when the pattern wraps (clock 96), phase-locked step 9: c=%s pos=%s'%(c,posset.value))
# pattern end with an odd length: 1/16 x 7 = 42 clocks
setup(2,7); cc(74,3)
while rtcnt.value<50: clock()
p50[5]=3; rp.value=1
c,lg=clocks_until_applied()
check(c==84 and posset.value==((84//3)%7)*75, 'pattern end, length 7: applied at clock 84, step 1 (28 mod 7 = 0): c=%s pos=%s'%(c,posset.value))

# restart mode, quantise beat
setup(); cc(73,0); cc(74,1); check(73 not in dict(run()), 'mode restart set by the host, not echoed')
while rtcnt.value<30: clock()
p50[5]=1; rp.value=1
c,lg=clocks_until_applied()
kinds=[e[0] for e in lg]
check(c==48 and posset.value==0 and 12 in kinds and (12,0xFA,0) in lg, 'restart mode: stop/start, step 1 on the beat (clock 48): c=%s %s'%(c,lg))

# keep step, end of step
setup(); cc(73,2); cc(74,0)
while rtcnt.value<40: clock()          # 1/16: pos 1000 = step 6 (index 6)
step.value=6
p50[5]=1; rp.value=1
c,lg=clocks_until_applied()
check(c==42 and posset.value==7*300, 'keep step: next step (8th) starts at the end of the current one, at 1/8: c=%s pos=%s'%(c,posset.value))

# odd length phase lock
setup(2,7); cc(73,1); cc(74,0)
while rtcnt.value<100: clock()
p50[5]=3; rp.value=1
c,lg=clocks_until_applied()
check(posset.value==((c//3)%7)*75, 'length 7, 1/16 -> 1/32: step = (clocks / 3) mod 7 = %d at clock %s'%(posset.value//75,c))

# bar sync, phase lock: next clock is phrase zero, pattern realigned
setup(); cc(73,1)
while rtcnt.value<50: clock()
cc(75,0); lg=clock()
check(rtcnt.value==51 and posset.value==0 and (16,0,0) in lg, 'bar sync realigns: step 1 on the next clock: %s'%lg)
for i in range(10): clock()
p50[5]=1; rp.value=1
c,lg=clocks_until_applied()
check(c==63 and posset.value==300, 'after bar sync, phase counts from it: 1/8 lands at clock 63 = 12 after, step 2: c=%s pos=%s'%(c,posset.value))
# v11: a bar sync between a Start and its first clock does nothing extra (the Start already did it)
setup(); cc(73,1); cc(75,0); lg1=clock(); lg2=clock()
check((10,0xF8,0) in lg1 and (10,0xF8,0) in lg2 and not any(e[0]==16 for e in lg1+lg2), 'bar sync straight after Start: no realign on the first clocks')
# Start resets the reference
setup(2,16); clock()
for i in range(13): clock()
p50[5]=1; rp.value=1
c,lg=clocks_until_applied()
check(c==24 and posset.value==2*300, 'Start resets phrase zero: 1/8 at clock 24 = step 3: c=%s pos=%s'%(c,posset.value))
# bar sync in restart mode: reference only
setup(); cc(73,0)
for i in range(20): clock()
cc(75,0); lg=clock(); check((10,0xF8,0) in lg, 'restart mode: bar sync does not realign')
cc(74,2); p50[5]=1; rp.value=1
c,lg=clocks_until_applied(); check(c==20+96, 'restart mode, bar: bar counted from the bar sync (clock 116): %s'%c)

# panel knobs 6 (mode) and 7 (quantise) stop at the ends
cc(73,1); cc(74,0); run(4)
lib.chan_knob_hook(5,1,1); lib.chan_knob_hook(5,1,1); check(dict(run(4)).get(73)==2, 'knob 6 clockwise: keep step, stops at the end')
for i in range(4): lib.chan_knob_hook(5,-1,1)
check(dict(run(4)).get(73)==0, 'knob 6 anticlockwise: restart, stops at the end')
for i in range(9): lib.chan_knob_hook(6,1,1)
check(dict(run(4)).get(74)==5, 'knob 7 clockwise: 8 bars, stops at the end')
cc(73,3); cc(74,6); r=dict(run(4)); check(73 not in r and 74 not in r, 'out-of-range CC 73/74 ignored')
cc(73,1); cc(74,0); r=dict(run(4)); check(73 not in r and 74 not in r, 'host-set values not echoed')

# internal sync: stock restart, straight away
setup(); sync.value=1; p50[5]=1; rp.value=1; flog(); lib.restart_task_hook(); lg=flog()
check((11,0,0) in lg, 'internal sync: stock restart task runs')
sync.value=2; rp.value=0
# a queued shorter length, in reverse: the old timing plays the new length's steps, never below step 1
dirmode=I('t_dirmode'); tlen=I('t_len'); dirmode.value=1; p50[6]=4; tlen.value=4
r=[lib.dir_map_hook(s) for s in range(16)]
check(min(r)>=0 and r[:8]==[3,2,1,0,3,2,1,0], 'reverse with a queued length 4 over a 16-step period: %s'%r[:8])
dirmode.value=0; tlen.value=16; p50[6]=16
print('ALL PASS' if ok else 'SOMETHING FAILED')
