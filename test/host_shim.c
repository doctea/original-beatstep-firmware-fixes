#include <stdint.h>
uint8_t t_fifo[128]; int t_w, t_r; uint32_t t_state[2+32];
void unpack(const uint8_t*, uint32_t);
void reset(void){ t_w=t_r=0; for(int i=0;i<34;i++) t_state[i]=0xA5A5A5A5u; }
int drain(uint8_t *out){ int n=0; while(t_r!=t_w){ out[n++]=t_fifo[t_r]; t_r=(t_r+1)&127;} return n; }
