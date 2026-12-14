# Patched BeatStep firmware: context for usb_midi_clocker work

Background for working on `behaviour_beatstep.h/.cpp` against the patched
Arturia BeatStep (original model) firmware. The firmware side is finished and
installed (v4 flashed and working; v5–v11 built); this note covers what the host can rely on.

## What was wrong with stock firmware 1.2.0.3

The BeatStep's USB-MIDI receive code (inside the USB interrupt, at `0x0800A640`
in the app image) mishandled USB packets carrying several events:

- events after a SysEx end in the same packet were discarded (`[SysEx][F8]` lost the clock);
- after any single-byte event (e.g. `F8`) it lost alignment and corrupted the
  rest of the packet, so a following SysEx arrived without `F7` and the parser
  flushed its whole buffer, clocks included;
- packets containing Program Change / Channel Pressure / Poly AT were dropped whole.

Hosts (Teensy USBHost_t36 and PCs alike) routinely pack several events per
packet, so **SysEx traffic made clocks vanish and SysEx requests go missing**.
That's why the old Nexus6 code has the "first requested sysex parameter is often missed"
sacrificial Transpose request, `wait_before_changing`, and paused request queues.
**With patched firmware none of these workarounds are needed.** The fix is in
every patched build (v1–v4), and SysEx still works exactly as before.

## Firmware builds

| build | contents | CC 117 reply |
|---|---|---|
| v1 | receive fix only | none (no ch16 layer) |
| v2 | + channel-16 control + bulk dump | none |
| v3 | + change notifications + version query | 3 |
| v4 | + powers up in **EXT SYNC** mode (LED on, internal tempo timer off) | 4 |
| v5 | + clock-aligned pattern restart (fixes lost first note after step size / length change) | 5 |
| v6 | + playhead / memory / transport / sync reporting, playhead jump | 6 |
| v7 | + EXT SYNC LED stays on after the power-on LED animation | 7 |
| v8 | + reports the step that actually sounds (CC 69) | 8 |
| v9 | + rotate (knob 4, CC 70/71) and window start (knob 5, CC 72) | 9 |
| v10 | + phase-locked, quantised step size / length changes (knobs 6/7, CC 73–76) | 10 |
| **v11 (latest)** | + no power-on LED animation, flash space freed, bar sync straight after Start fixed | 11 |

## Channel-16 protocol (v3/v4)

All on **MIDI channel 16** (USBHost_t36 channel number `16`). The BeatStep takes
ch16 CC/PC out of its normal MIDI stream, so they never cause thru/transpose
side effects. Notes on ch16 and everything on other channels behave as stock.

### Host → BeatStep

