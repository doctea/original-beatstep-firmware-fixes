# Changelog

## v11: no power-on animation; flash space freed (2026-12-12)
- **No power-on LED animation.** It was a main-loop task that ran for about
  2.7 s and blocked the panel scan and LED tasks meanwhile (MIDI, clock and the
  sequencer ran anyway). `boot_hook` zeroes its countdown, and the main loop's
  call to it (`0x0800B7F6`) now calls `boot_led_service`. On the first pass that
  does what the animation did at its end (all LEDs off, LED of button `0x5A`),
  then lights EXT SYNC.
- **Flash freed.** Patch code now also lives in two stretches of dead firmware
  code: the animation task (`0x080088F4`–`0x08008ABF`, 460 bytes) and the stock
  USB unpacker after its trampoline (`0x0800A644`–`0x0800A7BF`, 380 bytes).
  Nothing else calls into either. The linker script and repacker check that
  the code stays inside them. Main patch code now ends at `0x0800D4FF`: about
  830 bytes free in all.
- **Bar sync (CC 75) straight after a Start** (before its first clock) no longer
  realigns the pattern a clock late. The Start already makes that clock phrase
  zero.
- `repack2.py` no longer writes a debug copy of the image to a fixed path (it
  failed on other machines after writing the `.led`).
- CC 117 replies 11.
- Status: built and PC-tested, not yet tested on hardware.

## v10: step size and length changes stay in phase (2026-12-12)
- **Change mode** (SHIFT+CHAN+knob 6, CC 73 in/out), for step size and length
  changes while clocked externally:
  - 0 restart: step 1 on the change (v5 behaviour);
  - 1 **phase lock** (default): the pattern continues where it would be had it
    always run at the new setting since phrase zero (Start or bar sync);
  - 2 keep step: the next step starts on the change, at the new rate.
- **Change timing** (SHIFT+CHAN+knob 7, CC 74 in/out): 0 end of the current step
  (default), 1 beat, 2 bar, 3 end of pattern, 4 = 4 bars, 5 = 8 bars. Phase lock
  also waits for a step boundary of the new rate.
- **Bar sync** (CC 75 in): the next clock is the first beat of a bar and of the
  4- and 8-bar phrases. In phase lock the pattern is lined up on it.
- **Change pending** (CC 76 out): 127 while a change waits, 0 when applied.
- While a shorter length is queued, the old timing plays the new length's steps,
  so reverse can't go below step 1.
- Internal sync and stopped: unchanged (changes apply at once).
- The knobs stop at the ends; mode and timing go back to the defaults at
  power-on.
- CC 117 replies 10. Full state on enable is 53 values (+ CC 69 once a step has
  sounded).
- The patch area is now full: code ends at `0x0800D7F7`, 6 bytes short of the
  image checksum.
- README rewritten: features, panel controls and a table of every CC.
- Status: built and PC-tested, not yet tested on hardware.

## v9: rotate and window the pattern (2026-12-11)
- **Rotate:** shifts the stored steps (note and on/off) round inside the
  playing window, wrapping, without touching the playback position.
  - SHIFT+CHAN+knob 4: clockwise = right, anti-clockwise = left, one step per
    detent, no end stops.
  - CC 70 (in/out): rotation from home, 0..length−1. Absolute, so ramps wrap
    smoothly either way. Host-set values aren't echoed.
  - CC 71 (in): relative, 1–63 = right by n, 65–127 = left by 128−n.
  - Home (rotation 0) resets on memory recall (panel, ch16 PC, SysEx), on a
    length change, and when the window start moves.
  - The BeatStep's step LEDs are redrawn; changed steps are reported as usual.
- **Window start:** playback runs from the start step for the pattern length,
  wrapping past step 16 (start 14, length 4 = 14, 15, 16, 1). Applied in the
  direction lookup, so it never restarts anything.
  - SHIFT+CHAN+knob 5, wrapping both ways.
  - CC 72 (in/out): 0–15. Not stored in memories; kept across recall.
  - The sounding step (CC 69) includes the window offset.
- New hooks: `0x08005C98` (SHIFT+CHAN knob dispatch → `chan_knob_hook`; knobs
  1–3 and 6–16 go to the stock handler) and `0x0800B546` (panel recall →
  `recall_hook`). The patch now also uses the last flash page; the repacker
  writes that page whole (code + image checksum).
