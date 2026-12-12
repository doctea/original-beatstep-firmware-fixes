/*
 * BeatStep (original) firmware 1.2.0.3 patch, v2
 *
 *  1. Correct USB-MIDI receive unpacking (replaces 0x0800A640), see README.
 *  2. Channel-16 CC / Program Change control layer:
 *       CC 20-35  step 1-16 note          (= SysEx 02 00 52 ss vv)
 *       CC 36-51  step 1-16 on/off        (= SysEx 02 00 53 ss vv, 0 = off)
 *       CC 52-64  sequencer param 0-12    (= SysEx 02 00 50 pp vv, raw value)
 *       CC 65     playhead: jump to step n (0-15). In EXT SYNC while running it
 *                 happens on the next clock, otherwise immediately; ignored
 *                 when stopped. Also reported (see below).
 *       CC 117    version query -> replies CC 117 = PATCH_VERSION
 *       CC 118    change notifications: >=64 on (sends full state, then
 *                 deltas), <64 off
 *       CC 119    bulk dump request (any value)
 *       PC 0-15   recall memory 1-16      (= SysEx 05 01..10)
 *     Channel-16 CC/PC are taken out of the normal MIDI stream in the USB
 *     interrupt, queued, and executed from the main loop through the same
 *     internal routines the SysEx handler uses.
 * 11. (v11) No power-on LED animation: the panel works straight away. Its code
 *     (0x080088F4) and the replaced USB unpacker's (0x0800A644) are reused for
 *     patch code. A bar sync (CC 75) between a Start and its first clock no
 *     longer realigns a clock late.
 * 10. (v10) Step size / length changes in EXT SYNC: change mode (SHIFT+CHAN+
 *     knob 6, CC 73: restart / phase lock / keep step), change timing (knob 7,
 *     CC 74: end of step / beat / bar / end of pattern / 4 bars / 8 bars), bar
 *     sync (CC 75), change pending report (CC 76).
 *  9. (v9) Rotate and window the pattern:
 *       rotate: SHIFT+CHAN+knob 4 (clockwise = right, wraps forever), CC 70
 *               absolute (0..length-1 from home, reported), CC 71 relative
 *               (1-63 right by n, 65-127 left by 128-n). Rotates the stored
 *               steps inside the window; playback position is untouched.
 *               Home resets on memory recall, length change, window move.
 *       window: SHIFT+CHAN+knob 5 (wraps forever), CC 72 absolute (0-15,
 *               reported): playback runs from the start step for the pattern
 *               length, wrapping past step 16. Not stored in memories.
 *  8. (v8) Notifications also report the step that actually sounds (CC 69,
 *     0-15), after direction (reverse / alternating / random) is applied. It is
 *     sent after every playhead report, even if it's the same step again.
 *  7. (v7) The EXT SYNC LED is lit after the power-on LED animation instead of
 *     before it (the animation's final LED wipe was turning it off again).
 *  6. (v6) Notifications also report the playhead (CC 65, step 0-15, while
 *     playing), the loaded memory (CC 66, 1-16), transport (CC 67, 127 playing
 *     / 0 stopped) and sync mode (CC 68, 127 external / 0 internal). Memory
 *     recall by ch16 PC and SysEx 05 now updates the firmware's "current
 *     memory" like a panel recall does.
 *  5. (v5) In EXT SYNC while running, a pattern restart caused by a step-size
 *     or pattern-length change happens exactly on the next MIDI clock, as a
 *     clean start at step 1 (stock firmware restarted one main-loop pass after
 *     that clock, cutting off the new phrase's first note).
 *  4. (v4) Starts up in EXT SYNC mode, exactly as if the Ext Sync button had
 *     been pressed once after power-up (mode 2, internal tempo timer off, LED on).
 *  3. Bulk dump: three SysEx messages in "set" format, so the host can send
 *     them straight back to restore:
 *       F0 00 20 6B 7F 42 02 00 50 (pp vv)x12 F7     sequencer params
 *       F0 00 20 6B 7F 42 02 00 52 (ss nn)x16 F7     step notes
 *       F0 00 20 6B 7F 42 02 00 53 (ss vv)x16 F7     step on/off (0/7F)
 */
#include <stdint.h>

/* ---------------------------------------------------------------- memory */
#ifdef HOST_TEST
extern uint8_t  t_fifo[128];
extern int      t_w, t_r;
extern uint32_t t_sx[2 + 32], t_cq[3 + 128];
#define FIFO_BUF  (t_fifo)
#define W_IDX     (*(volatile int *)&t_w)
#define R_IDX     (*(volatile int *)&t_r)
#define SX        ((struct sx *)t_sx)
#define CQ        ((volatile struct cq *)t_cq)
extern uint16_t t_txcount; extern uint32_t t_ms[16];
#define TX_COUNT  (*(volatile uint16_t *)&t_txcount)
#define MS        ((struct ms *)t_ms)
#else
#define FIFO_BUF  ((volatile uint8_t *)0x200014D4u)   /* firmware RX FIFO */
#define W_IDX     (*(volatile int *)0x20000228u)
#define R_IDX     (*(volatile int *)0x2000022Cu)
#define TX_COUNT  (*(volatile uint16_t *)0x200000F0u)  /* USB TX ring fill */
/* RAM above the firmware's stack top (0x20001DB8) is unused */
#define SX        ((struct sx *)0x20004000u)
#define CQ        ((volatile struct cq *)0x20004100u)
#define MS        ((struct ms *)0x20004400u)
#endif

