# Ideas: what the firmware could do next

Ideas for v9 and later, based on how the sequencer works inside. None of
this is built yet. Questions for you have a **You:** line.

---

## How the sequencer works (the bit that matters)

- **Position follows the clock.** A hardware counter advances 25 ticks per
  MIDI clock, so 600 ticks per quarter note. It wraps at *length × ticks per step*.
  The step task divides the counter by ticks-per-step to get the **time slot**,
  0 to length−1, which is what CC 65 reports.
- **Direction is only a lookup** (`0x0800B5F8`), applied when a step starts:
  - forward: slot;
  - reverse: length − 1 − slot;
  - alternating: forward or reverse, depending on whether a **pass counter**
    (counted up at every wrap) is even or odd;
  - random: a fixed random-number generator, modulo length. It's seeded once,
    so it plays the same "random" sequence after every power-up.
- **Note** = stored note + (transpose − 60), then snapped to the scale, then sent
  with a **fixed velocity of 64**.
- Changing **length or step size** restarts the pattern at step 1 (v5 makes that
  land on a clock). Other settings take effect immediately.

So the clock and the position can't drift apart. What *can* go wrong is the
**phase**: which step lands on the bar.
- A length or step-size change restarts from step 1 wherever we are in the bar.
- Alternating can be on the "wrong" pass.
- Random depends on how many random steps have been played since power-on.

---

## A. Always land back in sync: "phase lock"

*Built in v10 for length and step size changes, with a choice of when they
apply and a bar-sync CC (the "snap"). Alternating and repeatable random are
still ideas.*

One idea covers most of the out-of-sync cases. Work out the pattern's position
from the **song position** (clocks since Start), instead of carrying it forward
from the last change.

- **Length / step-size change:** don't restart at step 1. Jump to where the
  pattern *would be* if it had always had the new length: song ticks modulo the
  new pattern length.
  - Example: length 16 → 12 halfway through bar 3 lands on step 9 of 12, as a
    12-step loop that has been running since Start would.
  - Changes stay in phase with the song whoever makes them: Nexus6, the panel,
    or Control Center.
- **Alternating:** forward or reverse comes from *(song ticks ÷ pattern length)*
  being even or odd, not from a counter. It can't end up on the wrong pass.
- **Random, repeatable:** reseed at the start of each pass from a seed value plus
  the pass number. The same seed gives the same "random" sequence every time, in
  step with the song.
- **"Snap" command:** a CC that realigns to the song position on the next clock.
  Useful after fiddling on the panel, or after a playhead jump you want to undo.
- **Song Position Pointer:** if the host sends SPP + Continue, the pattern would
  pick up at the right step. I haven't checked yet whether the stock firmware
  does anything with SPP.

It would be a mode: off = today's behaviour, on = phase lock.

**You:** should phase lock be on by default when Nexus6 is the clock, or always
switched on by Nexus6?
**You:** for a length change mid-bar, is "where a pattern of that length would be"
what you want, or "restart at step 1 on the next bar/phrase"? Nexus6 can
already do the latter by queueing.

---

## B. Things that work well modulated

All of these go into the direction lookup or the step-on handler. They take
effect on the next step, need no restart, and can't lose sync, so they're
safe to wiggle from an LFO.

### Step window: start and end

*Start and rotation are built in v9 (SHIFT+CHAN+knobs 4 and 5, CC 70–72). End
is still the pattern length.*

- **Start (offset):** play steps *start … start + length − 1*, wrapping round.
  Moving start scrolls a window across the 16 stored steps.
- **End** = start + length − 1. Setting end changes the length, which restarts
  the pattern; with phase lock it stays in phase.
- Modulating **start** alone never restarts anything. It's the smoothest
  "range" control.

**You:** is start + length enough, or do you want start and end as two
separate CCs (end then sets the length)?

### Stride

- Play every *n*th step: step = start + slot × stride, wrapped to the
  length.
- Stride 1 = normal; with 16 steps, stride 3, 5 or 7 plays all 16 in a
  shuffled but fixed order; stride 2 or 4 skips steps.
- Modulatable, with the same safety as above.

### More direction modes

- **Pendulum** without repeating the end steps (1…16…2), **every other step**
  (1 3 5 … 2 4 6 …), **converge** (1 16 2 15 …). All are lookups, so they're
  easy to add.

### Density / chance

- One CC, 0–127: the chance that an "on" step actually plays.
- It uses the repeatable random generator, so a given seed and density always
  drop the same steps. No "rolling dice" between passes, unless the seed is
  modulated.

### Velocity and accent

- Every note is currently sent at velocity 64.
- **Velocity CC:** sets the sequencer's output velocity.
- **Accent:** a CC per step (or a 16-bit mask) for steps that play at a second
  velocity.
- It's a lot more expressive when modulated, and it's very little code.

### Mute without losing the pattern

- A CC that silences the sequencer's notes but keeps it running and reporting.
  Unmute is instant and in phase.

### Not so easy

- **Ratchets / repeats inside a step:** this needs extra note timing in the
  sequencer task. Possible, but it's a bigger job.
- **Per-step gate or velocity stored in the memories:** the memory format
  has no room for it unless we steal bits. The host can keep it instead and
  send it as CCs.

---

## C. What it costs

- v9 moved into the last flash page (the repacker now writes it whole with the
  checksum). About 560 bytes are left there.
  Beyond that there's free flash after the BeatStep's settings area, which
  needs a closer look first.
- RAM is no problem: there's about 12 KB unused.
- Each item can be its own small version, tried on the hardware before the
  next, the same way as v5–v8.

**You:** which of these would you want first? My suggestion: phase lock for
length changes, then start/offset, then density with a seed, then velocity.
