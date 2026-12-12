# BeatStep (original) 1.2.0.3 patches: technical notes

Two builds, both flashed with Arturia MIDI Control Center like a normal update.
Roll back by flashing the stock `BeatStep_Firmware_Update_1_2_0_3.led`.

Builds (not distributed in this repo; produce them with `../build.sh`):

| file | contents |
|---|---|
| `BeatStep_1_2_0_3_v1_usbmidi_fix.led` | v1: USB-MIDI receive fix only (same frame layout as stock) |
| `BeatStep_1_2_0_3_v2_cc16.led` | v2: + channel-16 CC/PC control and bulk dump |
| `BeatStep_1_2_0_3_v3_cc16_notify.led` | v3: + change notifications, version query (CC 117 → 3) |
| `BeatStep_1_2_0_3_v4_extsync.led` | v4: + starts up in EXT SYNC (CC 117 → 4) |
| `BeatStep_1_2_0_3_v5_clock_restart.led` | v5: + clock-aligned pattern restart (CC 117 → 5) |
| `BeatStep_1_2_0_3_v6.led` | v6: + playhead/memory/transport/sync reports, playhead jump (CC 117 → 6) |
| `BeatStep_1_2_0_3_v7.led` | v7: + EXT SYNC LED lit after the power-on animation (CC 117 → 7) |
| `BeatStep_1_2_0_3_v8.led` | v8: + sounding-step report, CC 69 (CC 117 → 8) |
| `BeatStep_1_2_0_3_v9.led` | v9: + rotate (knob 4, CC 70/71) and window start (knob 5, CC 72) (CC 117 → 9) |
| `BeatStep_1_2_0_3_v10.led` | v10: + phase-locked, quantised step size / length changes (knobs 6/7, CC 73–76) (CC 117 → 10) |
| `BeatStep_1_2_0_3_v11.led` | v11: + no power-on animation, code in reclaimed dead firmware code, bar sync after Start fixed (CC 117 → 11) |

v1 and v4 have been flashed and run on hardware; v5–v11 are PC-tested only. Each build is a superset of the
previous one. Sources for earlier builds are in `../src/history/`.

## 1. USB-MIDI receive fix (v1 and v2)

The USB OUT interrupt unpacks 4-byte USB-MIDI events into a 128-byte FIFO that the
main-loop parser drains. The original unpacker (`0x0800A640`):

1. discards everything after a SysEx end in the same packet (`[SysEx][F8]` loses the clock);
2. misaligns after any single-byte event, so `[F8][SysEx]` corrupts the SysEx; the
   parser then sees no F7 and flushes its whole buffer, clocks included;
3. drops whole packets containing CIN 0xA/0xC/0xD events;
4. lets a SysEx split across packets lose either itself or a clock.

The replacement decodes every event, assembles SysEx privately and hands it over
only when complete, passes realtime bytes straight through, and keeps 16 FIFO bytes
free for realtime. This is the cause of "the first requested SysEx parameter is
often missed" in `behaviour_beatstep.h`, and of clock drift when sending SysEx.

## Phase-locked changes (v10)

- **Clock path in EXT SYNC:** the realtime handler `0x08002FF8` counts clocks
  since Start in `0x200001BC` (−1 after `FA`; the first clock sets 0 and starts
  the sequencer through `0x08002F70(0xFA)`, which zeroes TIM1). Every later clock
  calls `0x080030B0`, which fires 25 TIM2 update events. TIM1 counts them as the
  sequencer position (`0x40012C24`), wrapping at its ARR = period − 1
  (`0x08003404` sets period `0x200001A4` and ARR). Ticks per step
  (`0x0800B6F0`): 600, 300, 150, 75 for 1/4 … 1/32, so every step boundary falls
  on a clock (24, 12, 6, 3 clocks).
- **Step task** `0x0800323C` reads TIM1, fires a step-on (event 1) whenever
  position ÷ ticks-per-step differs from `0x200001C8`, and a wrap (event 0)
  when the position goes backwards. So setting position *n* × tps and the
  current step to *n* − 1 triggers step *n* on the next pass, as the v6 jump
  does.