#define FIFO_SZ   128
#define RESERVE   16
#define SX_MAX    120
#define SX_SKIP   0xFFu
#define MAGIC_SX  0x53583031u
#define MAGIC_CQ  0x43513031u
#define MAGIC_MS  0x4D533131u
#define CQ_N      128
#define CTRL_CH   15                 /* MIDI channel 16 */

struct sx { uint32_t magic; uint32_t len; uint8_t buf[SX_MAX]; };
struct cq { uint32_t magic; uint32_t head; uint32_t tail; uint8_t e[CQ_N][4]; };
/* notification items, in scan order (state first, so it's never starved) */
#define IT_PLAY   0                  /* CC 65 playhead (time position) */
#define IT_SOUND  1                  /* CC 69 sounding step */
#define IT_MEM    2                  /* CC 66 memory 1-16 */
#define IT_RUN    3                  /* CC 67 transport */
#define IT_SYNC   4                  /* CC 68 sync mode */
#define IT_ROT    5                  /* CC 70 rotation from home */
#define IT_WIN    6                  /* CC 72 window start */
#define IT_MODE   7                  /* CC 73 change mode */
#define IT_QUANT  8                  /* CC 74 change quantise */
#define IT_PEND   9                  /* CC 76 change pending */
#define IT_P50    10                 /* 12 seq params */
#define IT_NOTE   22                 /* 16 step notes */
#define IT_ON     38                 /* 16 step on/off */
#define N_ITEMS   54
#define CC_ROT    70
#define CC_ROT_REL 71
#define CC_WIN    72
#define CC_MODE   73
#define CC_QUANT  74
#define CC_BAR    75
/* how a step size / length change is applied (v10) */
#define MODE_RESTART 0               /* step 1 starts on the change (stock, v5) */
#define MODE_PHASE   1               /* where it would be had it always run this way */
#define MODE_KEEP    2               /* the next step starts on the change, at the new rate */
#define MODE_MAX     2
/* when it is applied: at the end of the step, on a beat, bar, pattern end, 4 bars, 8 bars */
#define Q_STEP    0
#define Q_PATTERN 3
#define Q_MAX     5
#define CC_PLAY   65
#define NO_REPORT 0xFFu
#define PATCH_VERSION 11
#define TX_LIMIT  192                /* keep 64 bytes of TX ring for the BeatStep's own output */
struct ms { uint32_t magic; uint32_t dump_phase; uint32_t notify; uint32_t pending_ver;
            int32_t jump_pending; int32_t sound_step;
            int32_t rot; int32_t win_start; int32_t last_len;
            int32_t bar_ref;                 /* clock count of phrase zero (v10) */
            uint8_t mode, quant, armed, resync;
            uint8_t snap[N_ITEMS]; };

/* ------------------------------------------------- firmware sequencer state */
#ifdef HOST_TEST
extern int8_t  t_sync; extern int32_t t_rt_running, t_rt_count, t_seq_running, t_restart_pending,
               t_step, t_tps, t_curpos, t_gateoff, t_period; extern uint8_t t_mem;
