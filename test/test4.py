# v6: playhead / memory / transport / sync reporting, playhead jump, clock-aligned jump
exec(open('test3.py').read().split("m=New(); run()")[0])
I=lambda n: ctypes.c_int32.in_dll(lib,n); U8=lambda n: ctypes.c_uint8.in_dll(lib,n); I8=lambda n: ctypes.c_int8.in_dll(lib,n)
step,run_,sync,mem,gate,tps,cur,rtrun,rtcnt,rp=I('t_step'),I('t_seq_running'),I8('t_sync'),U8('t_mem'),I('t_gateoff'),I('t_tps'),I('t_curpos'),I('t_rt_running'),I('t_rt_count'),I('t_restart_pending')
posset=I('t_pos_set'); nlog=ctypes.c_int.in_dll(lib,'nlog'); logv=(ctypes.c_int*3*64).in_dll(lib,'log_')
def flog():
    r=[tuple(logv[i][:3]) for i in range(nlog.value)]; nlog.value=0; return r
p50[6]=16; tps.value=150
m=New(); run()
m.unpack(bytes([0x0B,0xBF,118,127])); full=dict(run(10))
check(full[65]==3 and full[66]==1 and full[67]==127 and full[68]==127, 'full state includes playhead 3, memory 1, playing, ext sync: %s'%{k:full[k] for k in (65,66,67,68)})
step.value=4; check(run()==[(65,4)], 'playhead change reported')
step.value=5; mem.value=6; r=run(); check(sorted(r)==[(65,5),(66,7)], 'memory change reported (1-based): %s'%r)
run_.value=0; step.value=9; r=run(); check(r==[(67,0)], 'stop reported, playhead not reported while stopped: %s'%r)
run_.value=1; sync.value=1; r=run(); check(sorted(r)==[(65,9),(67,127),(68,0)], 'start + internal sync reported: %s'%sorted(r))
# order: state items first even with a flood of step changes
for s in range(16): note[s]=(note[s]+1)&0x7f
step.value=10; r=run(); check(r[0]==(65,10) and len(r)==8, 'playhead goes out first in a flood')
run(5)
# PC recall now through panel path
getcalls(); m.unpack(bytes([0x0C,0xCF,4,0])); run(); c=getcalls()
check((3,5,3,0) in c and mem.value==4, 'PC4 -> recall memory 5 via panel path (current memory updated)')
run(3)
# jump, internal sync: immediate
sync.value=1; step.value=7; gate.value=1234; flog()
m.unpack(bytes([0x0B,0xBF,65,3])); lib.loop_hook()
lg=flog()
check((17,2,7) in lg and posset.value==3*150 and cur.value==450 and step.value==2 and gate.value==0x7FFFFFFF,
      'internal: jump -> note-off old step 7, pos=3*tps, step task primed to trigger 3: %s'%lg)
# jump beyond length wraps
p50[6]=8; m.unpack(bytes([0x0B,0xBF,65,11])); lib.loop_hook(); check(posset.value==3*150, 'jump to 11 with length 8 -> step 3')
p50[6]=16
# jump while stopped: ignored
run_.value=0; posset.value=-1; m.unpack(bytes([0x0B,0xBF,65,5])); lib.loop_hook(); check(posset.value==-1, 'jump ignored when stopped')
run_.value=1
# ext sync: jump waits for the clock, lands on it, clock forwarded and counted, no pulses
sync.value=2; rtrun.value=1; rtcnt.value=10; posset.value=-1; flog()
m.unpack(bytes([0x0B,0xBF,65,6])); lib.loop_hook()
check(posset.value==-1, 'ext: jump not applied before the clock')
lib.rt_hook(0xF8); lg=flog()
check(posset.value==900 and rtcnt.value==11 and (13,0xF8,2) in lg and not any(e[0]==10 for e in lg),
      'ext: jump applied on the clock (pos 900), clock forwarded+counted, no stock pulses: %s'%lg)
lib.rt_hook(0xF8); check(flog()==[(10,0xF8,0)], 'next clock goes to stock handler')
# ext: restart + jump on same clock -> restart then jump
m.unpack(bytes([0x0B,0xBF,73,0])); lib.loop_hook(); ctypes.c_uint16.in_dll(lib,'t_tim1cnt').value=125   # v10: restart mode, end of a step
rp.value=1; m.unpack(bytes([0x0B,0xBF,65,2])); lib.loop_hook(); flog(); lib.rt_hook(0xF8); lg=flog()
kinds=[e[0] for e in lg]
check(kinds.index(12)<kinds.index(16) and lg[-1]==(16,300,0) and rp.value==0, 'restart then jump on one clock: %s'%lg)
# ext: pending jump dropped if host stops
m.unpack(bytes([0x0B,0xBF,65,4])); lib.loop_hook(); rtrun.value=0; lib.loop_hook(); rtrun.value=1; flog(); lib.rt_hook(0xF8)
check(flog()==[(10,0xF8,0)], 'pending jump cancelled when host stopped')
# SysEx 05 recall hook
getcalls(); lib.sysex_recall_hook(9,3); c=getcalls(); check(c==[(3,9,3,0)] and mem.value==8, 'SysEx 05 09 -> panel recall, current memory 9')
lib.sysex_recall_hook(0,3); c=getcalls(); check(c==[(3,0,3,0)], 'SysEx 05 00 (global block) -> stock recall')
print('ALL PASS' if ok else 'SOMETHING FAILED')
