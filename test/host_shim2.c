#include <stdint.h>
#include <string.h>
uint8_t t_fifo[128]; int t_w, t_r; uint32_t t_sx[34], t_cq[131], t_ms[28]; uint16_t t_txcount;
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
void reset(void){ t_w=t_r=0; for(int i=0;i<34;i++)t_sx[i]=0xA5A5A5A5; for(int i=0;i<131;i++)t_cq[i]=0x5A5A5A5A; for(int i=0;i<28;i++)t_ms[i]=0x12345678; txn=0; t_txcount=0; ncalls=0; }
int drain(uint8_t*o){int n=0; while(t_r!=t_w){o[n++]=t_fifo[t_r];t_r=(t_r+1)&127;} return n;}

/* v5/v6 firmware state + calls */
int8_t t_sync=2; int32_t t_rt_running=1, t_rt_count=0, t_seq_running=1, t_restart_pending=0,
       t_step=3, t_tps=150, t_curpos=0, t_gateoff=0x7FFFFFFF, t_period=2400; uint8_t t_mem=0; uint16_t t_tim1cnt=0;
int32_t t_pos_set=-1; int nlog; int log_[64][3];
static void L(int a,int b,int c){ if(nlog<64){log_[nlog][0]=a;log_[nlog][1]=b;log_[nlog][2]=c;nlog++;} }
void fw_realtime(uint32_t b){ L(10,b,0); }
void fw_restart_task(void){ L(11,0,0); }
void fw_transport(uint32_t b){ L(12,b,0); if(b==0xFC) t_seq_running=0; if(b==0xFA){ t_seq_running=1; t_step=-1; } }
void fw_rt_forward(uint32_t b,uint32_t p){ L(13,b,p); }
uint32_t fw_ticks_per_step(uint32_t s){ return 600>>s; }
void fw_set_tps(uint32_t t){ t_tps=t; L(14,t,0); }
void fw_set_period(uint32_t p){ t_period=p; L(15,p,0); }
void fw_set_pos(uint32_t p){ t_pos_set=p; t_tim1cnt=p; L(16,p,0); }
void fw_event(uint32_t t,uint32_t a){ L(17,t,a); }
void fw_panel_recall(uint32_t m0,uint32_t f){ t_mem=m0; calls[ncalls][0]=3;calls[ncalls][1]=m0+1;calls[ncalls][2]=f;calls[ncalls][3]=0;ncalls++; }
int32_t t_dirmode=0, t_len=16;
int32_t fw_dir_map(int32_t slot){ if(t_dirmode==1) return t_len-1-slot; return slot; }
uint8_t t_seq[2+32+16];
uint8_t *fw_seq_ptr(void){ return t_seq; }
int n_ledmsg=0; void fw_led_msg(uint32_t w,uint32_t a){ if(w==0x0E && a==0x7F) n_ledmsg++; }
int n_chanknob=0, last_chanknob=-1; void fw_chan_knob(uint32_t k,int32_t d,uint32_t a){ n_chanknob++; last_chanknob=k; }