extern uint16_t t_tim1cnt;
#define SYNC_MODE        (*(volatile int8_t  *)&t_sync)
#define RT_RUNNING       (*(volatile int32_t *)&t_rt_running)
#define RT_COUNT         (*(volatile int32_t *)&t_rt_count)
#define SEQ_RUNNING      (*(volatile int32_t *)&t_seq_running)
#define RESTART_PENDING  (*(volatile int32_t *)&t_restart_pending)
#define SEQ_STEP         (*(volatile int32_t *)&t_step)
#define SEQ_TPS          (*(volatile int32_t *)&t_tps)
#define SEQ_CURPOS       (*(volatile int32_t *)&t_curpos)
#define SEQ_GATEOFF      (*(volatile int32_t *)&t_gateoff)
#define CUR_MEMORY       (*(volatile uint8_t *)&t_mem)
#define SEQ_PERIOD       (*(volatile int32_t *)&t_period)
#define TIM1_CNT         (*(volatile uint16_t *)&t_tim1cnt)
#else
#define SYNC_MODE        (*(volatile int8_t  *)0x200001B0u)   /* 1 internal, 2 external */
#define RT_RUNNING       (*(volatile int32_t *)0x200001B8u)   /* host sent Start */
#define RT_COUNT         (*(volatile int32_t *)0x200001BCu)   /* clocks since Start (-1 after FA) */
#define SEQ_RUNNING      (*(volatile int32_t *)0x2000019Cu)
#define RESTART_PENDING  (*(volatile int32_t *)0x2000020Cu)   /* set by step size / length setters */
#define SEQ_STEP         (*(volatile int32_t *)0x200001C8u)   /* current step (time slot) */
#define SEQ_TPS          (*(volatile int32_t *)0x200001A8u)   /* ticks per step */
#define SEQ_CURPOS       (*(volatile int32_t *)0x200001CCu)   /* position seen by the step task */
#define SEQ_GATEOFF      (*(volatile int32_t *)0x200001ACu)   /* gate-off position, 0x7FFFFFFF = none */
#define CUR_MEMORY       (*(volatile uint8_t *)0x20000148u)   /* 0-based, set by panel recall/store */
#define SEQ_PERIOD       (*(volatile int32_t *)0x200001A4u)   /* length * ticks per step */
#define TIM1_CNT         (*(volatile uint16_t *)0x40012C24u)  /* sequencer position */
#endif
#define GATE_NONE        0x7FFFFFFF

/* -------------------------------------------------------- firmware calls */
extern void     fw_parser(void);                               /* 0x0800BF84 */
extern void     fw_sysex_set(uint32_t pp, const uint8_t *d, uint32_t n); /* 0x08004348 */
extern void     fw_recall(uint32_t mem, uint32_t flags);       /* 0x08008E50 */
extern void     fw_tx(const uint8_t *buf, uint32_t n);         /* 0x0800BE2C */
extern int      fw_step_note(uint32_t step);                   /* 0x08009570 */
extern int      fw_step_on(uint32_t step);                     /* 0x08009664 */
extern int      g50_0(void), g50_2(void), g50_3(void), g50_4(void), g50_5(void),
                g50_6(void), g50_7(void), g50_8(void), g50_9(void), g50_12(void);
extern uint32_t g50_ab(void);                                  /* idx10 = byte1, idx11 = byte0 */
extern void     fw_realtime(uint32_t b);                     /* 0x08002FF8 */
extern void     fw_restart_task(void);                       /* 0x08009684 */
extern void     fw_transport(uint32_t b);                    /* 0x08002F70: internal FA/FB/FC */
extern void     fw_rt_forward(uint32_t b, uint32_t ports);   /* 0x0800786C */
extern uint32_t fw_ticks_per_step(uint32_t step_size);       /* 0x0800B6F0 */
extern void     fw_set_tps(uint32_t t);                      /* 0x0800343C */
extern void     fw_set_period(uint32_t p);                   /* 0x08003404 */
extern void     fw_set_pos(uint32_t p);                      /* 0x08003420 */
extern void     fw_event(uint32_t type, uint32_t arg);       /* 0x0800B47C: 1 step on, 2 gate off */
extern void     fw_panel_recall(uint32_t mem0, uint32_t flags); /* 0x0800B530: sets current memory */
extern int32_t  fw_dir_map(int32_t slot);                    /* 0x0800B5F8: time slot -> step played */
extern uint8_t *fw_seq_ptr(void);                            /* 0x0800B5DC: sequence (steps at +2+2*s) */
extern void     fw_led_msg(uint32_t what, uint32_t arg);     /* 0x0800923C: (0x0E, 0x7F) redraws step LEDs */
extern void     fw_chan_knob(uint32_t knob, int32_t dir, uint32_t amount); /* 0x08006B2C: SHIFT+CHAN knobs */

/* ------------------------------------------------------------ RX FIFO */
static inline __attribute__((always_inline)) int fifo_free(void)
{
    return (FIFO_SZ - 1) - ((W_IDX - R_IDX) & (FIFO_SZ - 1));
}
static inline __attribute__((always_inline)) void put(uint8_t b)
{
    int w = W_IDX & (FIFO_SZ - 1);
    FIFO_BUF[w] = b;
    W_IDX = (w + 1) & (FIFO_SZ - 1);
}

