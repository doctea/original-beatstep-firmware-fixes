Thanks to Claude.ai for making this possible.  Send all credit/blame that way!

----


# BeatStep (original) firmware patch

Binary patches for Arturia **BeatStep** (original model) firmware **1.2.0.3**.
They fix USB-MIDI receive bugs and add a channel-16 control/notification
protocol for host integration (built for
[usb_midi_clocker / Nexus6](https://github.com/doctea/usb_midi_clocker)).

**Status:** v1 and v4 flashed and running on hardware. v5–v9 built and
PC-tested, not yet tested on hardware.

## What it does

| build | adds | CC 117 reply |
|---|---|---|
| v1 | USB-MIDI receive fix: SysEx sharing a USB packet with clock no longer makes clocks / SysEx vanish | — |
| v2 | channel-16 CC/PC control of steps, sequencer params, memory recall; bulk SysEx dump | — |
| v3 | change notifications (device pushes its state on change), version query | 3 |
| v4 | powers up in EXT SYNC mode | 4 |
| v5 | step size / pattern length changes restart the pattern exactly on the next clock (first note no longer lost) | 5 |
| v6 | reports playhead, loaded memory, transport and sync mode; host can move the playhead (clock-aligned in EXT SYNC) | 6 |
| v7 | EXT SYNC LED lit after the power-on LED animation (it was being wiped by it) | 7 |
| v8 | reports the step that actually sounds (after reverse / alternating / random) | 8 |
| v9 | rotate the pattern (SHIFT+CHAN+knob 4, CC 70/71) and window it with a start step (SHIFT+CHAN+knob 5, CC 72) | 9 |

Each build includes everything before it. SysEx and MIDI Control Center keep
working as before.

## Flashing

Build a `.led` from Arturia's stock file (below), then flash it with Arturia MIDI
Control Center's normal firmware update. Roll back by flashing Arturia's stock
`BeatStep_Firmware_Update_1_2_0_3.led`. The patches only rewrite the app area;
the bootloader is never touched.

## Building from the stock file

```
./build.sh BeatStep_Firmware_Update_1_2_0_3.led out.led
```
Needs clang, ld.lld, llvm-objcopy, llvm-readelf (LLVM 15+) and python3. The
repacker refuses anything that isn't exactly stock 1.2.0.3 and checks that the
output decodes back to the intended image. The build is deterministic: the
current source (v9) gives a file with sha256
`fd579d494a367963a1bbe982e3cfdea0c37b7fec28e530c0cca499a427eef2cb`.

## Layout

```
src/          bs_patch.c (current patch), bs_patch.ld (addresses/hooks),
              repack.py / repack2.py (.led decoder + repacker), history/ (v1–v8 sources)
test/         PC-side tests: models of the original vs patched behaviour
docs/         BEATSTEP_PATCHED_FIRMWARE.md: protocol + host notes (start here for host work)
              IDEAS.md: what the firmware could do next
              FIRMWARE_NOTES.md: bug analysis, hooks, memory map, .led format
host/         usb_midi_clocker patch (git am) adding patched-firmware support
build.sh
CHANGELOG.md
```

## Tests

```
cd test
clang -O1 -DHOST_TEST -shared -fPIC ../src/bs_patch.c host_shim2.c -o libbs.so
python3 test2.py && python3 test3.py && python3 test4.py && python3 test5.py && python3 test6.py
clang -O1 -DHOST_TEST -shared -fPIC ../src/history/v1_unpack.c host_shim.c -o libunpack.so
python3 test.py && python3 fuzz.py
```
These test the logic on a PC (receive path, control queue, dump,
notifications, playhead jump). Timing behaviour (v4–v6) can only be tested on
hardware.