- **Pending change:** the step size and length setters set `0x2000020C`.
  `restart_task_hook` leaves it for `rt_hook` while clocked externally. On each
  clock `rt_hook` checks the timing (`change_due`): "end of step" and "end of
  pattern" look at TIM1 + 25 against the current tps / period; beat, bar and
  phrases at clocks since phrase zero. Once that boundary is seen it's latched
  (`armed`); phase lock then also waits for the new rate's step boundary.
  `apply_change` forwards and counts the clock itself, sets tps and period, and
  either does the v5 restart or a v6-style jump to the computed step.
- **Phrase zero** (`bar_ref`) is reset to 0 by `FA` and set to the next clock's
  count by CC 75.
- **Direction lookup with a queued shorter length:** the firmware's reverse is
  `len − 1 − slot` with the *new* length (`0x2000137C`), while the slot still
  counts the old period. `dir_map_hook` wraps the slot to the new length first.

## Rotate and window (v9)

- **SHIFT+CHAN knobs:** the knob event handler calls `0x08006B2C(knob 0–15,
  direction ±1, amount)` at `0x08005C98`. Knob 0 = gate (0x32–0x63), 1 = swing
  (0x32–0x4B), 2 = legato (0–2), the rest did nothing. `chan_knob_hook` takes
  knobs 3 and 4 and passes everything else on unchanged.
- **Step data:** `0x0800B5DC` returns the sequence (`0x2000137C`, or
  `0x200013A8` while `0x20000214` is set); step *s* is note at +2+2s, on/off
  at +3+2s. `rotate_window(n)` copies the window's *length* steps (from the start
  step, wrapping at 16) and writes them back shifted by *n*, then redraws the step
  LEDs with `0x0800923C(0x0E, 0x7F)` (what the SysEx multi-step set does).
- **Window:** `dir_map_hook` adds the start step (mod 16) to the stock direction
  lookup's result, so playback, the step-LED callback and CC 69 all use the
  windowed step.
- **Home:** rotation is counted in the patch state (`0x20004418`) and reset by
  `recall_hook` (replaces the panel recall's call `0x0800B546`; ch16 PC and SysEx
  `05` go through the panel recall), by `sysex_recall_hook` for memory 0, by a
  length change seen in the main-loop hook, and by a window move. The window
  start is at `0x2000441C`.

## Sounding step (v8)

The sequencer raises five events through the dispatcher `0x0800B47C`. Their
handlers are registered at `0x08009620`–`0x08009640` into the table at `0x20001168`:

| event | handler | what |
|---|---|---|
| 0 | `0x0800B71C` | pattern wrapped: increments the pass counter `0x20000208` |
| 1 | `0x0800BC80` | step on (argument = time slot) |
| 2 | `0x0800B58C` | gate off |
| 3 | `0x0800BD74` | clock / step LEDs |
| 4 | from `0x08009660` | (not traced) |

The step-on handler maps the slot to the step played with `0x0800B5F8`
(direction in `0x2000137C+0x26`): forward = slot, reverse = length−1−slot,
alternating = reverse when the pass counter is odd, random = the random
generator (`0x0800B660`, state `0x20000218`–`0x20000224`, never reseeded) modulo
length. It then plays `note + transpose − 60`, scale-quantised, via
`0x08007784(note, 64)` (fixed velocity), and raises the step-LED callback.

v8 replaces that call (`0x0800BC88`) with `dir_map_hook`, which calls the original
and stores the result in the patch's main-loop state (`0x20004414`). The
notification scan reports it as CC 69 right after CC 65.

## Playhead, memory, transport, sync (v6)

The sequencer's main-loop task (`0x0800323C`) reads the position (TIM1, cached at
`0x200001A0`), keeps the previous/current position at `0x200001D0`/`0x200001CC`
(to detect pattern wrap), divides by ticks-per-step (`0x200001A8`) with a swing
adjustment for odd steps (swing `0x200001B4`), and when the result differs from
`0x200001C8` stores it and raises event 1 (step on) through the dispatcher
`0x0800B47C`. The gate-off position is `0x200001AC` (`0x7FFFFFFF` = none), and
reaching it raises event 2 (gate off).

- **Reports**: `notify_scan` items 0–3 read `0x200001C8` (only while `0x2000019C`
  is set), `0x20000148`+1, `0x2000019C`, `0x200001B0`.