/* ----------------------------------------- USB OUT unpacker (ISR context) */
void unpack2(const uint8_t *p, uint32_t n)
{
    struct sx *s = SX;
    volatile struct cq *q = CQ;
    unsigned i, k;

    if (s->magic != MAGIC_SX) { s->magic = MAGIC_SX; s->len = 0; }
    if (q->magic != MAGIC_CQ) { q->head = 0; q->tail = 0; q->magic = MAGIC_CQ; }
    n &= 0xFF;

    for (i = 0; i + 4 <= n; i += 4) {
        unsigned cin = p[i] & 0x0F;
        unsigned cnt = (0x7AFFE7E0u >> (cin * 2)) & 3;
        uint8_t out[3];
        unsigned o = 0;

        for (k = 0; k < cnt; k++) {
            uint8_t b = p[i + 1 + k];
            if (b >= 0xF8) { if (fifo_free() >= 1) put(b); continue; }
            if (s->len) {
                if (b < 0x80) {
                    if (s->len == SX_SKIP) continue;
                    if (s->len < SX_MAX) s->buf[s->len++] = b; else s->len = SX_SKIP;
                    continue;
                }
                if (b == 0xF7 && s->len != SX_SKIP && s->len < SX_MAX) {
                    unsigned L = s->len, j;
                    s->buf[L++] = 0xF7;
                    if (fifo_free() >= (int)(L + RESERVE))
                        for (j = 0; j < L; j++) put(s->buf[j]);
                    s->len = 0;
                    continue;
                }
                s->len = 0;
                if (b == 0xF7) continue;
            }
            if (b == 0xF0) { s->buf[0] = 0xF0; s->len = 1; continue; }
            if (b == 0xF7) continue;
            out[o++] = b;
        }
        if (!o) continue;

        /* channel-16 CC / PC -> control queue, never seen by the parser */
        if ((out[0] == (0xB0 | CTRL_CH) && o == 3) || (out[0] == (0xC0 | CTRL_CH) && o == 2)) {
            unsigned h = q->head, nh = (h + 1) & (CQ_N - 1);
            if (nh != q->tail) {
                q->e[h][0] = out[0]; q->e[h][1] = out[1]; q->e[h][2] = (o == 3) ? out[2] : 0;
                q->head = nh;
            }
            continue;
        }
        if (fifo_free() >= (int)(o + RESERVE))
            for (k = 0; k < o; k++) put(out[k]);
    }
}

/* --------------------------------------------------- dump (main loop) */
static const uint8_t g50_idx[12] = { 0, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 };

static int g50(unsigned idx)
{
    switch (idx) {
    case 0:  return g50_0();
    case 2:  return g50_2();
    case 3:  return g50_3();
    case 4:  return g50_4();
    case 5:  return g50_5();
    case 6:  return g50_6();
    case 7:  return g50_7();
    case 8:  return g50_8();
    case 9:  return g50_9();
    case 10: return (g50_ab() >> 8) & 0xFF;
    case 11: return g50_ab() & 0xFF;
    default: return g50_12();
    }
}

/* wrap a SysEx message into USB-MIDI events and queue it if it fits whole */
static int send_sysex(const uint8_t *m, unsigned len)
{
    uint8_t ev[64];
    unsigned i = 0, o = 0;
    unsigned need = ((len + 2) / 3) * 4;
    if (need > sizeof ev || TX_COUNT + need > TX_LIMIT) return 0;
    while (len - i > 3) {
        ev[o++] = 0x04; ev[o++] = m[i]; ev[o++] = m[i + 1]; ev[o++] = m[i + 2]; i += 3;
    }
    {
        unsigned r = len - i;
        ev[o++] = 0x04 + r;
        ev[o++] = m[i];
        ev[o++] = r > 1 ? m[i + 1] : 0;
        ev[o++] = r > 2 ? m[i + 2] : 0;
    }
    fw_tx(ev, o);
    return 1;
}

static int dump_part(unsigned phase)
{
    uint8_t m[42];
    unsigned j, o = 0;
    static const uint8_t hdr[8] = { 0xF0, 0x00, 0x20, 0x6B, 0x7F, 0x42, 0x02, 0x00 };
    for (j = 0; j < 8; j++) m[o++] = hdr[j];
    if (phase == 1) {
        m[o++] = 0x50;
        for (j = 0; j < 12; j++) { m[o++] = g50_idx[j]; m[o++] = g50(g50_idx[j]) & 0x7F; }
    } else {
        m[o++] = phase == 2 ? 0x52 : 0x53;
        for (j = 0; j < 16; j++) {
            m[o++] = j;
            if (phase == 2) m[o++] = fw_step_note(j) & 0x7F;
            else            m[o++] = (fw_step_on(j) & 0xFF) ? 0x7F : 0x00;
        }
    }
    m[o++] = 0xF7;
    return send_sysex(m, o);
}

static int ext_clock_running(void);

/* move the playhead to step n, as if the sequencer had just reached it */
static void do_jump(unsigned n)
{
    int32_t len = g50_6(), pos;
    if (len < 1 || len > 16) return;
    n %= (unsigned)len;
    if (SEQ_GATEOFF != GATE_NONE) {              /* end the sounding note first */
        SEQ_GATEOFF = GATE_NONE;
        fw_event(2, (uint32_t)SEQ_STEP);
    }
    pos = (int32_t)n * SEQ_TPS;
    fw_set_pos((uint32_t)pos);
    SEQ_CURPOS = pos;                            /* no false 'pattern wrapped' */
    SEQ_STEP = (int32_t)n - 1;                   /* step task triggers n (after swing delay if odd) */
}

