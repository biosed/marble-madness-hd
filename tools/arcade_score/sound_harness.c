/* Sound-board harness: 6502 + YM2151 register log, no audio. usage: snd ROM CMD SECONDS [settle] */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static uint8_t ram[0x1000],rom[0x8000];
static uint8_t A,X,Y,S=0xfd,P=0x24;static uint16_t PC;static uint64_t cyc;
static uint8_t ymreg[256],ymaddr,ymstat,latch;static int ta,tb,ta_c,tb_c;static int irq_ta,irq_tb;
static double now(void){return cyc/1789773.0;}
static int quiet;
static void ym_write(uint8_t a,uint8_t v){
 if(!quiet)printf("%.5f %02x %02x\n",now(),a,v);
 ymreg[a]=v;
 if(a==0x14){ if(v&0x10)ymstat&=~1; if(v&0x20)ymstat&=~2;
   if(v&1)ta=1; else ta=0; if(v&2)tb=1; else tb=0; irq_ta=(v>>2)&1;irq_tb=(v>>3)&1;}
}
static uint8_t rd(uint16_t a){
 if(a<0x1000)return ram[a];
 if(a>=0x8000)return rom[a-0x8000];
 if(a>=0x4000)return rom[(a-0x4000)&0x7fff];
 if(a==0x1800||a==0x1801)return ymstat;
 if(a==0x1810)return latch;
 if(a==0x1820)return 0x80;
 return 0;
}
static void wr(uint16_t a,uint8_t v){
 if(a<0x1000){ram[a]=v;return;}
 if(a==0x1800){ymaddr=v;return;}
 if(a==0x1801){ym_write(ymaddr,v);return;}
 if(a>=0x1870&&a<=0x187f){ if(!quiet)printf("%.5f P%x %02x\n",now(),a-0x1870,v);return;}
}
#define FN 1
#define FZ 2
static inline void sz(uint8_t v){P=(P&~0x82)|(v&0x80)|(v?0:2);}
static inline void push(uint8_t v){ram[0x100|S]=v;S--;}
static inline uint8_t pop(void){S++;return ram[0x100|S];}
static inline uint8_t f8(void){return rd(PC++);}
static inline uint16_t f16(void){uint16_t l=f8();return l|(f8()<<8);}
static void adc(uint8_t v){unsigned c=P&1;
 if(P&8){unsigned l=(A&15)+(v&15)+c;unsigned h=(A>>4)+(v>>4);if(l>9){l+=6;h++;}unsigned r0=A+v+c;P&=~0xc3;if(!((r0)&0xff))P|=2;if(h&8)P|=0x80;if(~(A^v)&(A^(h<<4))&0x80)P|=0x40;if(h>9){h+=6;P|=1;}A=(h<<4)|(l&15);return;}
 unsigned r=A+v+c;P&=~0xc3;if(r>255)P|=1;if(~(A^v)&(A^r)&0x80)P|=0x40;A=r;sz(A);}
static void sbc(uint8_t v){unsigned c=(P&1)^1;
 if(P&8){int l=(A&15)-(v&15)-c;int h=(A>>4)-(v>>4);if(l<0){l+=10;h--;}unsigned r=A-v-c;P&=~0xc3;if(r<0x100)P|=1;if(!(r&0xff))P|=2;if(r&0x80)P|=0x80;if((A^v)&(A^r)&0x80)P|=0x40;if(h<0)h+=10;A=(h<<4)|(l&15);return;}
 adc(v^0xff);}
static void cmp(uint8_t r,uint8_t v){P=(P&~1)|(r>=v);sz(r-v);}
static void br(int t){int8_t o=f8();if(t){PC+=o;cyc++;}}
static void intr(uint16_t vec,int brk){push(PC>>8);push(PC);push((P&~0x10)|0x20|(brk?0x10:0));P|=4;PC=rd(vec)|(rd(vec+1)<<8);cyc+=7;}
static uint16_t ea(uint8_t mode){uint16_t a,b;switch(mode){
 case 0:return (uint8_t)f8();/*zp*/case 1:return (uint8_t)(f8()+X);case 2:return (uint8_t)(f8()+Y);case 3:return f16();case 4:return f16()+X;case 5:return f16()+Y;
 case 6:a=(uint8_t)(f8()+X);return rd(a)|(rd((a+1)&255)<<8);case 7:a=f8();b=rd(a)|(rd((a+1)&255)<<8);return b+Y;}return 0;}