- **Current memory**: the firmware tracks it only for panel recall/store
  (`0x0800B530`/`0x0800B554` write `0x20000148` and set the display flag
  `0x2000014B`, then call recall/store with memory+1). The stock SysEx `05`
  handler and v2–v5's ch16 PC called recall (`0x08008E50`) directly, so the
  variable wasn't updated. v6 routes both through `0x0800B530`; memory 0 (the
  global block) and anything >16 still go straight to `0x08008E50`.
- **Jump** (`do_jump`): if a note is sounding (gate-off ≠ none), clear it and raise
  event 2 for the current step; set the position to n×ticks-per-step
  (`0x08003420`); set `0x200001CC` to the same value so the step task doesn't see
  a wrap; set `0x200001C8` = n−1 so the step task triggers n on its next pass. For
  an odd n with swing the adjusted index is still n−1 until the swing delay
  passes, so the step sounds at its swung time. In EXT SYNC while running the
  jump is stored and applied by `rt_hook` on the next `F8` instead of the stock
  25-tick advance (the clock is still forwarded and counted).

## Clock-aligned pattern restart (v5)

Changing step size or pattern length makes the firmware set a "restart pending"
flag (`0x2000020C`); a main-loop task (`0x08009684`) later does an internal
Stop, recomputes the pattern timing, resets position and Starts. With external
clock, the host sends the change just before the phrase's first clock. The
BeatStep processes that clock first (step 1 starts), then on its next main-loop
pass the restart task stops it, so the first note is lost.

v5 hooks two places:
- `0x0800C484` (parser → realtime handler) → `rt_hook`: on `F8`, if a restart
  is pending, sync mode is external (`0x200001B0`==2), the host has started
  (`0x200001B8`) and the sequencer runs (`0x2000019C`), then it forwards the
  clock as the stock handler does, bumps the clock count, does internal Stop,
  recomputes ticks-per-step/period (as `0x08009684`), sets position 0 and does
  internal Start. That is the same thing the first clock after a MIDI Start
  does, minus forwarding a Start to the MIDI out. Otherwise it calls the stock
  handler.
- `0x0800B7F2` (main loop → stock restart task) → `restart_task_hook`: under the
  same conditions it leaves the pending restart for `rt_hook`; otherwise it
  calls the stock task.

Result: in EXT SYNC while running, every length/step-size restart starts exactly
on a clock with step 1 sounding, whatever sent the change. Internal sync and the
stopped state are unchanged.

## EXT SYNC at power-up (v4, LED fix v7, no animation v11)

v11: the animation is skipped. It only drew LEDs, but while its countdown
(`0x20000002`, decremented every 10th SysTick, starting about 2.7 s worth) was
non-zero, these main-loop tasks returned straight away: `0x080068D4`,
`0x08006A08`, `0x08007920`, `0x080085BC`, `0x08009260` (panel scan and LED
updates), and partly `0x08002D54` / `0x08002E44`. USB, the MIDI parser and the
sequencer were never gated. `boot_hook` sets the countdown to 0, and the main
loop's call to the animation (`0x0800B7F6`) now calls `boot_led_service`,
which on its first pass does the animation's ending (`0x0800255C(0)`, then
LED of button `0x5A` with `(0, 1)`) and lights EXT SYNC. The animation's code is
then dead and reused (see Patch area).

v7: the power-on LED animation is a main-loop task (`0x080088F4`). SysTick
counts `0x20000002` down; the task acts whenever it differs from its last-seen
copy `0x2000010A`, and when it reaches 0 it blanks every LED
(`0x0800255C(0)`) and lights LED `0x5A`. Since that runs after `boot_hook`, the
EXT SYNC LED was wiped. Now `boot_hook` sets the mode and a pending flag
(`0x20004480`); `boot_led_service`, called from the main-loop hook, lights the LED
once both the countdown and its last-seen copy are 0, i.e. after the task has
done its final wipe, and only if the mode is still external.

Original v4 description:

The firmware's last start-up call (`bl 0x0800B458` at `0x0800B7E4`) is redirected
to `boot_hook`, which makes that call and then does what one press of the Ext
Sync button does (handler at `0x080028EA`): sync mode `0x200001B0` = 2, which
stops the internal tempo timer, and the Ext Sync LED goes on. The button still
toggles back to internal as normal.

## 2. Channel-16 control (v2)