/* ---------------------------------------------------- rotate / window (v9) */
static int32_t pattern_len(void)
{
    int32_t len = g50_6();
    if (len < 1 || len > 16) return 16;
    return len;
}

/* rotate the stored steps inside the window by n (positive = right) */
static void rotate_window(int32_t n)
{
    struct ms *ms = MS;
    uint8_t tmp[32];
    uint8_t *steps;
    int32_t len = pattern_len(), i, win;

    n %= len;
    if (n < 0) n += len;
    if (len < 2 || n == 0) return;
    steps = fw_seq_ptr() + 2;
    win = ms->win_start & 15;
    for (i = 0; i < len; i++) {
        int32_t src = ((win + i) & 15) * 2;
        tmp[i * 2] = steps[src];
        tmp[i * 2 + 1] = steps[src + 1];
    }
    for (i = 0; i < len; i++) {
        int32_t dst = ((win + ((i + n) % len)) & 15) * 2;
        steps[dst] = tmp[i * 2];
        steps[dst + 1] = tmp[i * 2 + 1];
    }
    ms->rot = (ms->rot + n) % len;
    fw_led_msg(0x0E, 0x7F);
}

static void set_window_start(int32_t start)
{
    MS->win_start = start & 15;
    MS->rot = 0;                                 /* new home */
}

static const uint8_t state_cc[IT_P50] = { 65, 69, 66, 67, 68, 70, 72, 73, 74, 76 };

static unsigned item_cc(unsigned i)
{
    if (i < IT_P50)  return state_cc[i];
    if (i < IT_NOTE) return 52 + g50_idx[i - IT_P50];
    if (i < IT_ON)   return 20 + (i - IT_NOTE);
    return 36 + (i - IT_ON);
}
static unsigned item_val(unsigned i)
{
    switch (i) {
    case IT_PLAY: {
        int32_t st = SEQ_STEP;
        return (SEQ_RUNNING && st >= 0 && st < 16) ? (unsigned)st : NO_REPORT;
    }
    case IT_SOUND: {
        int32_t st = MS->sound_step;
        return (SEQ_RUNNING && st >= 0 && st < 16) ? (unsigned)st : NO_REPORT;
    }
    case IT_MEM:  return CUR_MEMORY < 16 ? CUR_MEMORY + 1u : NO_REPORT;
    case IT_RUN:  return SEQ_RUNNING ? 0x7F : 0x00;
    case IT_SYNC: return SYNC_MODE == 2 ? 0x7F : 0x00;
    case IT_ROT:  return (unsigned)MS->rot & 0x7F;
    case IT_WIN:  return (unsigned)MS->win_start & 0x0F;
    case IT_MODE: return MS->mode;
    case IT_QUANT: return MS->quant;
    case IT_PEND: return (RESTART_PENDING && ext_clock_running()) ? 0x7F : 0x00;
    }
    if (i < IT_NOTE) return g50(g50_idx[i - IT_P50]) & 0x7F;
    if (i < IT_ON)   return fw_step_note(i - IT_NOTE) & 0x7F;
    return (fw_step_on(i - IT_ON) & 0xFF) ? 0x7F : 0x00;
}
static int send_cc(unsigned cc, unsigned v)
{
    uint8_t ev[4];
    if (TX_COUNT + 4 > TX_LIMIT) return 0;
    ev[0] = 0x0B; ev[1] = 0xB0 | CTRL_CH; ev[2] = cc; ev[3] = v;
    fw_tx(ev, 4);
    return 1;
}
static void notify_scan(struct ms *ms)
{
    unsigned i, sent = 0;
    for (i = 0; i < N_ITEMS && sent < 8; i++) {
        unsigned v = item_val(i);
        if (v != NO_REPORT && v != ms->snap[i]) {
            if (!send_cc(item_cc(i), v)) return;
            ms->snap[i] = v;
            sent++;
            if (i == IT_PLAY)                /* re-send the sounding step every step */
                ms->snap[IT_SOUND] = NO_REPORT;
        }
    }
}

