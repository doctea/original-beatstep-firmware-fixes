/*
 * Replacement for the BeatStep 1.2.0.3 USB-MIDI OUT-packet unpacker
 * (original at 0x0800A640, called from the EP2 OUT callback inside the
 * USB_LP interrupt with r0 = packet copy, r1 = byte count).
 *
 * It turns 4-byte USB-MIDI event packets into a plain MIDI byte stream
 * in the firmware's existing 128-byte RX FIFO, which the main-loop
 * parser (0x0800BF84) drains.
 *
 * Fixes vs. the original:
 *  - every event in the packet is processed (original stopped at the
 *    first SysEx end and discarded the rest, e.g. a following F8 clock)
 *  - correct per-CIN byte counts (original got misaligned after any
 *    single-byte event such as F8, corrupting the rest of the packet)
 *  - CIN 0xA/0xC/0xD no longer cause the whole packet to be dropped
 *  - SysEx is assembled privately and pushed to the FIFO only when
 *    complete, so the parser never sees a partial SysEx (which made it
 *    flush its whole buffer) and realtime bytes are never buried
 *    inside a SysEx
 *  - non-realtime data is only accepted while RESERVE bytes stay free,
 *    so clock bytes can't be crowded out of the FIFO by a SysEx burst
 */
#include <stdint.h>

#ifdef HOST_TEST
extern uint8_t  t_fifo[128];
extern int      t_w, t_r;
extern uint32_t t_state[2 + 32];
#define FIFO_BUF  (t_fifo)
#define W_IDX     (*(volatile int *)&t_w)
#define R_IDX     (*(volatile int *)&t_r)
#define STATE     ((struct sx *)t_state)
#else
#define FIFO_BUF  ((volatile uint8_t *)0x200014D4u)
#define W_IDX     (*(volatile int *)0x20000228u)   /* write index (push) */
#define R_IDX     (*(volatile int *)0x2000022Cu)   /* read index (pop)   */
#define STATE     ((struct sx *)0x20004000u)       /* unused RAM above stack */
#endif

#define FIFO_SZ   128
#define RESERVE   16         /* FIFO bytes kept free for realtime */
#define SX_MAX    120        /* parser buffer is 128 */
#define SX_MAGIC  0x53583031u
#define SX_SKIP   0xFFu      /* discarding an over-long SysEx */

struct sx {
    uint32_t magic;
    uint32_t len;            /* 0 = not in SysEx */
    uint8_t  buf[SX_MAX];
};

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

__attribute__((used, section(".text.unpack")))
void unpack(const uint8_t *p, uint32_t n)
{
    struct sx *s = STATE;
    unsigned i, k;

    if (s->magic != SX_MAGIC) {      /* RAM above the stack isn't zeroed */
        s->magic = SX_MAGIC;
        s->len = 0;
    }
    n &= 0xFF;

    for (i = 0; i + 4 <= n; i += 4) {
        unsigned cin = p[i] & 0x0F;
        unsigned cnt = (0x7AFFE7E0u >> (cin * 2)) & 3;
        uint8_t out[3];
        unsigned o = 0;

        for (k = 0; k < cnt; k++) {
            uint8_t b = p[i + 1 + k];

            if (b >= 0xF8) {                       /* realtime: immediately */
                if (fifo_free() >= 1)
                    put(b);
                continue;
            }
            if (s->len) {                          /* inside a SysEx */
                if (b < 0x80) {
                    if (s->len == SX_SKIP)
                        continue;
                    if (s->len < SX_MAX)
                        s->buf[s->len++] = b;
                    else
                        s->len = SX_SKIP;          /* too long: drop it */
                    continue;
                }
                if (b == 0xF7 && s->len != SX_SKIP && s->len < SX_MAX) {
                    unsigned L = s->len, j;
                    s->buf[L++] = 0xF7;
                    if (fifo_free() >= (int)(L + RESERVE))
                        for (j = 0; j < L; j++)
                            put(s->buf[j]);
                    s->len = 0;
                    continue;
                }
                s->len = 0;                        /* aborted by a status byte */
                if (b == 0xF7)
                    continue;
            }
            if (b == 0xF0) {
                s->buf[0] = 0xF0;
                s->len = 1;
                continue;
            }
            if (b == 0xF7)                         /* stray end */
                continue;
            out[o++] = b;
        }

        if (o && fifo_free() >= (int)(o + RESERVE))
            for (k = 0; k < o; k++)
                put(out[k]);
    }
}
