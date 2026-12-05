#include <ppu-lv2.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <stdint.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <io/pad.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>
#include <math.h>
#include <time.h>

#define CB_SIZE 0x100000

SYS_PROCESS_PARAM(1001, 0x100000);
#define HOST_SIZE (32*1024*1024)
#define NBUF 2
typedef struct { uint32_t *p, off, pitch; uint16_t w,h; int id; } FB;
static gcmContextData *ctx;
static void *host_mem;
static FB fb[NBUF];
static volatile int running=1;
static int selected=2, screen=0, page_selected=0;
static uint32_t pitch;
static int flip_pending=0;
static int quick_menu=0, quick_selected=0, music_enabled=0;
static unsigned int anim_frame=0;

static void callback(uint64_t s,uint64_t p,void*u){(void)p;(void)u;if(s==SYSUTIL_EXIT_GAME)running=0;}
/* Never park the RSX on gcmSetWaitFlip: poll on the PPU with a hard timeout. */
static int wait_flip(void){
 unsigned int tries=0;
 if(!flip_pending)return 1;
 while(gcmGetFlipStatus()!=0){
  if(tries++>=10000)return 0;
  usleep(200);
 }
 flip_pending=0;
 return 1;
}
static int video_init(int *error_code){
 videoState st;
 videoResolution r;
 videoConfiguration cfg,current_cfg;
 int i,have_current_cfg=0;
 if(error_code)*error_code=0;
 host_mem=memalign(1024*1024,HOST_SIZE);
 if(!host_mem){if(error_code)*error_code=1;goto fail;}
 if(rsxInit(&ctx,CB_SIZE,HOST_SIZE,host_mem)!=0||!ctx){if(error_code)*error_code=2;goto fail;}
 if(videoGetState(0,0,&st)!=0){if(error_code)*error_code=3;goto fail;}
 if(videoGetResolution(st.displayMode.resolution,&r)!=0){if(error_code)*error_code=4;goto fail;}
 /* Preserve the XMB's active pitch when possible. On 1080p the console may
    use an 8192-byte stride, not width*4 (7680); changing it can blank HDMI. */
 if(videoGetConfiguration(0,&current_cfg,NULL)==0)have_current_cfg=1;
 memset(&cfg,0,sizeof(cfg));
 if(have_current_cfg && current_cfg.resolution==st.displayMode.resolution &&
    current_cfg.format==VIDEO_BUFFER_FORMAT_XRGB && current_cfg.pitch>=r.width*4){
  cfg=current_cfg;
 }else{
  cfg.resolution=st.displayMode.resolution;
  cfg.format=VIDEO_BUFFER_FORMAT_XRGB;
  cfg.pitch=(r.width*4+63)&~63u;
  cfg.aspect=st.displayMode.aspect;
 }
 pitch=cfg.pitch;
 if(videoConfigure(0,&cfg,NULL,0)!=0){if(error_code)*error_code=5;goto fail;}
 if(videoGetState(0,0,&st)!=0){if(error_code)*error_code=6;goto fail;}
 gcmSetFlipMode(GCM_FLIP_VSYNC);
 for(i=0;i<NBUF;i++){
  fb[i].w=r.width;fb[i].h=r.height;fb[i].id=i;fb[i].pitch=pitch;
  fb[i].p=(uint32_t*)rsxMemalign(64,pitch*r.height);
  if(!fb[i].p){if(error_code)*error_code=7+i;goto fail;}
  memset(fb[i].p,0,pitch*r.height);
  if(rsxAddressToOffset(fb[i].p,&fb[i].off)!=0){if(error_code)*error_code=9+i;goto fail;}
  if(gcmSetDisplayBuffer(i,fb[i].off,pitch,r.width,r.height)!=0){if(error_code)*error_code=11+i;goto fail;}
 }
 gcmResetFlipStatus();
 return 0;
fail:
 for(i=0;i<NBUF;i++){if(fb[i].p){rsxFree(fb[i].p);fb[i].p=NULL;}}
 if(ctx){rsxFinish(ctx,0);ctx=NULL;}
 if(host_mem){free(host_mem);host_mem=NULL;}
 return -1;
}
static int present(int id){
 if(!wait_flip())return 0;
 gcmResetFlipStatus();
 if(gcmSetFlip(ctx,id)!=0)return 0;
 rsxFlushBuffer(ctx);
 flip_pending=1;
 return 1;
}
static uint32_t blend_color(uint32_t dst,uint32_t src){
 unsigned int a=(src>>24)&255u;
 if(a==0u)return src;
 if(a==255u)return src&0x00FFFFFFu;
 {
  unsigned int ia=255u-a;
  unsigned int sr=(src>>16)&255u,sg=(src>>8)&255u,sb=src&255u;
  unsigned int dr=(dst>>16)&255u,dg=(dst>>8)&255u,db=dst&255u;
  unsigned int r=(sr*a+dr*ia+127u)/255u;
  unsigned int g=(sg*a+dg*ia+127u)/255u;
  unsigned int b=(sb*a+db*ia+127u)/255u;
  return (r<<16)|(g<<8)|b;
 }
}
static void box(FB*b,int x,int y,int w,int h,uint32_t c){
 int yy,xx;if(x<0){w+=x;x=0;}if(y<0){h+=y;y=0;}if(x+w>b->w)w=b->w-x;if(y+h>b->h)h=b->h-y;if(w<=0||h<=0)return;
 for(yy=y;yy<y+h;yy++){uint32_t*q=b->p+yy*(b->pitch/4)+x;for(xx=0;xx<w;xx++)q[xx]=blend_color(q[xx],c);}
}

