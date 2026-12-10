# Changelog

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