static void do_ctrl(uint8_t st, uint8_t a, uint8_t v, struct ms *ms)
{
    uint8_t d[2];
    if ((st & 0xF0) == 0xC0) {                    /* program change */
        if (a < 16) fw_panel_recall(a, 3);       /* = recall(a+1,3) + tracks current memory */
        return;
    }
    if (a == CC_ROT) {                            /* absolute rotation from home */
        rotate_window((int32_t)v - ms->rot);
        ms->snap[IT_ROT] = (uint8_t)ms->rot;
        return;
    }
    if (a == CC_ROT_REL) {                        /* relative: 1-63 right, 65-127 left */
        if (v >= 1 && v <= 63)  rotate_window((int32_t)v);
        if (v >= 65)            rotate_window((int32_t)v - 128);
        return;
    }
    if (a == CC_WIN) {
        set_window_start(v);
        ms->snap[IT_WIN] = (uint8_t)(v & 15);
        return;
    }
    if (a == CC_MODE) {
        if (v <= MODE_MAX) ms->mode = v;
        ms->snap[IT_MODE] = ms->mode;
        return;
    }
    if (a == CC_QUANT) {
        if (v <= Q_MAX) ms->quant = v;
        ms->armed = 0;
        ms->snap[IT_QUANT] = ms->quant;
        return;
    }
    if (a == CC_BAR) {                            /* the next clock is the first beat of a bar */
        ms->bar_ref = RT_COUNT + 1;
        ms->armed = 0;
        /* straight after a Start (no clock yet) the next clock is phrase zero
           anyway, and the sequencer only starts on it: nothing to realign */
        if (ms->mode == MODE_PHASE && RT_COUNT >= 0) ms->resync = 1;
        return;
    }
    if (a == CC_PLAY) {                           /* playhead jump */
        if (!SEQ_RUNNING) return;
        if (ext_clock_running()) ms->jump_pending = v;     /* applied on the next clock */
        else                     do_jump(v);
        return;
    }
    if (a >= 20 && a <= 35) {
        d[0] = a - 20; d[1] = v; fw_sysex_set(0x52, d, 2);
        ms->snap[IT_NOTE + d[0]] = v;
    } else if (a >= 36 && a <= 51) {
        d[0] = a - 36; d[1] = v; fw_sysex_set(0x53, d, 2);
        ms->snap[IT_ON + d[0]] = v ? 0x7F : 0;
    } else if (a >= 52 && a <= 64) {
        unsigned j;
        if (a == 53) return;
        d[0] = a - 52; d[1] = v; fw_sysex_set(0x50, d, 2);
        for (j = 0; j < 12; j++) if (g50_idx[j] == d[0]) ms->snap[IT_P50 + j] = v;
    } else if (a == 117) {
        ms->pending_ver = 1;
    } else if (a == 118) {
        unsigned j;
        ms->notify = v >= 64;
        for (j = 0; j < N_ITEMS; j++) ms->snap[j] = 0xFF;   /* full state on enable */
    } else if (a == 119) {
        ms->dump_phase = 1;
    }
}

static __attribute__((noinline)) void hook_work(void)
{
    struct ms *ms = MS;
    volatile struct cq *q = CQ;

    if (ms->magic != MAGIC_MS) {
        ms->dump_phase = 0; ms->notify = 0; ms->pending_ver = 0; ms->jump_pending = -1;
        ms->sound_step = -1;
        ms->rot = 0; ms->win_start = 0; ms->last_len = -1;
        ms->bar_ref = 0; ms->mode = MODE_PHASE; ms->quant = Q_STEP; ms->armed = 0; ms->resync = 0;
        ms->magic = MAGIC_MS;
    }
    if (!RESTART_PENDING && !ms->resync)
        ms->armed = 0;                           /* nothing queued: start counting afresh */
    if (ms->jump_pending >= 0 && !ext_clock_running())
        ms->jump_pending = -1;                   /* host stopped before the clock came */
    {
        int32_t len = pattern_len();
        if (len != ms->last_len) {               /* length changed: new home */
            ms->last_len = len;
            ms->rot = 0;
        }
    }

    if (q->magic == MAGIC_CQ) {
        unsigned guard = CQ_N;
        while (q->tail != q->head && guard--) {
            unsigned t = q->tail;
            uint8_t st = q->e[t][0], a = q->e[t][1], v = q->e[t][2];
            q->tail = (t + 1) & (CQ_N - 1);
            do_ctrl(st, a, v, ms);
        }
    }
    while (ms->dump_phase >= 1 && ms->dump_phase <= 3 && dump_part(ms->dump_phase))
        ms->dump_phase++;
    if (ms->dump_phase > 3) ms->dump_phase = 0;
    if (ms->pending_ver && send_cc(117, PATCH_VERSION)) ms->pending_ver = 0;
    if (ms->notify) notify_scan(ms);
}

/* replaces the main loop's call to the MIDI parser (0x0800B816); the parser
   is a tail call so hook_work's frame is gone before the parser runs */
void loop_hook(void)
{
    hook_work();
    fw_parser();
}

/* ------------------------------------------------- start in EXT SYNC (v4) */
#ifndef HOST_TEST
extern void fw_init_last(void);                     /* 0x0800B458: last call before the main loop */
extern int  fw_sync_get(void);                      /* 0x08003128: 1 = internal, 2 = external */
extern void fw_sync_set(int mode);                  /* 0x080033D0 */
extern int  fw_led_for_button(uint32_t button);     /* 0x08006C68 */
extern void fw_led_set(int led, int a, int on);     /* 0x08006DD8 */
#define EXT_SYNC_BUTTON_ID (*(volatile uint8_t *)0x20000B58u)   /* button table 0x20000B48 + 0x10 */