CC and Program Change on **MIDI channel 16** are removed from the normal MIDI stream
in the USB interrupt and run from the main loop through the same internal routines
the SysEx handler uses. So they behave exactly like the equivalent SysEx, with no
thru/transposition side effects and no SysEx parsing. Notes on ch16 and everything
on other channels are untouched.

| message (ch 16) | action | SysEx equivalent |
|---|---|---|
| CC 20–35 = n | step 1–16 note = n | `02 00 52 ss nn` |
| CC 36–51 = v | step 1–16 on (v>0) / off (v=0) | `02 00 53 ss vv` |
| CC 52+p = v (p = 0, 2–12) | sequencer param p = v (raw SysEx value) | `02 00 50 pp vv` |
| CC 117 (any value) | v3: replies CC 117 = patch version (3) | — |
| CC 118 ≥ 64 / < 64 | v3: change notifications on / off (default off) | — |
| CC 119 (any value) | bulk dump (below) | — |
| PC 0–15 | recall memory 1–16 | `05 01`…`05 10` |

Sequencer params as the 1.2.0.3 code handles them:

| p | CC | meaning (range accepted) |
|---|---|---|
| 0 | 52 | channel (0–15, or 0x41 = global) |
| 1 | 53 | ignored by this firmware (no handler) |
| 2 | 54 | transpose (0x24–0x54, 0x3C = none) |
| 3 | 55 | scale (0–7) |
| 4 | 56 | mode / direction (0–3) |
| 5 | 57 | step size (0–3 = 1/4…1/32) |
| 6 | 58 | pattern length (1–16) |
| 7 | 59 | swing (0x32–0x4B) |
| 8 | 60 | gate (0x32–0x63) |
| 9 | 61 | legato (0–2) |
| 10, 11 | 62, 63 | two halves of a packed setting (<0x40) |
| 12 | 64 | channel-type setting (0–15 or 0x41) |

Out-of-range values are ignored, as with SysEx. The control queue holds 127
messages between main-loop passes.

### Change notifications (v3)

With CC 118 ≥ 64, the BeatStep reports every sequencer value as a ch16 CC, using
the same numbers you'd use to set it (CC 20–35 notes, 36–51 on/off as 0/127, 52–64
params). It sends the full state once when enabled, then only what changes,
whatever caused the change: pads, knobs, shift functions, preset recall via
buttons/PC/SysEx, or MCC.

- The device keeps a snapshot and compares on every main-loop pass, so it
  doesn't need hooks into each UI path.
- No echo: values the host sets via ch16 aren't reported back. If the firmware
  rejects or clamps one, the real value *is* reported, so the host stays correct.
- At most 8 CCs per pass, and only while the 256-byte USB TX ring is below 192
  bytes, so the BeatStep's own notes/clock output are never crowded out. A
  16-step preset change arrives within a few passes.
- The dump also observes the 192-byte limit.

Typical host startup: `CC117` (detect the patch) → `CC118 127` (receive full
state, then deltas). From then on, just mirror incoming CCs.

### Bulk dump

CC 119 on ch16 makes the BeatStep send three SysEx messages, already in **set**
format. Send them back unchanged to restore the state:

```
F0 00 20 6B 7F 42 02 00 50  00 v 02 v 03 v … 0C v        F7   (34 bytes, 12 params)
F0 00 20 6B 7F 42 02 00 52  00 n 01 n … 0F n             F7   (42 bytes, step notes)
F0 00 20 6B 7F 42 02 00 53  00 v 01 v … 0F v             F7   (42 bytes, on=7F / off=00)
```

Each message is queued for USB only when it fits whole in the 256-byte TX ring.
Otherwise it waits for the next main-loop pass, so a dump is never truncated.
Replay the `52`/`53` messages to restore a pattern live. Be careful replaying the
`50` message mid-performance, because some of those params restart the pattern.

## Notes for usb_midi_clocker

- The "sacrificial" Transpose request isn't needed with either build.
- Preset numbering: the firmware's recall/store code treats memory **0**
  differently from 1–16 (a separate code path that reads/writes the first settings
  block). `send_preset_change`/`send_preset_save` currently send 0–15 (`/*1+*/` is
  commented out). So "pattern 1" hits that special slot and memory 16 is never
  used. Worth testing with `1+`.