static void round_box(FB*b,int x,int y,int w,int h,int radius,uint32_t c){
 int yy,xx;
 if(w<=0||h<=0)return;
 if(radius<0)radius=0;
 if(radius>w/2)radius=w/2;
 if(radius>h/2)radius=h/2;
 for(yy=0;yy<h;yy++){
  int inset=0,dy=0;
  if(yy<radius)dy=radius-yy;
  else if(yy>=h-radius)dy=yy-(h-radius-1);
  if(dy>0){int q=radius*radius-dy*dy;if(q<0)q=0;inset=radius-(int)sqrtf((float)q);}
  for(xx=x+inset;xx<x+w-inset;xx++){
   int px=xx,py=y+yy;
   if(px>=0&&px<b->w&&py>=0&&py<b->h){uint32_t*q=&b->p[py*(b->pitch/4)+px];*q=blend_color(*q,c);}
  }
 }
}
static void round_frame(FB*b,int x,int y,int w,int h,int radius,int thick,uint32_t c){
 round_box(b,x,y,w,h,radius,c);
 round_box(b,x+thick,y+thick,w-2*thick,h-2*thick,radius>thick?radius-thick:0,0x000A1A3A);
}

/* 5x7 glyphs: A-Z then 0-9. */
static const uint8_t glyph[36][5]={
{126,17,17,17,126},{127,73,73,73,54},{62,65,65,65,34},{127,65,65,34,28},{127,73,73,73,65},{127,9,9,9,1},{62,65,73,73,122},{127,8,8,8,127},{0,65,127,65,0},{32,64,65,63,1},{127,8,20,34,65},{127,64,64,64,64},{127,2,12,2,127},{127,4,8,16,127},{62,65,65,65,62},{127,9,9,9,6},{62,65,81,33,94},{127,9,25,41,70},{70,73,73,73,49},{1,1,127,1,1},{63,64,64,64,63},{31,32,64,32,31},{63,64,56,64,63},{99,20,8,20,99},{7,8,112,8,7},{97,81,73,69,67},
{62,81,73,69,62},{0,66,127,64,0},{66,97,81,73,70},{33,65,69,75,49},{24,20,18,127,16},{39,69,69,69,57},{60,74,73,73,48},{1,113,9,5,3},{54,73,73,73,54},{6,73,73,41,30}};
static int gi(char c){if(c>='A'&&c<='Z')return c-'A';if(c>='0'&&c<='9')return 26+c-'0';return -1;}
static void label(FB*b,int x,int y,const char*s,int z,uint32_t col){while(*s){int n=gi(*s++),a,r;if(n<0){x+=4*z;continue;}for(a=0;a<5;a++)for(r=0;r<7;r++)if(glyph[n][a]&(1<<r))box(b,x+a*z,y+r*z,z,z,col);x+=6*z;}}
static void draw_line(FB*b,int x0,int y0,int x1,int y1,int thick,uint32_t color){
 int dx=abs(x1-x0),sx=x0<x1?1:-1,dy=-abs(y1-y0),sy=y0<y1?1:-1,err=dx+dy;
 for(;;){
  box(b,x0-thick/2,y0-thick/2,thick,thick,color);
  if(x0==x1&&y0==y1)break;
  {int e2=2*err;if(e2>=dy){err+=dy;x0+=sx;}if(e2<=dx){err+=dx;y0+=sy;}}
 }
}
static int wave_y(int x,int base,int amp,int period,int phase){
 int p=(x+phase)%period,t;
 if(p<0)p+=period;
 t=(p<period/2)?p*2:(period-p)*2;
 return base+(t*amp)/period-amp/2;
}
static void draw_wave(FB*b,int base,int amp,int period,int phase,int thick,uint32_t color){
 int x,px=0,py=wave_y(0,base,amp,period,phase);
 for(x=4;x<=b->w;x+=4){
  int yy=wave_y(x,base,amp,period,phase);
  draw_line(b,px,py,x,yy,thick,color);
  px=x;py=yy;
 }
}
static void filled_triangle(FB*b,int x1,int y1,int x2,int y2,int x3,int y3,uint32_t color);
static void circle_outline(FB*b,int cx,int cy,int r,int thick,uint32_t color);
static void draw_ps3_ribbon(FB*b,int base,int amp,float freq,float phase,int thick,uint32_t color){
 int x,px=0,py=base+(int)(sinf(phase)*amp);
 for(x=3;x<=b->w;x+=3){
  float a=(float)x*freq+phase;
  int yy=base+(int)(sinf(a)*amp)+(int)(sinf(a*0.47f+1.2f)*amp/3);
  draw_line(b,px,py,x,yy,thick,color);
  px=x;py=yy;
 }
}
static void background(FB*b){
 int y,x; unsigned int frame=++anim_frame;
 /* One continuous midnight-blue gradient: no horizontal split or hard color bands. */
 for(y=0;y<b->h;y++){
  unsigned int t=(unsigned int)y*255u/(unsigned int)(b->h?b->h:1);
  unsigned int r=(5u*(255u-t)+1u*t)/255u;
  unsigned int g=(22u*(255u-t)+7u*t)/255u;
  unsigned int bl=(57u*(255u-t)+24u*t)/255u;
  uint32_t col=(r<<16)|(g<<8)|bl;
  box(b,0,y,b->w,1,col);
 }
 /* Slow, layered PS3-inspired flowing ribbons across the entire screen. */
 {
  float phase=(float)frame*0.018f;
  draw_ps3_ribbon(b,b->h*62/100,b->h*13/100,0.0060f,phase,30,0x00102E67);
  draw_ps3_ribbon(b,b->h*62/100,b->h*13/100,0.0060f,phase+0.12f,14,0x00205BA8);
  draw_ps3_ribbon(b,b->h*62/100,b->h*13/100,0.0060f,phase+0.22f,4,0x0064BFFF);
  draw_ps3_ribbon(b,b->h*72/100,b->h*9/100,0.0044f,-phase*0.72f,20,0x00104487);
  draw_ps3_ribbon(b,b->h*72/100,b->h*9/100,0.0044f,-phase*0.72f+0.18f,5,0x003D9CEB);
  draw_ps3_ribbon(b,b->h*48/100,b->h*7/100,0.0034f,phase*0.55f,3,0x002B78C5);
 }
 /* Subtle moving light points, kept away from text and cards where possible. */
 for(x=0;x<18;x++){
  int px=(x*137+(int)(frame*(1u+(unsigned int)(x%3))))%(b->w?b->w:1);
  int py=(x*83+(int)(frame/3u*(1u+(unsigned int)(x%2))))%(b->h?b->h:1);
  box(b,px,py,2,2,0x00528FC8);
 }
 /* Fine horizon glow above the bottom control bar. */
 box(b,0,b->h*87/100,b->w,2,0x003B8FE0);
}
static void header(FB*b,const char*name){
 int left=b->w/12,top=b->h/9;
 label(b,left,top,name,3,0x00F4F6FF);
 box(b,left,top+34,b->w-left*2,2,0x0030405A);
 label(b,left,b->h-58,"CIRCLE BACK",1,0x0096A0B5);
}
static void filled_circle(FB*b,int cx,int cy,int r,uint32_t color){
 int yy,dx;
 for(yy=-r;yy<=r;yy++){dx=(int)sqrtf((float)(r*r-yy*yy));box(b,cx-dx,cy+yy,dx*2+1,1,color);}
}
static void circle_outline(FB*b,int cx,int cy,int r,int thick,uint32_t color){
 int x,y;
 for(y=-r;y<=r;y++)for(x=-r;x<=r;x++){
  int d=x*x+y*y,outer=r*r,inner=(r-thick)*(r-thick);
  if(d<=outer&&d>=inner)box(b,cx+x,cy+y,1,1,color);
 }
}
static void filled_triangle(FB*b,int x1,int y1,int x2,int y2,int x3,int y3,uint32_t color){
 int minx=x1,miny=y1,maxx=x1,maxy=y1,x,y;
 int area=(x2-x1)*(y3-y1)-(y2-y1)*(x3-x1);
 if(x2<minx)minx=x2;if(x3<minx)minx=x3;
 if(y2<miny)miny=y2;if(y3<miny)miny=y3;
 if(x2>maxx)maxx=x2;if(x3>maxx)maxx=x3;
 if(y2>maxy)maxy=y2;if(y3>maxy)maxy=y3;
 if(!area)return;
 for(y=miny;y<=maxy;y++)for(x=minx;x<=maxx;x++){
  int a=(x2-x1)*(y-y1)-(y2-y1)*(x-x1);
  int c=(x3-x2)*(y-y2)-(y3-y2)*(x-x2);
  int d=(x1-x3)*(y-y3)-(y1-y3)*(x-x3);
  if((area>0&&a>=0&&c>=0&&d>=0)||(area<0&&a<=0&&c<=0&&d<=0))box(b,x,y,1,1,color);
 }
}
static void tile_art(FB*b,int x,int y,int size,int kind,int active){
 int cx=x+size/2,cy=y+size/2,t=size/34,r=size/3,k;
 uint32_t white=active?0x00FFFFFF:0x00E6F1FF;
 uint32_t blue=0x004AAEFF,cyan=0x0069D7FF,navy=0x00101E3A;
 if(t<2)t=2;
 if(kind==0){
  /* Detailed DualShock silhouette with shoulder grips, D-pad, sticks and four face buttons. */
  int bodyw=r*2,bodyh=r*5/4;
  filled_triangle(b,cx-bodyw/2,cy-r/3,cx-bodyw/3,cy+r/2,cx-r*5/4,cy+r,0x00DCEBFA);
  filled_triangle(b,cx+bodyw/2,cy-r/3,cx+bodyw/3,cy+r/2,cx+r*5/4,cy+r,0x00DCEBFA);
  draw_line(b,cx-r,cy-r/3,cx-r/2,cy-r/2,t*5,white);
  draw_line(b,cx-r/2,cy-r/2,cx+r/2,cy-r/2,t*5,white);
  draw_line(b,cx+r/2,cy-r/2,cx+r,cy-r/3,t*5,white);
  draw_line(b,cx-r,cy-r/3,cx-r*5/4,cy+r/2,t*5,white);
  draw_line(b,cx-r*5/4,cy+r/2,cx-r,cy+r,t*5,white);
  draw_line(b,cx-r,cy+r,cx-r/2,cy+r/2,t*5,white);
  draw_line(b,cx+r,cy-r/3,cx+r*5/4,cy+r/2,t*5,white);
  draw_line(b,cx+r*5/4,cy+r/2,cx+r,cy+r,t*5,white);
  draw_line(b,cx+r,cy+r,cx+r/2,cy+r/2,t*5,white);
  /* D-pad */
  round_box(b,cx-r*3/4-t,cy-t*3,t*2,t*8,t,navy);
  round_box(b,cx-r*3/4-t*4,cy-t,t*8,t*2,t,navy);
  /* twin analogue sticks */
  filled_circle(b,cx-r/4,cy+r/3,t*3,0x00344C70);
  circle_outline(b,cx-r/4,cy+r/3,t*3,t,cyan);
  filled_circle(b,cx+r/4,cy+r/3,t*3,0x00344C70);
  circle_outline(b,cx+r/4,cy+r/3,t*3,t,cyan);
  /* PlayStation face buttons */
  filled_triangle(b,cx+r/2,cy-r/3-t,cx+r/2-t*2,cy-r/3+t*2,cx+r/2+t*2,cy-r/3+t*2,0x003BCB83);
  circle_outline(b,cx+r*3/4,cy+t*2,t*3/2,t,0x00F05C78);
  draw_line(b,cx+r/2-t*2,cy+r/4-t*2,cx+r/2+t*2,cy+r/4+t*2,t,0x004B9EFF);
  draw_line(b,cx+r/2+t*2,cy+r/4-t*2,cx+r/2-t*2,cy+r/4+t*2,t,0x004B9EFF);
  round_frame(b,cx+r/4-t*2,cy-r/2-t*2,t*4,t*4,t,t,0x00D78BCB);
  /* shoulder buttons */
  draw_line(b,cx-r*3/4,cy-r/2,cx-r/2,cy-r*3/4,t*3,cyan);
  draw_line(b,cx+r*3/4,cy-r/2,cx+r/2,cy-r*3/4,t*3,cyan);
 }else if(kind==1){
  /* Library/media: stacked cases, film perforations and a bright play symbol. */
  round_box(b,cx-r*3/4,cy-r*2/3,r*3/2,r*4/3,t*2,0x00315F9B);
  round_frame(b,cx-r*3/4,cy-r*2/3,r*3/2,r*4/3,t*2,t,0x0084CFFF);
  for(k=0;k<5;k++){
   int yy=cy-r*2/3+t*3+k*(r*4/3-t*6)/4;
   box(b,cx-r*3/4+t*2,yy,t*2,t*2,white);
   box(b,cx+r*3/4-t*4,yy,t*2,t*2,white);
  }
  filled_triangle(b,cx-r/5,cy-r/3,cx+r/2,cy,cx-r/5,cy+r/3,0x005DE0FF);
  draw_line(b,cx-r*3/4,cy+r*3/4+t*4,cx+r*3/4,cy+r*3/4+t*4,t*2,0x00A8C8FF);
  draw_line(b,cx-r*2/3,cy+r*3/4+t*8,cx+r*2/3,cy+r*3/4+t*8,t*2,0x006E9DDF);
 }else if(kind==2){
  /* Two distinct user portraits with shoulders and collar details. */
  filled_circle(b,cx-r/3,cy-r/3,r/4,0x00FFC66D);
  filled_circle(b,cx+r/3,cy-r/3,r/4,0x0079C9FF);
  round_box(b,cx-r*3/4,cy+r/8,r*3/4,r/2,r/4,0x00EBAE56);
  round_box(b,cx,cy+r/8,r*3/4,r/2,r/4,0x004B9DE8);
  draw_line(b,cx-r/2,cy+r/4,cx-r/4,cy+r/2,t*2,white);
  draw_line(b,cx+r/2,cy+r/4,cx+r/4,cy+r/2,t*2,white);
  draw_line(b,cx-r/3,cy-r/3,cx-r/3,cy-r/3+t,t,0x00FFFFFF);
  draw_line(b,cx+r/3,cy-r/3,cx+r/3,cy-r/3+t,t,0x00FFFFFF);
 }else if(kind==3){
  /* Mechanical settings gear with eight teeth, inner ring and center hub. */
  for(k=0;k<8;k++){
   int dx=0,dy=0;
   if(k==0)dy=-1;else if(k==1){dx=1;dy=-1;}else if(k==2)dx=1;
   else if(k==3){dx=1;dy=1;}else if(k==4)dy=1;
   else if(k==5){dx=-1;dy=1;}else if(k==6)dx=-1;else{dx=-1;dy=-1;}
   if(dx==0)round_box(b,cx-t*2,cy+dy*r*3/4-t*3,t*4,t*6,t,0x0067B7FF);
   else if(dy==0)round_box(b,cx+dx*r*3/4-t*3,cy-t*2,t*6,t*4,t,0x0067B7FF);
   else draw_line(b,cx+dx*r/2,cy+dy*r/2,cx+dx*r*3/4,cy+dy*r*3/4,t*4,0x0067B7FF);
  }
  filled_circle(b,cx,cy,r*3/5,0x003B6DAD);
  circle_outline(b,cx,cy,r*3/5,t*2,0x0094D8FF);
  filled_circle(b,cx,cy,r/3,navy);
  circle_outline(b,cx,cy,r/3,t*2,0x00DDF5FF);
 }else if(kind==4){
  /* PlayStation Store: dimensional shopping bag with arched handle and PS mark. */
  round_box(b,cx-r*3/4,cy-r/3,r*3/2,r*5/4,t*3,0x00117BD1);
  round_box(b,cx-r*2/3,cy-r/4,r*4/3,r*7/6,t*2,0x0024A8F2);
  draw_line(b,cx-r/3,cy-r/3,cx-r/4,cy-r*5/6,t*3,white);
  draw_line(b,cx-r/4,cy-r*5/6,cx+r/4,cy-r*5/6,t*3,white);
  draw_line(b,cx+r/4,cy-r*5/6,cx+r/3,cy-r/3,t*3,white);
  /* recognizable PS monogram */
  draw_line(b,cx-r/5,cy-r/5,cx-r/5,cy+r/2,t*3,white);
  draw_line(b,cx-r/5,cy-r/5,cx+r/4,cy-r/10,t*3,white);
  draw_line(b,cx+r/4,cy-r/10,cx+r/4,cy+r/8,t*3,white);
  draw_line(b,cx+r/4,cy+r/8,cx-r/5,cy+r/5,t*3,white);
  draw_line(b,cx-r/5,cy+r/3,cx+r/3,cy+r/4,t*2,0x00A9E8FF);
  draw_line(b,cx+r/3,cy+r/4,cx+r/2,cy+r/3,t*2,0x00A9E8FF);
 }else{
  /* PlayStation emblem for branding. */
  draw_line(b,cx-r/3,cy-r*3/4,cx-r/3,cy+r*3/4,t*4,white);
  draw_line(b,cx-r/3,cy-r*3/4,cx+r/4,cy-r/2,t*4,white);
  draw_line(b,cx+r/4,cy-r/2,cx+r/4,cy+r/12,t*4,white);
  draw_line(b,cx+r/4,cy+r/12,cx-r/3,cy+r/4,t*4,white);
  draw_line(b,cx-r/3,cy+r/2,cx+r/3,cy+r/3,t*3,0x006AB8FF);
  draw_line(b,cx+r/3,cy+r/3,cx+r/2,cy+r/2,t*3,0x006AB8FF);
  draw_line(b,cx+r/2,cy+r/2,cx+r/4,cy+r*2/3,t*3,0x006AB8FF);
 }
}
/* Audio intentionally disabled: silent launcher, no startup music or button tones. */
static int audio_init(void){return 0;}
static void play_nav_tone(int confirm){(void)confirm;}
static void audio_pump(void){}
static void audio_shutdown(void){}