extern void fw_leds_clear(int arg);                 /* 0x0800255C: all LEDs off (arg 0) */
/* power-on LED animation (task 0x080088F4, called from the main loop at
   0x0800B7F6): SysTick counts ANIM_COUNT down from about 2.7 s; while it's
   non-zero the panel scan and LED tasks are skipped. At 0 the animation clears
   the LEDs and sets the LED of button 0x5A. v11 skips it: the count is zeroed
   here and the main loop calls boot_led_service() in its place. */
#define ANIM_COUNT       (*(volatile uint16_t *)0x20000002u)
#define BOOT_LED_PENDING (*(volatile uint32_t *)0x20004480u)
#define BOOT_LED_MAGIC   0xE5C1ED07u
#define ANIM_END_BUTTON  0x5A

void boot_hook(void)
{
    fw_init_last();
    ANIM_COUNT = 0;                     /* no animation: panel tasks run from the first pass */
    if (fw_sync_get() == 1)             /* same as the Ext Sync button handler at 0x080028EA */
        fw_sync_set(2);
    BOOT_LED_PENDING = BOOT_LED_MAGIC;
}

/* replaces the main loop's call to the animation task (0x0800B7F6): on the
   first pass, end the way the animation did, then light EXT SYNC (v7) */
void boot_led_service(void)
{
    if (BOOT_LED_PENDING != BOOT_LED_MAGIC) return;
    BOOT_LED_PENDING = 0;
    fw_leds_clear(0);
    fw_led_set(fw_led_for_button(ANIM_END_BUTTON), 0, 1);
    if (fw_sync_get() == 2)             /* EXT SYNC: its LED */
        fw_led_set(fw_led_for_button(EXT_SYNC_BUTTON_ID), 2, 1);
}
#endif

/* ------------------------------------- clock-aligned pattern restart (v5) */
static int ext_clock_running(void)
{
    return SYNC_MODE == 2 && RT_RUNNING && SEQ_RUNNING;
}

/* ------------------------- phase-locked, quantised setting changes (v10) */
static const uint16_t quant_clocks[Q_MAX + 1] = { 0, 24, 96, 0, 384, 768 };

/* clocks from phrase zero (Start, or the last bar sync) to the clock now arriving */
static int32_t phase_clock(struct ms *ms)
{
    int32_t pc = RT_COUNT + 1 - ms->bar_ref;
    if (pc < 0) pc = 0;
    return pc;
}

/* is the clock now arriving the one to apply a queued change on? */
static int change_due(struct ms *ms, int32_t pc, int32_t cps)
{
    if (ms->resync) return 1;
    if (!ms->armed) {
        int32_t next = (int32_t)TIM1_CNT + 25;          /* position after this clock */
        unsigned q = ms->quant;
        if (q == Q_STEP)         ms->armed = next % SEQ_TPS == 0;
        else if (q == Q_PATTERN) ms->armed = next % SEQ_PERIOD == 0;
        else                     ms->armed = pc % quant_clocks[q] == 0;
    }
    if (!ms->armed) return 0;
    return ms->mode != MODE_PHASE || pc % cps == 0;    /* phase lock: on the new rate's grid */
}

static void take_clock(void)
{
    fw_rt_forward(0xF8, 2);              /* as the realtime handler does in ext sync */
    RT_COUNT = RT_COUNT + 1;
}

static void apply_change(struct ms *ms, int32_t pc, int32_t t)
{
    int32_t len = g50_6(), n;
    RESTART_PENDING = 0;
    ms->resync = 0;
    ms->armed = 0;
    take_clock();
    if (ms->mode == MODE_RESTART) {
        /* the stock restart (0x08009684) minus its immediate start ... */
        fw_transport(0xFC);
        fw_set_tps((uint32_t)t);
        fw_set_period((uint32_t)len * (uint32_t)t);
        fw_set_pos(0);
        /* ... then started on this clock, like the first clock after a MIDI Start */
        fw_transport(0xFA);
        return;
    }
    n = SEQ_STEP + 1;                    /* keep step: the next step starts now */
    if (ms->mode == MODE_PHASE) n = pc / (t / 25);
    if (n < 0) n = 0;
    fw_set_tps((uint32_t)t);
    fw_set_period((uint32_t)len * (uint32_t)t);
    do_jump((unsigned)n);
}