- SysEx `06` (store) writes flash with USB interrupts and SysTick masked for tens
  of ms. Keep it out of live use. Set (`02`), recall (`05`) and everything on ch16
  don't write flash.
- The USB TX ring is 256 bytes. One-value-per-request polling replies cost 16 bytes
  each, so keep about 8 requests outstanding at most, or use the ch16 dump.

## Memory map of the patch (v2)

- `0x0800A640` → `b.w unpack2` (old unpacker bypassed)
- `0x0800B816` → main-loop `bl loop_hook`; `loop_hook` handles the control
  queue, then any pending dump, then calls the original parser `0x0800BF84`
- `0x08005C98` → `bl chan_knob_hook` (v9); `0x0800B546` → `bl recall_hook` (v9)
- `0x0800BC88` → `bl dir_map_hook` (v8)
- `0x0800C282` → `bl sysex_recall_hook` (v6)
- `0x0800B7F2` → `bl restart_task_hook` (v5); `0x0800C484` → `bl rt_hook` (v5);
  `0x0800B7E4` → `bl boot_hook` (v4); `0x0800B7F6` → `bl boot_led_service` (v11,
  was the animation task)
- `0x0800CA60–0x0800D4FF` (v11): main patch code. It may reach into the last
  page (`0x0800D400`), which also holds the image checksum; the repacker then
  writes that page whole, and the linker script asserts the code stays below
  `0x0800D7FE`.
- Reused dead firmware code (v11), each checked by the linker script and the
  repacker:
  - `0x080088F4–0x08008ABF` (460 bytes, was the power-on animation task):
    `rotate_window`, `chan_knob_hook`, `do_jump` (436 bytes);
  - `0x0800A644–0x0800A7BF` (380 bytes, the stock USB unpacker behind the
    `unpack2` trampoline; its only callers, `0x08005100` and `0x08005136`, call
    `0x0800A640`): `boot_hook`, `boot_led_service`, `g50`, `dir_map_hook`
    (342 bytes).
  - Nothing else branches into or points at either range.
- Free: about 766 bytes in the main area plus 62 in the reused ones. Compiling
  with `-Oz` instead of `-Os` would save about 180 more (all patch code would
  be regenerated, so it would need retesting). (`src/bs_patch.c`, linked by `src/bs_patch.ld`)
- RAM `0x20004000–0x20004483`: patch state, above the firmware's stack top
  `0x20001DB8`, which is unused on the 20 KB part
- v2 replaces the stock file's last frame with five frames that use only the
  stock commands (`09` erase, `0A` buffer write, `0B` program) and the stock
  maximum frame size (1037 bytes), and keep the trailing `0D`/`0E` commands
  verbatim.

## Rebuilding / testing

Easiest: `../build.sh stock_1_2_0_3.led out.led`. Manually:

```
clang --target=thumbv7m-none-eabi -mcpu=cortex-m3 -mthumb -Os -ffreestanding -fno-builtin \
  -fno-pic -ffunction-sections -fno-unwind-tables -fno-asynchronous-unwind-tables \
  -mllvm -enable-machine-outliner=never -c src/bs_patch.c -o bs_patch.o
ld.lld -T src/bs_patch.ld bs_patch.o -o bs_patch.elf
(cd src && python3 repack2.py /path/to/BeatStep_Firmware_Update_1_2_0_3.led ../bs_patch.elf ../out.led)

# host tests (model of the original code vs the patch)
clang -O1 -DHOST_TEST -shared -fPIC src/bs_patch.c test/host_shim2.c -o test/libbs.so
cd test && python3 test2.py && python3 test3.py && python3 test4.py && python3 test5.py && python3 test6.py
```
(`test.py`/`fuzz.py` are the v1 original-vs-fixed comparison and need
`libunpack.so` built from `src/history/v1_unpack.c` + `host_shim.c`.)

## .led format

Frames: `u16be len` + body; body = `6A 04 DA 31` + commands + `00` + `u16le`
checksum (−Σ body bytes before it). Commands: `09 aaaaaa nnnn` erase,
`0A oooooo nnnn data` write RAM buffer, `0B aaaaaa nnnn` program buffer to flash
offset. App at `0x08002000`; image checksum = −Σ(`0x08002000`…`0x0800D7FD`),
stored LE at `0x0800D7FE`.