static void quick_menu_draw(FB*b){
 int x=b->w*36/100,y=b->h*35/100,w=b->w*28/100,h=b->h*30/100;
 box(b,x,y,w,h,0x00101D3B); box(b,x,y,w,4,0x0048A8FF);
 box(b,x,y+h-3,w,3,0x002C6BC0);
 label(b,x+24,y+22,"QUICK MENU",2,0x00FFFFFF);
 box(b,x+18,y+58,w-36,1,0x003A5A8A);
 box(b,x+14,y+72,w-28,42,quick_selected==0?0x00264D91:0x00131E35);
 label(b,x+28,y+86,music_enabled?"MUSIC ON":"MUSIC OFF",2,0x00EAF4FF);
 box(b,x+14,y+124,w-28,42,quick_selected==1?0x00264D91:0x00131E35);
 label(b,x+28,y+138,"RESUME",2,0x00EAF4FF);
 label(b,x+22,y+h-22,"UP DOWN  CROSS SELECT",1,0x009CB4D8);
}

static void wifi_mark(FB*b,int cx,int cy,int s,uint32_t color){
 int a,px=0,py=0,first=1;
 for(a=210;a<=330;a+=5){
  float rad=(float)a*3.14159265f/180.0f;
  int x=cx+(int)(cosf(rad)*s),y=cy+(int)(sinf(rad)*s);
  if(!first)draw_line(b,px,py,x,y,2,color);
  px=x;py=y;first=0;
 }
 first=1;
 for(a=220;a<=320;a+=5){
  float rad=(float)a*3.14159265f/180.0f;
  int x=cx+(int)(cosf(rad)*s*2/3),y=cy+(int)(sinf(rad)*s*2/3);
  if(!first)draw_line(b,px,py,x,y,2,color);
  px=x;py=y;first=0;
 }
 first=1;
 for(a=235;a<=305;a+=5){
  float rad=(float)a*3.14159265f/180.0f;
  int x=cx+(int)(cosf(rad)*s/3),y=cy+(int)(sinf(rad)*s/3);
  if(!first)draw_line(b,px,py,x,y,2,color);
  px=x;py=y;first=0;
 }
 filled_circle(b,cx,cy+2,3,color);
}
static void dashboard(FB*b){
 int w=b->w,h=b->h,i,j,scale=h/1080;
 if(scale<1)scale=1;
 int header_x=w*46/1920,header_y=h*26/1080;
 int navw=w*1000/1920,navh=h*52/1080,navx=(w-navw)/2,navy=h*105/1080;
 int cardw=w*192/1920,cardh=h*400/1080,selw=w*238/1920,selh=h*440/1080;
 int gap=w*22/1920,total=cardw*4+selw+gap*4,startx=(w-total)/2;
 int card_y=h*52/100;
 const char*nav[5]={"USERS","STORE","GAMES","LIBRARY","SETTINGS"};
 const char*names[5]={"SETTINGS","LIBRARY","GAMES","STORE","USERS"};
 const char*subs[5]={"CONFIGURE SYSTEM","GAMES AND APPS","PLAY YOUR GAMES","PLAYSTATION STORE","CHOOSE PROFILE"};
 const int art_kind[5]={3,1,0,4,2};
 char clockbuf[40]="12:00  SAT 05 DEC";
 time_t now=time(NULL);struct tm *tmv=localtime(&now);
 background(b);
 if(tmv)strftime(clockbuf,sizeof(clockbuf),"%H:%M  %a %d %b",tmv);
 /* Brand block: top-left, aligned with the supplied HTML header. */
 tile_art(b,header_x,header_y,42*scale,4,1);
 label(b,header_x+56*scale,header_y+1*scale,"PS5 LAUNCHER",3*scale,0x00FFFFFF);
 label(b,header_x+56*scale,header_y+31*scale,"FOR PS3",2*scale,0x00D8E9FF);
 /* Clock, divider and wireless indicator on the top-right. */
 label(b,w-header_x-260*scale,header_y+8*scale,clockbuf,2*scale,0x00EAF4FF);
 box(b,w-header_x-74*scale,header_y-2*scale,1*scale,44*scale,0x557A9BC0);
 wifi_mark(b,w-header_x-32*scale,header_y+19*scale,17*scale,0x006CCBFF);
 /* Header separator. */
 box(b,0,h*91/1080,w,1,0x263A5A7A);
 /* Centered pill navigation, with the selected tab illuminated. */
 round_box(b,navx,navy,navw,navh,14*scale+2,0xB0081630);
 box(b,navx+18*scale,navy,navw-36*scale,1*scale,0x004C8FD8);
 for(i=0;i<5;i++){
  int nw=navw/5,nx=navx+i*nw;
  if(i==selected){
   round_box(b,nx+3*scale,navy+3*scale,nw-6*scale,navh-6*scale,10*scale+2,0xD00E56B9);
   box(b,nx+10*scale,navy+3*scale,nw-20*scale,2*scale,0x006AB8FF);
  }
  label(b,nx+nw/2-(int)strlen(nav[i])*4*scale,navy+navh/2-4*scale,nav[i],1*scale,i==selected?0x00FFFFFF:0x00DCEBFF);
 }
 /* Five centered cards. The focused card grows and rises, as in the HTML. */
 for(j=0;j<5;j++){
  i=4-j;
  {
   int cw=(i==selected)?selw:cardw,ch=(i==selected)?selh:cardh;
   int x=startx,k;
   for(k=0;k<j;k++)x+=(k==4-selected?selw:cardw)+gap;
   {
    int y=card_y+(i==selected?-4*scale:0),rad=h*22/1080;
    if(rad<12*scale)rad=12*scale;
    if(i==selected){
     /* Soft blue halo, outer rim and top highlight around the focused vertical card. */
     round_box(b,x-9*scale,y-9*scale,cw+18*scale,ch+18*scale,rad+10*scale,0x203A9FFF);
     round_box(b,x-5*scale,y-5*scale,cw+10*scale,ch+10*scale,rad+7*scale,0x503A9FFF);
     round_box(b,x-2*scale,y-2*scale,cw+4*scale,ch+4*scale,rad+4*scale,0x9048AFFF);
    }else{
     round_box(b,x+3*scale,y+5*scale,cw,ch,rad,0x50000000);
    }
    round_box(b,x,y,cw,ch,rad,i==selected?0xD00E57B8:0xB0102E63);
    box(b,x+rad,y,cw-2*rad,2*scale,i==selected?0x007CC4FF:0x385A8FC0);
    tile_art(b,x+cw/2-cw*34/100,y+ch*20/100,cw*68/100,art_kind[i],i==selected);
    label(b,x+cw/2-(int)strlen(names[i])*6*scale,y+ch*67/100,names[i],2*scale,0x00FFFFFF);
    label(b,x+cw/2-(int)strlen(subs[i])*3*scale,y+ch*77/100,subs[i],1*scale,0x00D6E9FF);
   }
  }
 }
 /* Bottom translucent control bar and the PlayStation button symbols. */
 box(b,0,h-68*scale,w,68*scale,0xD0030A1C);
 box(b,0,h-68*scale,w,2*scale,0x404D9DDF);
 label(b,header_x,h-43*scale,"D PAD  SELECT",2*scale,0x00F0F7FF);
 label(b,header_x+190*scale,h-43*scale,"X  ACCEPT",2*scale,0x00F0F7FF);
 label(b,header_x+360*scale,h-43*scale,"O  BACK",2*scale,0x00F0F7FF);
 label(b,w-header_x-190*scale,h-43*scale,"PS5 LAUNCHER V1",1*scale,0x00C4D8F0);
}
static void page(FB*b){
 int w=b->w,h=b->h,left=w/12,top=h/5,i;
 const char *title[5]={"GAMES","LIBRARY","USERS","SETTINGS","STORE"};
 const char *items[5][3]={
  {"SCAN GAMES","GAME FOLDERS","BACK"},
  {"ALL CONTENT","RECENT ITEMS","BACK"},
  {"PLAYER 1","ADD USER","BACK"},
  {"DISPLAY","CONTROLLER","ABOUT"},
  {"OPEN STORE","STORE CONTENT","BACK"}
 };
 background(b);header(b,title[screen-1]);
 for(i=0;i<3;i++){
  int y=top+i*(h/7);
  box(b,left,y,w-left*2,h/10,i==page_selected?0x00243C72:0x00131E35);
  if(i==page_selected)box(b,left,y,5,h/10,0x006C8CFF);
  label(b,left+22,y+h/20-4,items[screen-1][i],2,i==page_selected?0x00FFFFFF:0x0096A0B5);
 }
 if(screen==1)label(b,left,h-112,"GAME SCANNER NOT IMPLEMENTED",1,0x00E0B8A0);
 else if(screen==2)label(b,left,h-112,"LIBRARY SCANNER NOT IMPLEMENTED",1,0x00E0B8A0);
 else if(screen==3)label(b,left,h-112,"PROFILE STORAGE NOT IMPLEMENTED",1,0x00E0B8A0);
 else if(screen==4)label(b,left,h-112,"SETTINGS CONTROLS NOT IMPLEMENTED",1,0x00E0B8A0);
 else label(b,left,h-112,"STORE LINKS NOT IMPLEMENTED",1,0x00E0B8A0);
}
int main(int argc,char**argv){
 int cur=0,i,init_error=0,pad_ready,rsx_healthy=1;uint32_t previous=0,pad_buttons=0;unsigned int up_hold=0,down_hold=0,left_hold=0,right_hold=0;(void)argc;(void)argv;
 if(sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0,callback,NULL)!=SYSUTIL_OK) return 31;
 if(video_init(&init_error)!=0){sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);return 40+(init_error?init_error:99);}
 /* Controller initialization is optional: never quit to XMB just because
    the pad service is unavailable. The dashboard must still be displayed. */
 pad_ready=(ioPadInit(7)==0);
 audio_init();
 dashboard(&fb[NBUF-1]);
 if(!present(NBUF-1)){rsx_healthy=0;running=0;}
 while(running){
  if(!wait_flip()){rsx_healthy=0;break;}
  padInfo2 info;
  if(pad_ready && ioPadGetInfo2(&info)==0)for(i=0;i<MAX_PORT_NUM;i++)if(info.port_status[i]&1u){
   padData d;
   if(ioPadGetData(i,&d)==0){
    uint32_t buttons=pad_buttons,pressed;
    /* Read the documented digital button words, avoiding compiler-dependent
       bitfield layout in padData. A zero-length packet means no change. */
    if(d.len>0){
     u16 digital1=d.button[PAD_BUTTON_OFFSET_DIGITAL1];
     u16 digital2=d.button[PAD_BUTTON_OFFSET_DIGITAL2];
     buttons=0;
     if(digital1&PAD_CTRL_UP)buttons|=1u;
     if(digital1&PAD_CTRL_DOWN)buttons|=2u;
     if(digital2&PAD_CTRL_CROSS)buttons|=4u;
     if(digital2&PAD_CTRL_CIRCLE)buttons|=8u;
     if(digital1&PAD_CTRL_LEFT)buttons|=16u;
     if(digital1&PAD_CTRL_RIGHT)buttons|=32u;
     if(digital1&PAD_CTRL_START)buttons|=64u;
     if(digital1&PAD_CTRL_SELECT)buttons|=128u;
     pad_buttons=buttons;
    }
    /* D-pad repeats while held: immediate move, then 300 ms delay and 100 ms repeat at 60 Hz. */
    pressed=(buttons&12u)&~previous;
    if(buttons&1u){up_hold++;if(up_hold==1u||(up_hold>=18u&&((up_hold-18u)%6u)==0u))pressed|=1u;}else up_hold=0;
    if(buttons&2u){down_hold++;if(down_hold==1u||(down_hold>=18u&&((down_hold-18u)%6u)==0u))pressed|=2u;}else down_hold=0;
    if(buttons&16u){left_hold++;if(left_hold==1u||(left_hold>=18u&&((left_hold-18u)%6u)==0u))pressed|=16u;}else left_hold=0;
    if(buttons&32u){right_hold++;if(right_hold==1u||(right_hold>=18u&&((right_hold-18u)%6u)==0u))pressed|=32u;}else right_hold=0;
    {
     int shortcut=((buttons&192u)==192u && (previous&192u)!=192u);
     previous=buttons;
     if(shortcut){quick_menu=!quick_menu;quick_selected=0;play_nav_tone(1);}
    }
    if(quick_menu){
     if(pressed&1u){quick_selected=(quick_selected+1)%2;play_nav_tone(0);}
     if(pressed&2u){quick_selected=(quick_selected+1)%2;play_nav_tone(0);}
     if(pressed&4u){
      if(quick_selected==0)music_enabled=!music_enabled;
      else quick_menu=0;
      play_nav_tone(1);
     }
     if(pressed&8u){quick_menu=0;play_nav_tone(0);}
    }else if(screen==0){
     if(pressed&1u){selected=(selected+4)%5;play_nav_tone(0);}
     if(pressed&2u){selected=(selected+1)%5;play_nav_tone(0);}
     if(pressed&16u){selected=(selected+4)%5;play_nav_tone(0);}
     if(pressed&32u){selected=(selected+1)%5;play_nav_tone(0);}
     if(pressed&4u){screen=selected+1;page_selected=0;play_nav_tone(1);}
    }else{
     if(pressed&1u){page_selected=(page_selected+2)%3;play_nav_tone(0);}
     if(pressed&2u){page_selected=(page_selected+1)%3;play_nav_tone(0);}
     if(pressed&8u){screen=0;page_selected=0;play_nav_tone(0);}
     if((pressed&4u)&&screen==4&&page_selected==2){screen=0;page_selected=0;}
     if((pressed&4u)&&page_selected==2&&screen!=3){screen=0;page_selected=0;}
    }
   }
  }
  if(screen==0)dashboard(&fb[cur]);else page(&fb[cur]);
  if(quick_menu)quick_menu_draw(&fb[cur]);
  if(!present(fb[cur].id)){rsx_healthy=0;break;}
  cur=(cur+1)%NBUF;
  /* VSYNC is the frame clock; do not add a second 16 ms sleep here,
     which would unnecessarily reduce the dashboard refresh rate. */
  sysUtilCheckCallback();
 }
 sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);if(pad_ready)ioPadEnd();
 if(rsx_healthy && wait_flip()){
  rsxFinish(ctx,1);ctx=NULL;
  for(i=0;i<NBUF;i++)if(fb[i].p){rsxFree(fb[i].p);fb[i].p=NULL;}
  if(host_mem){free(host_mem);host_mem=NULL;}
 }
 return 0;
}
