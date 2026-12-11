# v8: sounding step (CC 69)
exec(open('test4.py').read().split("p50[6]=16; tps.value=150")[0])
dirmode=I('t_dirmode'); tlen=I('t_len')
m=New(); run(); m.unpack(bytes([0x0B,0xBF,118,127])); run(10)
check(run()==[], 'quiet before any step sounds')
dirmode.value=1; tlen.value=16
step.value=2; lib.dir_map_hook(2); r=run()
check(r==[(65,2),(69,13)], 'reverse: playhead 2 -> sounding 13, in that order: %s'%r)
step.value=3; lib.dir_map_hook(3); check(run()==[(65,3),(69,12)], 'next step')
dirmode.value=0
step.value=4; lib.dir_map_hook(4); r=run()
check(r==[(65,4),(69,4)], 'forward: sounding = playhead: %s'%r)
# same sounding step twice in a row (e.g. random repeat) is still sent with each playhead change
dirmode.value=0
step.value=5; lib.dir_map_hook(9); r1=run()
step.value=6; lib.dir_map_hook(9); r2=run()
check(r1==[(65,5),(69,9)] and r2==[(65,6),(69,9)], 'repeated sounding step re-sent each step: %s %s'%(r1,r2))
run_.value=0; step.value=7; check(run()==[(67,0)], 'stopped: neither playhead nor sounding step sent')
print('ALL PASS' if ok else 'SOMETHING FAILED')
