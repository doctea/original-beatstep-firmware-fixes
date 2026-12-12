# v9: rotate + window
exec(open('test5.py').read().split("dirmode=I('t_dirmode')")[0])
dirmode=I('t_dirmode'); seq=(ctypes.c_uint8*50).in_dll(lib,'t_seq'); nled=ctypes.c_int.in_dll(lib,'n_ledmsg')
nck=ctypes.c_int.in_dll(lib,'n_chanknob'); lck=ctypes.c_int.in_dll(lib,'last_chanknob')
def setpat(notes):            # notes[i] -> step i note, on = 1
    for i in range(16): seq[2+2*i]=notes[i]; seq[3+2*i]=1
def pat(): return [seq[2+2*i] for i in range(16)]
base=list(range(100,116))
m=New(); p50[6]=16; setpat(base); run()
m.unpack(bytes([0x0B,0xBF,118,127])); full=dict(run(12))
check(full.get(70)==0 and full.get(72)==0, 'full state includes rotation 0 and window 0')
# knob 4 clockwise = right by one
lib.chan_knob_hook(3,1,1); check(pat()==base[-1:]+base[:-1] and nled.value==1, 'knob 4 CW rotates right one step, LEDs redrawn')
check(dict(run()).get(70)==1, 'rotation reported as CC 70 = 1')
lib.chan_knob_hook(3,-1,1); lib.chan_knob_hook(3,-1,1); check(pat()==base[1:]+base[:1], 'knob 4 CCW rotates left (continuous past home)')
check(dict(run()).get(70)==15, 'rotation wraps to 15')
for _ in range(17): lib.chan_knob_hook(3,1,1)
check(pat()==base[-16:] and dict(run()).get(70)==0, '17 more right = back home (continuous)')
# other knobs untouched
nck.value=0; lib.chan_knob_hook(1,1,1); check(nck.value==1 and lck.value==1, 'knob 2 still goes to the firmware (swing)')
# CC absolute
setpat(base); m.unpack(bytes([0x0B,0xBF,72,0])); run()   # window 0 resets home
m.unpack(bytes([0x0B,0xBF,70,3])); r=run(8)
check(pat()==base[-3:]+base[:-3] and not any(c==70 for c,v in r), 'CC 70=3 rotates right 3, not echoed')
m.unpack(bytes([0x0B,0xBF,70,1])); run(8); check(pat()==base[-1:]+base[:-1], 'CC 70=1 from 3 = left 2')
m.unpack(bytes([0x0B,0xBF,70,0])); run(8); check(pat()==base, 'CC 70=0 home')
# CC relative
m.unpack(bytes([0x0B,0xBF,71,2])); r=dict(run(8)); check(pat()==base[-2:]+base[:-2] and r.get(70)==2, 'CC 71=2 right 2, reported')
m.unpack(bytes([0x0B,0xBF,71,127])); r=dict(run(8)); check(pat()==base[-1:]+base[:-1] and r.get(70)==1, 'CC 71=127 left 1')
m.unpack(bytes([0x0B,0xBF,71,64])); run(4); check(pat()==base[-1:]+base[:-1], 'CC 71=64 ignored')
# length change resets home, rotation inside length only
setpat(base); p50[6]=8; run(8)
m.unpack(bytes([0x0B,0xBF,72,0])); run(4)
lib.chan_knob_hook(3,1,1); exp=base[:]; exp[0:8]=base[7:8]+base[0:7]
check(pat()==exp, 'length 8: rotates steps 1-8 only, 9-16 untouched')
check(dict(run(8)).get(70)==1, 'rotation 1 reported')
p50[6]=6; r=dict(run(8)); check(r.get(70)==0, 'length change resets rotation to 0 (new home)')
# window: wraps past 16
setpat(base); p50[6]=4; run(8)
m.unpack(bytes([0x0B,0xBF,72,14])); run(8)
sounds=[lib.dir_map_hook(s) for s in range(4)]
check(sounds==[14,15,0,1], 'window start 14, length 4 plays 14,15,16,1: %s'%sounds)
lib.chan_knob_hook(3,1,1); exp=base[:]; idx=[14,15,0,1]
vals=[base[i] for i in idx]; rot=vals[-1:]+vals[:-1]
for i,v in zip(idx,rot): exp[i]=v
check(pat()==exp, 'rotation acts on the window (wrapping)')
check(dict(run(8)).get(70)==1, 'rotation 1 within window')
# knob 5 moves window, wraps, resets home
lib.chan_knob_hook(4,1,1); lib.chan_knob_hook(4,1,1); r=dict(run(8))
check(r.get(72)==0 and r.get(70)==0, 'knob 5 CW twice from 14 -> 0 (wraps), home reset: %s'%{k:r.get(k) for k in (70,72)})
lib.chan_knob_hook(4,-1,1); check(dict(run(8)).get(72)==15, 'knob 5 CCW from 0 -> 15')
# recall resets rotation, keeps window
lib.chan_knob_hook(3,1,1); run(8); lib.recall_hook(3,3); r=dict(run(8))
check(r.get(70)==0 and 72 not in r, 'recall resets rotation, window kept')
lib.chan_knob_hook(3,1,1); run(8); lib.sysex_recall_hook(4,3); check(dict(run(8)).get(70)==0, 'SysEx/PC recall resets rotation')
# length 1: rotation is a no-op
p50[6]=1; run(4); before=pat(); lib.chan_knob_hook(3,1,1); check(pat()==before, 'length 1: rotate does nothing')
print('ALL PASS' if ok else 'SOMETHING FAILED')