| message | effect | SysEx equivalent |
|---|---|---|
| CC 20–35 = n | step 1–16 note | `02 00 52 ss nn` |
| CC 36–51 = v | step 1–16 on (v>0) / off (v=0) | `02 00 53 ss vv` |
| CC 52+p = v | sequencer param p (raw SysEx value) | `02 00 50 pp vv` |
| CC 65 = n | (v6) move playhead to step n (0–15, wrapped to pattern length) | — |
| CC 70 = n | (v9) rotate to n steps from home (0..length−1, wraps); not echoed | — |
| CC 71 = v | (v9) rotate relative: 1–63 right by v, 65–127 left by 128−v | — |
| CC 72 = n | (v9) window start step 0–15 | — |
| CC 73 = n | (v10) change mode: 0 restart, 1 phase lock, 2 keep step | — |
| CC 74 = n | (v10) change timing: 0 end of step, 1 beat, 2 bar, 3 end of pattern, 4 = 4 bars, 5 = 8 bars | — |
| CC 75 (any) | (v10) bar sync: the next clock is the first beat of a bar | — |
| CC 117 (any) | version query → replies CC 117 = build number (3–11) | — |
| CC 118 ≥64 / <64 | change notifications on / off | — |
| CC 119 (any) | bulk SysEx dump (below) | — |
| PC 0–15 | recall memory 1–16 (v6: also updates the device's "current memory", as a panel recall does) | `05 01`…`05 10` |

Playhead jump details (v6):
- In EXT SYNC while running (host has sent Start), the jump lands **on the next
  clock**: that clock becomes the start of step n, like the first clock after a
  MIDI Start. Send it just before the clock where step n should begin.
- In internal sync it happens immediately. When stopped it's ignored.
- The currently sounding note gets its note-off first. On an odd step with swing
  > 50%, the step still sounds after its swing delay.
- If a step-size/length change applies on the same clock, the change happens
  first, then the jump.

Sequencer params (p → CC), as firmware 1.2.0.3 actually handles them:

| p | CC | meaning / accepted values |
|---|---|---|
| 0 | 52 | sequencer channel (0–15, 0x41 = global) |
| 1 | 53 | **no-op in this firmware** (docs online call it seq channel, but it's ignored) |
| 2 | 54 | transpose (0x24–0x54, 0x3C = none) |
| 3 | 55 | scale (0–7) |
| 4 | 56 | direction/mode (0 fwd, 1 rev, 2 alt, 3 random) |
| 5 | 57 | step size (0–3 = 1/4, 1/8, 1/16, 1/32) |
| 6 | 58 | pattern length (1–16) |
| 7 | 59 | swing (0x32–0x4B) |
| 8 | 60 | gate (0x32–0x63) |
| 9 | 61 | legato (0 off, 1 on, 2 reset) |
| 10/11 | 62/63 | two halves of a packed setting (<0x40) |
| 12 | 64 | channel-type setting (0–15 or 0x41) |

Out-of-range values are ignored by the firmware, as with SysEx. Length and
step size changes follow the change mode and timing (v10, below). Direction
changes apply at once and don't restart.

### BeatStep → host

- **CC 117 = version** in reply to a query.
- **State reports (v6)**, sent with the notifications below and scanned first
  each pass:

  | CC | value |
  |---|---|
  | 65 | playhead: current step 0–15 (time slot in the pattern; in reverse/random modes this is not the step number that sounds). Only while playing. |
  | 70 | (v9) rotation from home, 0..length−1 |
  | 72 | (v9) window start step, 0–15 |
  | 73 | (v10) change mode, 0–2 |
  | 74 | (v10) change timing, 0–5 |
  | 76 | (v10) change pending: 127 while a step size / length change waits, 0 when applied (EXT SYNC only) |
  | 69 | (v8) the step that actually sounds, 0–15, after direction is applied. Sent straight after every CC 65 while playing, even if it's the same step as last time. Not sent until the first step has sounded. |
  | 66 | loaded memory 1–16 (as last recalled/stored via panel, ch16 PC or SysEx `05`/`06`; 1 after power-up) |
  | 67 | transport: 127 playing, 0 stopped |
  | 68 | sync mode: 127 external, 0 internal |

  The playhead changes every step, so expect one CC per step while playing
  (two from v8: CC 65 then CC 69).

  How direction maps the playhead to the sounding step (firmware `0x0800B5F8`):
  forward = playhead; reverse = length − 1 − playhead; alternating = forward on
  even passes and reverse on odd ones (pass count since start, not
  reported); random = the firmware's random generator modulo length. In
  alternating and random, CC 69 is the only reliable way to know the step.
  Host-originated jumps *are* reported (as the new step), unlike other values.
- **Change notifications** (after CC 118 ≥64): the device sends the **full state
  once** (44 CCs: params 0, 2–12, 16 notes, 16 on/off), then **only changes**,
  whatever caused them (pads, knobs, shift functions, memory recall, MCC, host).
  Same CC numbers as the table above; step on/off reported as 0/127.
  - Values the host sets via ch16 are **not echoed**, unless the firmware
    rejected or clamped them, in which case the real value is sent.
  - The full state is 53 CCs (v10; 50 in v9, 48 in v6–v8), plus CC 69 once a step has sounded.
  - Rate-limited: ≤8 CCs per firmware main-loop pass, and only while its
    256-byte USB TX ring is below 192 bytes. A memory recall's 32+ changes
    arrive over a few ms.
  - The "notifications on" flag is lost when the BeatStep resets, so
    **re-handshake on every USB connect**.
- **Bulk dump** (after CC 119): three SysEx messages in *set* format, so they
  can be sent back verbatim to restore:
  ```
  F0 00 20 6B 7F 42 02 00 50 (pp vv)×12 F7   params 0,2..12   (34 bytes)
  F0 00 20 6B 7F 42 02 00 52 (ss nn)×16 F7   step notes       (42 bytes)
  F0 00 20 6B 7F 42 02 00 53 (ss vv)×16 F7   step on 7F/off 00 (42 bytes)
  ```
  The `02 00 pp` set message accepts many `cc vv` pairs per message (stock too).

### Rotate and window (v9)

On the BeatStep, hold SHIFT+CHAN:
- **knob 4** rotates the pattern: clockwise right, anti-clockwise left, one step
  per detent, no end stops;
- **knob 5** moves the window start, wrapping both ways.

How it behaves:
- **Rotate** moves the stored steps (note and on/off) round inside the window,
  wrapping. The playback position doesn't move: the next step simply plays the
  shifted data. The changed steps are reported (CC 20–51) like any other edit,
  and the BeatStep's LEDs, editing and memory store all see the rotated pattern.
- **Home** is rotation 0. It resets on memory recall, length change and window
  move. A memory stored while rotated has the rotated pattern as its home.
- **Window:** playback runs from the start step for the pattern length,
  wrapping past 16. Start 14 with length 4 plays steps 14, 15, 16, 1. Steps
  outside the window keep their data. It's applied at playback, so changing it
  never restarts the pattern or loses sync. It isn't stored in memories.
- **CC 69** (sounding step) includes the window offset. **CC 65** (playhead)
  doesn't; it's still the time position, 0..length−1.

### Step size and length changes (v10)

Applies in EXT SYNC while running. In internal sync, or when stopped, changes
apply at once as stock.

**Change mode** (CC 73, SHIFT+CHAN+knob 6):
- 0 **restart**: step 1 starts on the clock the change applies (v5).
- 1 **phase lock** (default): the step is worked out from the clock count since
  phrase zero: step = (clocks ÷ clocks per step) mod length. The pattern is where
  it would be had it always run at the new setting.
- 2 **keep step**: the step after the current one starts on the change, at the
  new rate.

**Change timing** (CC 74, SHIFT+CHAN+knob 7): 0 end of the current step
(default), 1 beat (24 clocks), 2 bar (96), 3 end of pattern, 4 = 4 bars (384),
5 = 8 bars (768). Beats and bars count from phrase zero. Phase lock then also
waits for a step boundary of the new rate (on the same grid), so 1/16 → 1/4 can
wait up to a beat.

**Phrase zero** is the first clock after MIDI Start, or the clock after a **bar
sync** (CC 75). The BeatStep only plays after a Start, so the Start is normally
all it needs. To move the downbeat, send CC 75 just before it, like the playhead
jump. In phase lock it also lines the pattern up: step = 0 on that clock. (v11: a bar sync between a Start and its first clock changes
nothing, since that clock is phrase zero already. v10 realigned it a clock late.)

Details:
- When a change applies, the sounding note gets its note-off and the new step
  triggers on that clock, as with the playhead jump.
- **CC 76** reports a queued change (127) and its end (0), so the host can show
  "queued". There's no need to hold changes back on the host any more.
- While a shorter length is queued, the old timing plays the new length's steps
  (so reverse never goes below step 1).
- Mode and timing aren't stored; they're back to phase lock / end of step after
  power-on. Set them after the handshake if you want something else.
- Panel knobs 6 and 7 stop at the ends and show nothing on the BeatStep; the
  host sees changes as CC 73/74.

### Things not covered (yet)

- Pad/knob mappings (SysEx groups 1–6) are **not** reported or dumped. Playhead,
  memory, transport and sync are reported (v6) but not part of the dump.
- Don't map BeatStep pads/knobs to ch16 with CC 20–76 or 117–119; the host
  couldn't tell them from state reports.

## Gotchas still true with patched firmware

- **Memory numbering:** the firmware treats memory **0** as a special global
  block and **1–16** as the 16 memories. SysEx `05 nn` / `06 nn` take nn raw, so
  the existing 0-based `send_preset_change()` / `send_preset_save()` (with
  `/*1+*/` commented out) hit slot 0 for "pattern 1" and never use memory 16.
  PC on ch16 is already +1 (PC 0 = memory 1).
- **Store (`06`) writes flash**, masking USB interrupts and the BeatStep's
  SysTick for tens of ms. Avoid during playback. Set (`02`), recall (`05`) and
  all ch16 messages don't touch flash.
- **USB TX ring on the BeatStep is 256 bytes;** overflow silently drops its output
  (including its own notes). Polling with single-value SysEx gets (16-byte
  replies) should keep ≤ ~8 outstanding; better to use notifications or the dump.
- **RX FIFO on the BeatStep is 128 bytes.** The patched receive path keeps 16
  bytes reserved for clock and drops a whole SysEx rather than truncating it, so
  very large SysEx bursts can still lose SysEx (not clock). Pace bursts.
- **Pattern restarts (v5; v10 changes this):** from v10 the default is phase
  lock, not restart: see "Step size and length changes (v10)". What follows is
  the restart mode (CC 73 = 0). Changing step size or pattern length restarts the
  pattern (firmware design). In EXT SYNC while running (host has sent Start),
  v5 performs that restart **on the next MIDI clock**, exactly like the first
  clock after a MIDI Start, so step 1 plays on that clock. Applies whatever sent
  the change (ch16 CC, SysEx, panel). Stock firmware (and v1–v4) restarted one
  main-loop pass *after* that clock, cutting off the first note of the new
  phrase. So send queued length/step-size changes just **before** the clock that
  should become step 1, which `on_end_phrase_pre_clock()` already does. No MIDI
  Start/Stop is sent out of the BeatStep for these restarts. Direction changes
  don't restart. In internal sync, or when stopped, stock behaviour applies.
- **EXT SYNC at power-up (v4):** the BeatStep won't play from its own tempo
  until the host sends clock (or the user presses Ext Sync to go internal).
- **No power-on animation (v11):** the panel works straight away. (USB and MIDI
  always worked during the animation.)

## Host changes already made (patch `usb_midi_clocker-beatstep-patched-fw.patch`)

Branch `beatstep-patched-fw`, one commit on top of `7d5417e`, touching only
`include/behaviours/behaviour_beatstep.h` and `src/behaviours/behaviour_beatstep.cpp`.

- Constants `BEATSTEP_CTRL_CHANNEL` (16), `BEATSTEP_CC_*`, probe/heartbeat timings.
- `setup_callbacks()` adds `setHandleControlChange(beatstep_handle_control_change)`
  (and the `_2` variant); new global handlers in the .cpp.
- `init()` override (called by `connect_device()` on every USB connect) →
  `link_reset()`.
- `receive_control_change()` override: ch16 → `handle_ctrl_cc()`; other CCs are
  ignored as before unless `forward_other_ccs` is set.
- Inside `#ifdef ENABLE_BEATSTEP_SYSEX`:
  - **link state machine** `link_state`: `LINK_IDLE → LINK_PROBING → LINK_SYNCED`
    or `LINK_STOCK`, driven by `link_loop()` from `loop()`:
    - 250 ms after connect, send CC 117 every 150 ms, up to 5 tries; no reply →
      `LINK_STOCK` (SysEx fallback, all old behaviour).
    - on CC 117 reply → `LINK_SYNCED`, send CC 118 127 (full state follows).
    - heartbeat CC 117 every 3 s; 2 missed replies (500 ms timeout) →
      `link_reset()` (re-handshake, full state again).
  - **mirror**: `seq_param[13]`, `step_note[16]`, `step_on[16]` (`-1` = unknown),
    `state_changes` counter. `apply_reported_seq_param()` also updates the
    existing `direction`/`sent_direction`, `pattern_step_size`/`sent_step_size`,
    `pattern_length`/`sent_pattern_length`, `swing`, `gate`, `legato`.
  - `set_sysex_parameter()` first tries `send_as_ctrl_cc()`: when synced, params
    for group 0x50 (except p1) and 0x52/0x53 go out as ch16 CCs. Everything else
    is still SysEx.
  - New API: `set_step_note(step, note)`, `set_step_on(step, on)`,
    `get_step_note()`, `get_step_on()`, `request_dump()`, `is_patched_firmware()`,
    `get_link_status()`, `link_reset()`.
  - `request_all_sysex_parameters()` returns immediately when synced (nothing to poll).
  - `send_preset_change()` sends PC on ch16 when synced; SysEx path unchanged
    (still has the 0-based caveat, now commented).
  - Menu: "Firmware link" status line and "Re-sync with BeatStep" action.
- The patch version from CC 117 is stored (`patch_version`) but not checked.

Known host bug (not fixed by the patch): in `sysex_parameters[]`
(`behaviour_beatstep.h`, around line 453) the "Step Size" entry requests
`BEATSTEP_DIRECTION` instead of `BEATSTEP_STEP_SIZE`, so SysEx polling / auto-fetch
writes the direction value into `pattern_step_size`. Only matters on the SysEx
(stock firmware) path.

Not done in the host yet:
- handling the v6 reports (CC 65–68 currently fall through `handle_ctrl_cc()`
  and are dropped) and a `set_playhead()` sender;
- dump capture/replay (incoming dump SysEx reaches the existing `handle_sysex()`
  unparsed);
- removing the now-unneeded workarounds (sacrificial Transpose request,
  request queue pacing) when synced;
- any UI for per-step data.

## Firmware internals (only if needed)

App image at `0x08002000`, STM32F103 (64 KB flash, 20 KB RAM). Patch code at
`0x0800CA60`–`0x0800D4FF`, `0x080088F4`–`0x08008AA7` and `0x0800A644`–`0x0800A799` (v11); patch RAM `0x20004000`–`0x20004483` (above the
firmware's stack top `0x20001DB8`). Hooks: `0x0800A640` (USB unpacker →
`unpack2`), `0x0800B816` (main loop parser call → `loop_hook`, which handles the
ch16 queue / dump / notifications and then tail-calls the original parser
`0x0800BF84`), `0x0800B7E4` (end of startup → `boot_hook`, EXT SYNC), `0x0800B7F2` (main loop's
stock restart task → `restart_task_hook`), `0x0800C484` (parser's realtime
dispatch → `rt_hook`, clock-aligned restart and playhead jump), `0x0800C282`
(SysEx `05` recall → `sysex_recall_hook`), `0x0800BC88` (step-on handler's
direction lookup → `dir_map_hook`, v8). Sequencer state used by v6:
`0x200001C8` current step, `0x200001A8` ticks/step, `0x200001AC` gate-off
position, `0x200001CC` step-task position, `0x20000148` current memory (0-based),
`0x2000019C` running, `0x200001B0` sync mode. Source, linker script, `.led`
repacker and host-side tests are in this repo (`src/`, `test/`, `build.sh`).
