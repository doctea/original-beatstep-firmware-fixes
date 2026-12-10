#include <stdint.h>
#include <string.h>
uint8_t t_fifo[128]; int t_w, t_r; uint32_t t_sx[34], t_cq[131], t_ms[16]; uint16_t t_txcount;
uint8_t txlog[4096]; int txn;
int calls[64][4]; int ncalls;
uint8_t steps_note[16], steps_on[16];
void fw_parser(void){ calls[ncalls][0]=1; ncalls++; }
void fw_sysex_set(uint32_t pp,const uint8_t*d,uint32_t n){ calls[ncalls][0]=2;calls[ncalls][1]=pp;calls[ncalls][2]=d[0];calls[ncalls][3]=d[1];ncalls++;
  if(pp==0x52) steps_note[d[0]]=d[1]; if(pp==0x53) steps_on[d[0]]=d[1]!=0; }
void fw_recall(uint32_t m,uint32_t f){ calls[ncalls][0]=3;calls[ncalls][1]=m;calls[ncalls][2]=f;calls[ncalls][3]=0;ncalls++; }
void fw_tx(const uint8_t*b,uint32_t n){ memcpy(txlog+txn,b,n); txn+=n; t_txcount+=n; }
int fw_step_note(uint32_t s){return steps_note[s];} int fw_step_on(uint32_t s){return steps_on[s];}
int p50[13]={1,0,0x3c,3,2,2,16,0x32,0x50,0,1,2,0x41};
int g50_0(void){return p50[0];} int g50_2(void){return p50[2];} int g50_3(void){return p50[3];} int g50_4(void){return p50[4];}
int g50_5(void){return p50[5];} int g50_6(void){return p50[6];} int g50_7(void){return p50[7];} int g50_8(void){return p50[8];}
int g50_9(void){return p50[9];} int g50_12(void){return p50[12];} uint32_t g50_ab(void){return (p50[10]<<8)|p50[11];}
void reset(void){ t_w=t_r=0; for(int i=0;i<34;i++)t_sx[i]=0xA5A5A5A5; for(int i=0;i<131;i++)t_cq[i]=0x5A5A5A5A; for(int i=0;i<16;i++)t_ms[i]=0x12345678; txn=0; t_txcount=0; ncalls=0; }
int drain(uint8_t*o){int n=0; while(t_r!=t_w){o[n++]=t_fifo[t_r];t_r=(t_r+1)&127;} return n;}