- CC 117 replies 9. Full state on enable is 50 values (+ CC 69 once a step has
  sounded).
- Status: built and PC-tested, not yet tested on hardware.

## v8: report the sounding step (2026-12-11)
- Notifications now also send CC 69: the step that actually sounds, 0–15,
  after the direction is applied (in reverse, alternating and random it differs
  from the playhead, CC 65). It's sent right after every playhead report, even
  when the same step sounds again (random repeats).
- New hook at `0x0800BC88`: the step-on handler's call to the direction lookup
  `0x0800B5F8`. It records the result and returns it unchanged.
- CC 117 replies 8. The full state on enable is still 48 values until the first
  step has sounded.
- New `docs/IDEAS.md`: how the sequencer works inside, and ideas for later
  (phase lock, step window, stride, density, velocity).
- Status: built and PC-tested, not yet tested on hardware.

## v7: EXT SYNC LED survives the power-on animation (2026-12-11)
- v4–v6 lit the EXT SYNC LED at the end of start-up, but the power-on LED
  animation runs afterwards from the main loop (task `0x080088F4`, countdown
  `0x20000002` decremented by SysTick, last-seen copy `0x2000010A`) and blanks
  all LEDs when it finishes (`0x0800255C(0)`), so the LED went off and stayed off.
  The sync mode itself was already external.
- `boot_hook` still switches to external sync at the end of start-up, but only
  marks the LED as pending; `boot_led_service` (run each main-loop pass from
  the main-loop hook) lights it once the animation has processed its final step,
  unless the user switched back to internal meanwhile.
- CC 117 replies 7.
- Status: built and PC-tested, not yet tested on hardware.

## v6: playhead, memory, transport and sync reporting; playhead jump (2026-12-11)
- Notifications (CC 118 on) now also report, on channel 16:
  CC 65 playhead (step 0–15, while playing), CC 66 loaded memory (1–16),
  CC 67 transport (127 playing / 0 stopped), CC 68 sync (127 external / 0 internal).
  These are scanned first, so a memory recall's flood of step changes can't
  delay them.
- CC 65 inbound moves the playhead to step n (wrapped to the pattern length).
  In EXT SYNC while running it lands on the next clock, like a clean start of
  step n; in internal sync it's immediate; ignored when stopped. The sounding
  note gets its note-off first; swing on odd steps is respected.
- Program Change on ch16 and SysEx `05 nn` recall now go through the panel's
  recall path (`0x0800B530`), so the firmware's current-memory variable
  (`0x20000148`) is updated as it is for panel recalls.
- New hook at `0x0800C282` (SysEx recall). CC 117 replies 6.
- Status: built and PC-tested, not yet tested on hardware.

## v5: clock-aligned pattern restart (2026-12-10)
- In EXT SYNC while running, step size / pattern length changes now restart the
  pattern on the next MIDI clock as a clean start at step 1. Previously the
  restart came one main-loop pass after that clock and cut off the new phrase's
  first note.
- New hooks at `0x0800C484` (realtime dispatch) and `0x0800B7F2` (restart task).
- CC 117 replies 5.
- Repacker: handle edits in page `0xC400`, whose program command lives in the
  regenerated final frame. Earlier builds didn't touch that page and still
  rebuild identically.
- Status: built and PC-tested, not yet tested on hardware.

## v4: EXT SYNC at power-up
- Boot hook at `0x0800B7E4` does what one press of Ext Sync does.
- CC 117 replies 4. Flashed and working on hardware.

## v3: change notifications
- CC 118 enables notifications: full state, then deltas, as channel-16 CCs.
  No echo of host-sent values; rate-limited and TX-headroom-aware.
- CC 117 version query (replies 3). Parser is now a tail call, so it uses no
  extra stack.

## v2: channel-16 control + bulk dump
- CC 20–35 step notes, 36–51 step on/off, 52–64 sequencer params, PC 0–15
  memory recall, CC 119 bulk dump in replayable "set" format.
- New code at `0x0800CA60` (free flash); main-loop hook at `0x0800B816`.

## v1: USB-MIDI receive fix
- Replaced the USB OUT unpacker at `0x0800A640`. Correct per-CIN decoding,
  whole-packet processing, SysEx assembled privately and pushed only when
  complete, 16 FIFO bytes reserved for realtime.
- Flashed and working on hardware.
