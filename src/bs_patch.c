/*
 * BeatStep (original) firmware 1.2.0.3 patch, v2
 *
 *  1. Correct USB-MIDI receive unpacking (replaces 0x0800A640), see README.
 *  2. Channel-16 CC / Program Change control layer:
 *       CC 20-35  step 1-16 note          (= SysEx 02 00 52 ss vv)
 *       CC 36-51  step 1-16 on/off        (= SysEx 02 00 53 ss vv, 0 = off)
 *       CC 52-64  sequencer param 0-12    (= SysEx 02 00 50 pp vv, raw value)
 *       CC 117    version query -> replies CC 117 = PATCH_VERSION
 *       CC 118    change notifications: >=64 on (sends full state, then
 *                 deltas), <64 off
 *       CC 119    bulk dump request (any value)
 *       PC 0-15   recall memory 1-16      (= SysEx 05 01..10)
 *     Channel-16 CC/PC are taken out of the normal MIDI stream in the USB
 *     interrupt, queued, and executed from the main loop through the same
 *     internal routines the SysEx handler uses.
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
#define MAGIC_MS  0x4D533033u
#define CQ_N      128
#define CTRL_CH   15                 /* MIDI channel 16 */

struct sx { uint32_t magic; uint32_t len; uint8_t buf[SX_MAX]; };
struct cq { uint32_t magic; uint32_t head; uint32_t tail; uint8_t e[CQ_N][4]; };
#define N_ITEMS   44                 /* 12 seq params + 16 notes + 16 on/off */
#define PATCH_VERSION 5
#define TX_LIMIT  192                /* keep 64 bytes of TX ring for the BeatStep's own output */
struct ms { uint32_t magic; uint32_t dump_phase; uint32_t notify; uint32_t pending_ver;
            uint8_t snap[N_ITEMS]; };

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

/* item i: 0-11 seq params (g50_idx order), 12-27 step notes, 28-43 step on/off */
static unsigned item_cc(unsigned i)
{
    return i < 12 ? 52 + g50_idx[i] : i < 28 ? 20 + (i - 12) : 36 + (i - 28);
}
static unsigned item_val(unsigned i)
{
    if (i < 12)  return g50(g50_idx[i]) & 0x7F;
    if (i < 28)  return fw_step_note(i - 12) & 0x7F;
    return (fw_step_on(i - 28) & 0xFF) ? 0x7F : 0x00;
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
        if (v != ms->snap[i]) {
            if (!send_cc(item_cc(i), v)) return;
            ms->snap[i] = v;
            sent++;
        }
    }
}

static void do_ctrl(uint8_t st, uint8_t a, uint8_t v, struct ms *ms)
{
    uint8_t d[2];
    if ((st & 0xF0) == 0xC0) {                    /* program change */
        if (a < 16) fw_recall(a + 1, 3);
        return;
    }
    if (a >= 20 && a <= 35) {
        d[0] = a - 20; d[1] = v; fw_sysex_set(0x52, d, 2);
        ms->snap[12 + d[0]] = v;
    } else if (a >= 36 && a <= 51) {
        d[0] = a - 36; d[1] = v; fw_sysex_set(0x53, d, 2);
        ms->snap[28 + d[0]] = v ? 0x7F : 0;
    } else if (a >= 52 && a <= 64) {
        unsigned j;
        if (a == 53) return;
        d[0] = a - 52; d[1] = v; fw_sysex_set(0x50, d, 2);
        for (j = 0; j < 12; j++) if (g50_idx[j] == d[0]) ms->snap[j] = v;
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
        ms->dump_phase = 0; ms->notify = 0; ms->pending_ver = 0; ms->magic = MAGIC_MS;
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

void boot_hook(void)
{
    fw_init_last();
    if (fw_sync_get() == 1) {           /* same as the Ext Sync button handler at 0x080028EA */
        fw_sync_set(2);
        fw_led_set(fw_led_for_button(EXT_SYNC_BUTTON_ID), 2, 1);
    }
}
#endif

/* ------------------------------------- clock-aligned pattern restart (v5) */
#ifndef HOST_TEST
#define SYNC_MODE        (*(volatile int8_t  *)0x200001B0u)   /* 1 internal, 2 external */
#define RT_RUNNING       (*(volatile int32_t *)0x200001B8u)   /* host sent Start */
#define RT_COUNT         (*(volatile int32_t *)0x200001BCu)   /* clocks since Start (-1 after FA) */
#define SEQ_RUNNING      (*(volatile int32_t *)0x2000019Cu)
#define RESTART_PENDING  (*(volatile int32_t *)0x2000020Cu)   /* set by step size / length setters */
extern void     fw_realtime(uint32_t b);                     /* 0x08002FF8 */
extern void     fw_restart_task(void);                       /* 0x08009684 */
extern void     fw_transport(uint32_t b);                    /* 0x08002F70: internal FA/FB/FC */
extern void     fw_rt_forward(uint32_t b, uint32_t ports);   /* 0x0800786C */
extern uint32_t fw_ticks_per_step(uint32_t step_size);       /* 0x0800B6F0 */
extern void     fw_set_tps(uint32_t t);                      /* 0x0800343C */
extern void     fw_set_period(uint32_t p);                   /* 0x08003404 */
extern void     fw_set_pos(uint32_t p);                      /* 0x08003420 */

static int ext_clock_running(void)
{
    return SYNC_MODE == 2 && RT_RUNNING && SEQ_RUNNING;
}

/* replaces the parser's call to the realtime handler (0x0800C484) */
void rt_hook(uint32_t b)
{
    if (b == 0xF8 && RESTART_PENDING && ext_clock_running()) {
        uint32_t t;
        RESTART_PENDING = 0;
        fw_rt_forward(0xF8, 2);              /* as the realtime handler does in ext sync */
        RT_COUNT = RT_COUNT + 1;
        /* the stock restart (0x08009684) minus its immediate start ... */
        fw_transport(0xFC);
        t = fw_ticks_per_step((uint32_t)g50_5());
        fw_set_tps(t);
        fw_set_period((uint32_t)g50_6() * t);
        fw_set_pos(0);
        /* ... then started on this clock, like the first clock after a MIDI Start */
        fw_transport(0xFA);
        return;
    }
    fw_realtime(b);
}

/* replaces the main loop's call to the stock restart task (0x0800B7F2) */
void restart_task_hook(void)
{
    if (RESTART_PENDING && ext_clock_running())
        return;                              /* leave it for rt_hook on the next clock */
    fw_restart_task();
}
#endif

/* --------------------------------------------------------- hook stubs */
#ifndef HOST_TEST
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