static uint8_t rmw(int op,uint8_t v){switch(op){case 0:P=(P&~1)|(v>>7);v<<=1;break;case 1:{int c=P&1;P=(P&~1)|(v>>7);v=(v<<1)|c;break;}case 2:P=(P&~1)|(v&1);v>>=1;break;case 3:{int c=P&1;P=(P&~1)|(v&1);v=(v>>1)|(c<<7);break;}case 4:v--;break;case 5:v++;break;}sz(v);return v;}
static void alu(int op,uint8_t v){switch(op){case 0:A|=v;sz(A);break;case 1:A&=v;sz(A);break;case 2:A^=v;sz(A);break;case 3:adc(v);break;case 5:A=v;sz(A);break;case 6:cmp(A,v);break;case 7:sbc(v);break;}}
static const int8_t modeGroup1[8]={6,0,-1,3,7,1,5,4};
static int bad;
static void step(void){uint8_t o=f8();cyc+=3;
 switch(o){
 case 0x00:PC++;intr(0xfffe,1);return;case 0x20:{uint16_t t=f16();uint16_t r=PC-1;push(r>>8);push(r);PC=t;cyc+=3;return;}case 0x60:{uint16_t r=pop();r|=pop()<<8;PC=r+1;cyc+=3;return;}case 0x40:{P=(pop()&~0x10)|0x20;uint16_t r=pop();r|=pop()<<8;PC=r;cyc+=3;return;}
 case 0x4c:PC=f16();return;case 0x6c:{uint16_t a=f16();PC=rd(a)|(rd((a&0xff00)|((a+1)&255))<<8);return;}
 case 0x08:push(P|0x30);return;case 0x28:P=(pop()&~0x10)|0x20;return;case 0x48:push(A);return;case 0x68:A=pop();sz(A);return;
 case 0x18:P&=~1;return;case 0x38:P|=1;return;case 0x58:P&=~4;return;case 0x78:P|=4;return;case 0xb8:P&=~0x40;return;case 0xd8:P&=~8;return;case 0xf8:P|=8;return;
 case 0xaa:X=A;sz(X);return;case 0xa8:Y=A;sz(Y);return;case 0x8a:A=X;sz(A);return;case 0x98:A=Y;sz(A);return;case 0xba:X=S;sz(X);return;case 0x9a:S=X;return;
 case 0xca:X--;sz(X);return;case 0x88:Y--;sz(Y);return;case 0xe8:X++;sz(X);return;case 0xc8:Y++;sz(Y);return;case 0xea:return;
 case 0x0a:A=rmw(0,A);return;case 0x2a:A=rmw(1,A);return;case 0x4a:A=rmw(2,A);return;case 0x6a:A=rmw(3,A);return;
 case 0x10:br(!(P&0x80));return;case 0x30:br(P&0x80);return;case 0x50:br(!(P&0x40));return;case 0x70:br(P&0x40);return;case 0x90:br(!(P&1));return;case 0xb0:br(P&1);return;case 0xd0:br(!(P&2));return;case 0xf0:br(P&2);return;
 case 0x24:case 0x2c:{uint8_t v=rd(ea(o==0x24?0:3));P=(P&~0xc2)|(v&0xc0)|((v&A)?0:2);return;}
 case 0xa2:X=f8();sz(X);return;case 0xa0:Y=f8();sz(Y);return;
 case 0xa6:X=rd(ea(0));sz(X);return;case 0xb6:X=rd(ea(2));sz(X);return;case 0xae:X=rd(ea(3));sz(X);return;case 0xbe:X=rd(ea(5));sz(X);return;
 case 0xa4:Y=rd(ea(0));sz(Y);return;case 0xb4:Y=rd(ea(1));sz(Y);return;case 0xac:Y=rd(ea(3));sz(Y);return;case 0xbc:Y=rd(ea(4));sz(Y);return;
 case 0x86:wr(ea(0),X);return;case 0x96:wr(ea(2),X);return;case 0x8e:wr(ea(3),X);return;case 0x84:wr(ea(0),Y);return;case 0x94:wr(ea(1),Y);return;case 0x8c:wr(ea(3),Y);return;
 case 0xe0:cmp(X,f8());return;case 0xe4:cmp(X,rd(ea(0)));return;case 0xec:cmp(X,rd(ea(3)));return;case 0xc0:cmp(Y,f8());return;case 0xc4:cmp(Y,rd(ea(0)));return;case 0xcc:cmp(Y,rd(ea(3)));return;
 }
 if((o&3)==1){int op=o>>5,mode=(o>>2)&7;
  if(mode==2&&op!=4){alu(op,f8());return;}
  if(mode==2){f8();return;}
  uint16_t a=ea(modeGroup1[mode]);
  if(op==4){wr(a,A);return;}
  alu(op,rd(a));return;}
 if((o&3)==2){int op=o>>5,mode=(o>>2)&7;int m=mode==1?0:mode==3?3:mode==5?1:mode==7?4:-1;if(m>=0&&(op<=3||op==6||op==7)){uint16_t a=ea(m);int r=op<=3?op:(op==6?4:5);uint8_t v=rmw(r,rd(a));wr(a,v);return;}}
 if(!bad){fprintf(stderr,"bad opcode %02x at %04x\n",o,PC-1);bad=1;}
}
int main(int c,char**v){FILE*f=fopen(v[1],"rb");fread(rom,1,0x8000,f);fclose(f);int cmd=strtol(v[2],0,0);double secs=atof(v[3]);double settle=c>4?atof(v[4]):1.0;
 PC=rd(0xfffc)|(rd(0xfffd)<<8);quiet=0;
 uint64_t next_t=0;double ta_t=0,tb_t=0;int sent=0;uint64_t stop=(uint64_t)((settle+secs)*1789773);
 const double ymclk=3579545.0;
 while(cyc<stop&&!bad){
  if(!sent&&now()>=settle){if(cmd>=0){latch=cmd;push(PC>>8);push(PC);push(P&~0x10);P|=4;PC=rd(0xfffa)|(rd(0xfffb)<<8);}sent=1;}
  {static int s2;const char*ev=getenv("CMD2");if(ev&&!s2&&now()>=settle+atof(getenv("T2"))){latch=atoi(ev);push(PC>>8);push(PC);push(P&~0x10);P|=4;PC=rd(0xfffa)|(rd(0xfffb)<<8);s2=1;}}
  /* SEQ="t:cmd,t:cmd,..." sends further commands, in time order, seconds after settle. */
  {static const char*q;static int ready;if(!ready){q=getenv("SEQ");ready=1;}
   if(q&&*q&&now()>=settle+atof(q)){const char*c=strchr(q,':');latch=strtol(c+1,0,0);push(PC>>8);push(PC);push(P&~0x10);P|=4;PC=rd(0xfffa)|(rd(0xfffb)<<8);q=strchr(c,',');q=q?q+1:"";}}
  step();
  double t=now();
  if(ta){int n=(ymreg[0x10]<<2)|(ymreg[0x11]&3);double per=64.0*(1024-n)/ymclk;if(t-ta_t>=per){ta_t=t;ymstat|=1;}}else ta_t=t;
  if(tb){double per=1024.0*(256-ymreg[0x12])/ymclk;if(t-tb_t>=per){tb_t=t;ymstat|=2;}}else tb_t=t;
  if(!(P&4)&&(((ymstat&1)&&irq_ta)||((ymstat&2)&&irq_tb)))intr(0xfffe,0);
 }
 return bad;}