/* replaces the parser's call to the realtime handler (0x0800C484) */
void rt_hook(uint32_t b)
{
    struct ms *ms = MS;
    int32_t jump;

    if (ms->magic != MAGIC_MS) {
        fw_realtime(b);
        return;
    }
    if (b == 0xFA) {                     /* Start: its first clock is phrase zero */
        ms->bar_ref = 0;
        ms->armed = 0;
        ms->resync = 0;
    }
    jump = ms->jump_pending;
    if (b == 0xF8 && ext_clock_running()) {
        int applied = 0;
        if (RESTART_PENDING || ms->resync) {
            int32_t pc = phase_clock(ms);
            int32_t t = (int32_t)fw_ticks_per_step((uint32_t)g50_5());
            if (change_due(ms, pc, t / 25)) {
                apply_change(ms, pc, t);
                applied = 1;
            }
        }
        if (jump >= 0) {                     /* playhead jump lands on this clock */
            if (!applied) take_clock();
            ms->jump_pending = -1;
            do_jump((unsigned)jump);
            return;
        }
        if (applied) return;
    }
    fw_realtime(b);
}

/* replaces the step-on handler's call to the direction lookup (0x0800BC88):
   remembers which step is about to sound */
int32_t dir_map_hook(int32_t slot)
{
    struct ms *ms = MS;
    int32_t len = pattern_len(), step;
    /* a queued length change (v10) keeps the old length's timing until it applies:
       play the new length's steps over it, so reverse never goes below step 1 */
    if (slot >= len) slot %= len;
    step = fw_dir_map(slot);
    if (ms->magic != MAGIC_MS) return step;
    if (step >= 0 && step < 16)
        step = (step + ms->win_start) & 15;      /* v9 window */
    ms->sound_step = step;
    return step;
}

/* replaces the SysEx 05 handler's call to recall (0x0800C282) so it tracks the
   current memory like the panel does */
void sysex_recall_hook(uint32_t mem, uint32_t flags)
{
    if (mem >= 1 && mem <= 16) fw_panel_recall(mem - 1, flags);
    else                       fw_recall(mem, flags);
    if (MS->magic == MAGIC_MS) MS->rot = 0;
}

/* replaces the panel recall's call to the recall routine (0x0800B546):
   a recalled memory is the new rotation home (v9) */
void recall_hook(uint32_t mem, uint32_t flags)
{
    fw_recall(mem, flags);
    if (MS->magic == MAGIC_MS) MS->rot = 0;
}

/* replaces the SHIFT+CHAN knob dispatch (0x08005C98): knob 4 rotates,
   knob 5 moves the window start (v9), knob 6 sets the change mode and knob 7
   when a change applies (v10); others go to the firmware */
void chan_knob_hook(uint32_t knob, int32_t dir, uint32_t amount)
{
    struct ms *ms = MS;
    if (ms->magic == MAGIC_MS && knob == 3) {
        rotate_window(dir > 0 ? 1 : -1);
        return;
    }
    if (ms->magic == MAGIC_MS && knob == 4) {
        set_window_start(ms->win_start + (dir > 0 ? 1 : -1));
        return;
    }
    if (ms->magic == MAGIC_MS && (knob == 5 || knob == 6)) {   /* v10: change mode, quantise */
        uint8_t *p = knob == 5 ? &ms->mode : &ms->quant;
        int32_t v = (int32_t)*p + (dir > 0 ? 1 : -1);
        int32_t max = knob == 5 ? MODE_MAX : Q_MAX;
        if (v >= 0 && v <= max) *p = (uint8_t)v;           /* stops at the ends */
        ms->armed = 0;
        return;
    }
    fw_chan_knob(knob, dir, amount);
}

/* replaces the main loop's call to the stock restart task (0x0800B7F2) */
void restart_task_hook(void)
{
    if (RESTART_PENDING && ext_clock_running())
        return;                              /* leave it for rt_hook on the next clock */
    fw_restart_task();
}

/* --------------------------------------------------------- hook stubs */
#ifndef HOST_TEST
__attribute__((naked, section(".hook7"))) void hook_5c98(void)
{
    __asm volatile("bl chan_knob_hook");
}
__attribute__((naked, section(".hook8"))) void hook_b546(void)
{
    __asm volatile("bl recall_hook");
}
__attribute__((naked, section(".hook9"))) void hook_b7f6(void)
{
    __asm volatile("bl boot_led_service");
}
__attribute__((naked, section(".hook6"))) void hook_bc88(void)
{
    __asm volatile("bl dir_map_hook");
}
__attribute__((naked, section(".hook5"))) void hook_c282(void)
{
    __asm volatile("bl sysex_recall_hook");
}
__attribute__((naked, section(".hook3"))) void hook_c484(void)
{
    __asm volatile("bl rt_hook");
}
__attribute__((naked, section(".hook4"))) void hook_b7f2(void)
{
    __asm volatile("bl restart_task_hook");
}
__attribute__((naked, section(".hook2"))) void hook_b7e4(void)
{
    __asm volatile("bl boot_hook");
}
__attribute__((naked, section(".tramp"))) void tramp_a640(void)
{
    __asm volatile("b.w unpack2");
}
__attribute__((naked, section(".hook"))) void hook_b816(void)
{
    __asm volatile("bl loop_hook");
}
#endif
