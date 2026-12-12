Thanks to Claude.ai for making this possible.  Send all credit/blame that way!

----


# BeatStep (original) firmware patch

Patches for the Arturia **BeatStep** (original model) firmware **1.2.0.3**. They
fix its USB-MIDI bugs, so it stays in sync when clocked over USB, and add
features for live use and for a host to control it. Built for
[usb_midi_clocker / Nexus6](https://github.com/doctea/usb_midi_clocker), but
any host that speaks MIDI can use them.

**Status:** v1 and v4 have been flashed and are running on hardware. v5–v11 are
built and PC-tested, not yet tested on hardware.

SysEx and Arturia's MIDI Control Center keep working as before. The repo holds
no Arturia files: you build the patched firmware from Arturia's own update file
(see [Building](#building-from-the-stock-file)).

## Contents

- [What's new](#whats-new)
- [Panel controls](#panel-controls)
- [MIDI control (channel 16)](#midi-control-channel-16)
- [Versions](#versions)
- [Flashing](#flashing), [building](#building-from-the-stock-file), [layout](#layout), [tests](#tests)

## What's new

### Stays in sync over USB

The stock firmware loses MIDI clocks when SysEx (or Program Change, or several
messages at once) arrives over USB. The patch fixes the receive code, so clock
is never lost, whatever else the host sends.

### Ready straight away, in EXT SYNC

The power-on LED animation is gone (v11), so the pads and knobs work as soon as
it's powered. It only ever blocked the panel for about 2.7 seconds; MIDI and
clock worked during it anyway.

At power-on the BeatStep waits for external clock (the EXT SYNC LED is lit).
Press EXT SYNC to use its own tempo, as usual.

### Step size and length changes stay in phase

Normally, changing the step size or pattern length restarts the pattern from
step 1 on the spot, which knocks it out of phase with the bar. Now, when the
BeatStep is clocked externally, you choose how and when the change happens:

- **How** (the "change mode"):
  - **Phase lock** (default): the pattern carries on from where it would be if
    it had always run at the new setting since Start. Go 1/16 → 1/8 → 1/16 and
    it's exactly where it would have been if you'd never changed.
  - **Restart**: step 1 starts when the change happens (the old behaviour).
  - **Keep step**: the next step starts when the change happens, at the new
    rate. It drifts off the bar, on purpose.
- **When** (the "change timing"): at the end of the current step (default), on
  the next beat, bar, end of pattern, 4 bars or 8 bars.
  - With phase lock the pattern is in phase whichever you pick; this only
    decides when you hear the change. It also waits for a step boundary of the
    new rate, so slowing down (say 1/16 → 1/4) can wait up to a beat.
- **Bar sync:** the "bar" counts from the host's Start. The BeatStep only plays
  after a Start, so that's normally all it needs. A host that wants a different
  downbeat can send a bar-sync CC just before it. In phase lock this also lines
  the pattern up straight away.
- A queued change is reported, so the host can show it's waiting.
- In internal sync (or when stopped) changes apply straight away, as stock.
- The two settings aren't saved; they go back to the defaults at power-on. A host
  can set them again after the handshake.

### Rotate the pattern

Shifts all the steps of the pattern left or right, wrapping round. Playback
doesn't move: the next step simply plays the shifted notes. It never hits an
end, so you can keep turning.

- "Home" is where you started. It resets when you recall a memory, change the
  length or move the window.
- It edits the pattern for real: the LEDs, editing and storing a memory all see
  the rotated version.

### Window start

Playback runs from a start step for the pattern length, wrapping past step 16.
Start 14 with length 4 plays steps 14, 15, 16, 1. Steps outside the window keep
their notes. Moving the window never restarts the pattern, so it's safe to change
mid-phrase. It isn't saved in memories.

### Host control and reports

Over MIDI channel 16 a host can:
- set step notes, step on/off and every sequencer setting, recall memories, move
  the playhead, rotate and window the pattern, and set the change mode and timing,
  all without SysEx and without disturbing clock;
- get the BeatStep's whole state once, then every change as it happens, from the
  panel or anywhere else;
- see the playhead, the step actually sounding (after reverse / alternating /
  random), the loaded memory, transport and sync mode;
- ask for a bulk SysEx dump that can be sent back to restore everything.

## Panel controls

Hold **SHIFT + CHAN** and turn a knob (knobs numbered 1–16, top row first):

| knob | what it does | range | since |
|---|---|---|---|
| 1 | gate length (stock) | | stock |
| 2 | swing (stock) | | stock |
| 3 | legato (stock) | | stock |
| 4 | rotate the pattern: clockwise = right, anti-clockwise = left, one step per click | no ends, keeps wrapping | v9 |
| 5 | window start: the step playback starts from | 1–16, wraps both ways | v9 |
| 6 | change mode: restart, **phase lock**, keep step | stops at the ends | v10 |
| 7 | change timing: **end of step**, beat, bar, end of pattern, 4 bars, 8 bars | stops at the ends | v10 |

Knobs 6 and 7 don't show their setting on the BeatStep. To be sure, turn fully
anti-clockwise and count clicks: knob 6 = 1 click for phase lock, 2 for keep
step; knob 7 = 2 for bar, 3 for end of pattern, and so on. A host sees every
change (CC 73 and 74).

## MIDI control (channel 16)

All on MIDI **channel 16**. The BeatStep takes channel-16 CC and Program Change
out of its normal MIDI handling, so they don't trigger anything else. Notes on
channel 16, and everything on other channels, work as stock.

- **In** = the host sends it. **Out** = the BeatStep reports it (after CC 118 has
  turned reports on).
- Values the host sets aren't sent back, unless the BeatStep changed or refused
  them.
- Steps count from 0 in values: step 1 = 0, step 16 = 15.

### Getting started

1. Send **CC 117** (any value). A patched BeatStep (v3 or later) answers CC 117
   = its version. No answer = stock firmware.
2. Send **CC 118 = 127**. The BeatStep sends its whole state once (53 CCs in
   v10), then only changes.
3. Do it again after every USB reconnect: the BeatStep forgets it at power-off.

### All the CCs

| CC | dir | values | what it does | since |
|---|---|---|---|---|
| 20–35 | in/out | note 0–127 | note of step 1–16 | v2 |
| 36–51 | in/out | 0 off, 127 on (in: any >0 = on) | step 1–16 on or off | v2 |
| 52–64 | in/out | see [sequencer settings](#sequencer-settings-cc-5264) | sequencer settings (same values as SysEx) | v2 |
| 65 | in | 0–15 | move the playhead to a step (wrapped to the length). Lands on the next clock in EXT SYNC, at once in internal sync; ignored when stopped | v6 |
| 65 | out | 0–15 | playhead: where the pattern is in time (counts from the window start). Every step, only while playing | v6 |
| 66 | out | 1–16 | memory last recalled or stored (1 after power-on) | v6 |
| 67 | out | 0 stopped, 127 playing | transport | v6 |
| 68 | out | 0 internal, 127 external | sync mode | v6 |
| 69 | out | 0–15 | step actually sounding, after direction and window. Sent after every CC 65 | v8 |
| 70 | in/out | 0–127 in, 0..length−1 out | rotation: steps right of home. Absolute, so a ramp wraps smoothly | v9 |
| 71 | in | 1–63 right by n, 65–127 left by 128−n | rotate relative to where it is now | v9 |
| 72 | in/out | 0–15 | window start step | v9 |
| 73 | in/out | 0 restart, 1 phase lock, 2 keep step | change mode for step size / length changes | v10 |
| 74 | in/out | 0 end of step, 1 beat, 2 bar, 3 end of pattern, 4 = 4 bars, 5 = 8 bars | change timing | v10 |
| 75 | in | any | bar sync: the next clock is the first beat of a bar (and of the 4- and 8-bar phrases). Phase lock also lines the pattern up on it | v10 |
| 76 | out | 0 none, 127 waiting | a step size / length change is queued | v10 |
| 117 | in | any | version query | v3 |
| 117 | out | 3–11 | version answer | v3 |
| 118 | in | ≥64 on, <64 off | reports on (sends the whole state first) or off | v3 |
| 119 | in | any | bulk SysEx dump (below) | v2 |
| PC 0–15 | in | | recall memory 1–16 | v2 |

Don't map the BeatStep's own pads or knobs to channel-16 CCs 20–76 or 117–119:
the host couldn't tell them from reports.

### Sequencer settings (CC 52–64)

| CC | setting | values |
|---|---|---|
| 52 | sequencer MIDI channel | 0–15, 0x41 = global |
| 53 | does nothing in this firmware | |
| 54 | transpose | 0x24–0x54, 0x3C = none |
| 55 | scale | 0–7 |
| 56 | direction | 0 forward, 1 reverse, 2 alternating, 3 random |
| 57 | step size | 0 = 1/4, 1 = 1/8, 2 = 1/16, 3 = 1/32 |
| 58 | pattern length | 1–16 |
| 59 | swing | 0x32–0x4B |
| 60 | gate | 0x32–0x63 |
| 61 | legato | 0 off, 1 on, 2 reset |
| 62, 63 | two halves of one packed setting | < 0x40 |
| 64 | channel-type setting | 0–15 or 0x41 |

Out-of-range values are ignored. Step size and length changes follow the
change mode and timing (CC 73/74). Direction changes apply at once and don't
restart.

### Bulk dump (CC 119)

Three SysEx messages in Arturia's *set* format, so they can be sent back as they
are to restore the pattern and settings:

```
F0 00 20 6B 7F 42 02 00 50 (pp vv)×12 F7   settings 0, 2–12
F0 00 20 6B 7F 42 02 00 52 (ss nn)×16 F7   step notes
F0 00 20 6B 7F 42 02 00 53 (ss vv)×16 F7   step on (7F) / off (00)
```

More detail for host developers (timings, rate limits, gotchas):
[docs/BEATSTEP_PATCHED_FIRMWARE.md](docs/BEATSTEP_PATCHED_FIRMWARE.md).

## Versions

Each version includes everything before it.

| version | adds | CC 117 answer |
|---|---|---|
| v1 | USB-MIDI receive fix: SysEx sharing a USB packet with clock no longer makes clocks or SysEx vanish | — |
| v2 | channel-16 control of steps, sequencer settings and memory recall; bulk SysEx dump | — |
| v3 | reports (the BeatStep sends its state on change), version query | 3 |
| v4 | powers up in EXT SYNC | 4 |
| v5 | step size / length changes restart exactly on the next clock (the first note is no longer lost) | 5 |
| v6 | reports playhead, loaded memory, transport and sync mode; host can move the playhead | 6 |
| v7 | EXT SYNC LED stays lit after the power-on LED animation | 7 |
| v8 | reports the step that actually sounds | 8 |
| v9 | rotate (SHIFT+CHAN+knob 4, CC 70/71) and window start (knob 5, CC 72) | 9 |
| v10 | phase-locked, quantised step size / length changes (knobs 6/7, CC 73–76) | 10 |
| v11 | no power-on LED animation; ~830 bytes of flash freed for future features; bar sync straight after Start fixed | 11 |

Details in [CHANGELOG.md](CHANGELOG.md).

## Flashing

Build a `.led` from Arturia's stock file (below), then flash it with Arturia MIDI
Control Center's normal firmware update. To go back, flash Arturia's stock
`BeatStep_Firmware_Update_1_2_0_3.led`. The patches only rewrite the app area;
the bootloader is never touched.

## Building from the stock file

```
./build.sh BeatStep_Firmware_Update_1_2_0_3.led out.led
```
Needs clang, ld.lld, llvm-objcopy, llvm-readelf (LLVM 15+) and python3. The
repacker refuses anything that isn't exactly stock 1.2.0.3, and checks that the
output decodes back to the intended image. The build is deterministic: the
current source (v11) gives a file with sha256
`78df43b63a85f83c4b6cabcb4e3bdd18fc3f3cb9bdf2d2be940289bc688d3745`.

About 830 bytes of flash are free for future features (v11 reuses the code of
the power-on animation and of the USB receive routine the patch replaced).
Building with `-Oz` instead of `-Os` would free about 180 more.

## Layout

```
src/          bs_patch.c (current patch), bs_patch.ld (addresses/hooks),
              repack.py / repack2.py (.led decoder + repacker), history/ (v1–v10 sources)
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
for t in test2 test3 test4 test5 test6 test7; do python3 $t.py | tail -1; done
clang -O1 -DHOST_TEST -shared -fPIC ../src/history/v1_unpack.c host_shim.c -o libunpack.so
python3 test.py && python3 fuzz.py
```
These test the logic on a PC: the receive path, control queue, dump, reports,
playhead jump, rotate and window, and when queued changes apply. They model the
BeatStep's clock handling, so timing still needs trying on the hardware.
