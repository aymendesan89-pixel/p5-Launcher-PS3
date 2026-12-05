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
#include <audio/audio.h>
#include <math.h>

#define CB_SIZE 0x100000

SYS_PROCESS_PARAM(1001, 0x100000);
#define HOST_SIZE (32*1024*1024)
#define NBUF 2
typedef struct { uint32_t *p, off, pitch; uint16_t w,h; int id; } FB;
static gcmContextData *ctx;
static void *host_mem;
static FB fb[NBUF];
static volatile int running=1;
static int selected=0, screen=0, page_selected=0;
static uint32_t pitch;
static int flip_pending=0;
static int quick_menu=0, quick_selected=0, music_enabled=1;
static int audio_ready=0;
static u32 audio_port=0, audio_write_block=1;
static audioPortConfig audio_cfg;
static float music_phase=0.0f, sfx_phase=0.0f;
static int sfx_samples=0;
static float sfx_frequency=1100.0f;
static unsigned int music_sample=0;
static unsigned int anim_frame=0;
static float sine_lut[256];
static uint32_t music_phase_q=0, tone_phase_q=0;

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
static void box(FB*b,int x,int y,int w,int h,uint32_t c){
 int yy,xx;if(x<0){w+=x;x=0;}if(y<0){h+=y;y=0;}if(x+w>b->w)w=b->w-x;if(y+h>b->h)h=b->h-y;if(w<=0||h<=0)return;
 for(yy=y;yy<y+h;yy++){uint32_t*q=b->p+yy*(b->pitch/4)+x;for(xx=0;xx<w;xx++)q[xx]=c;}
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
   if(px>=0&&px<b->w&&py>=0&&py<b->h)b->p[py*(b->pitch/4)+px]=c;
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
static void background(FB*b){
 int y,x; anim_frame++;
 for(y=0;y<b->h;y++){int t=(y*100)/b->h;int r=2+(t*2)/100,g=5+(t*9)/100,bl=20+(t*32)/100;box(b,0,y,b->w,1,(uint32_t)((r<<16)|(g<<8)|bl));}
 box(b,0,b->h/3,b->w,b->h/3,0x00091C4B);
 draw_wave(b,b->h*4/5,b->h/7,b->w/2,(int)(anim_frame*2u),18,0x00091D55);
 draw_wave(b,b->h*4/5,b->h/7,b->w/2,(int)(anim_frame*2u),5,0x00134FAD);
 draw_wave(b,b->h*3/5,b->h/9,b->w/3,(int)(anim_frame*3u),14,0x000D2D70);
 draw_wave(b,b->h*3/5,b->h/9,b->w/3,(int)(anim_frame*3u),4,0x00216FE0);
 draw_line(b,b->w*2/3,b->h*4/5,b->w*6/5,b->h/2,12,0x000C2862);
 draw_line(b,b->w*2/3,b->h*4/5,b->w*6/5,b->h/2,3,0x001C61C8);
 for(x=0;x<48;x++){int sx=(x*197+83)%b->w,sy=(x*113+41)%(b->h*3/4);int sz=(x%9==0)?3:1;box(b,sx,sy,sz,sz,(x%4==0)?0x0067AFFF:0x002B5B9A);}
}
static void header(FB*b,const char*name){
 int left=b->w/12,top=b->h/9;
 label(b,left,top,name,3,0x00F4F6FF);
 box(b,left,top+34,b->w-left*2,2,0x0030405A);
 label(b,left,b->h-58,"CIRCLE BACK",1,0x0096A0B5);
}
static void tile_art(FB*b,int x,int y,int size,int kind,int active){
 uint32_t glow=active?0x00EAF6FF:0x00BBD8FF;
 int mid=x+size/2,cy=y+size/2,t=size/10;
 if(kind==0){
  /* Gamepad silhouette, matching the supplied SVG concept. */
  draw_line(b,mid-size/3,cy+size/8,mid-size/4,cy-size/8,t*2,glow);
  draw_line(b,mid-size/4,cy-size/8,mid+size/4,cy-size/8,t*2,glow);
  draw_line(b,mid+size/4,cy-size/8,mid+size/3,cy+size/8,t*2,glow);
  draw_line(b,mid-size/3,cy+size/8,mid-size/3,cy+size/4,t*2,glow);
  draw_line(b,mid+size/3,cy+size/8,mid+size/3,cy+size/4,t*2,glow);
  box(b,mid-size/4,cy-size/5,t/2,size/3,glow);
  box(b,mid-size/3,cy-size/10,size/3,t/2,glow);
  box(b,mid+size/7,cy-size/4,t,t,glow);
  box(b,mid+size/4,cy-size/8,t,t,glow);
  box(b,mid+size/7,cy+size/12,t,t,glow);
  box(b,mid+size/4,cy+size/8,t,t,glow);
 }else if(kind==1){
  /* Library: two rows of book/app tiles. */
  box(b,mid-size/3,cy-size/3,size/4,size/4,glow);
  box(b,mid+size/12,cy-size/3,size/4,size/4,glow);
  box(b,mid-size/3,cy+size/12,size/4,size/4,glow);
  box(b,mid+size/12,cy+size/12,size/4,size/4,glow);
 }else if(kind==2){
  /* User silhouettes: two heads and shoulders. */
  box(b,mid-size/5,cy-size/3,size/5,size/5,glow);
  box(b,mid+size/10,cy-size/4,size/6,size/6,glow);
  draw_line(b,mid-size/3,cy+size/4,mid-size/4,cy-size/12,t,glow);
  draw_line(b,mid-size/4,cy-size/12,mid+size/5,cy-size/12,t,glow);
  draw_line(b,mid+size/5,cy-size/12,mid+size/4,cy+size/4,t,glow);
  draw_line(b,mid-size/3,cy+size/4,mid+size/4,cy+size/4,t,glow);
  draw_line(b,mid+size/12,cy+size/12,mid+size/3,cy+size/12,t/2,glow);
  draw_line(b,mid+size/3,cy+size/12,mid+size/3,cy+size/4,t/2,glow);
 }else if(kind==3){
  /* Settings gear with a clear central ring. */
  box(b,mid-size/5,cy-size/5,size*2/5,size*2/5,glow);
  box(b,mid-size/10,cy-size/10,size/5,size/5,0x000C1A36);
  box(b,mid-size/12,cy-size/3,size/6,size/8,glow);
  box(b,mid-size/12,cy+size*5/24,size/6,size/8,glow);
  box(b,mid-size/3,cy-size/12,size/8,size/6,glow);
  box(b,mid+size*5/24,cy-size/12,size/8,size/6,glow);
 }else{
  /* PlayStation Store mark: upright P and curved S-like strokes. */
  draw_line(b,mid-size/5,cy-size/3,mid-size/5,cy+size/3,t,glow);
  draw_line(b,mid-size/5,cy-size/3,mid+size/8,cy-size/4,t,glow);
  draw_line(b,mid+size/8,cy-size/4,mid+size/8,cy+size/10,t,glow);
  draw_line(b,mid+size/8,cy+size/10,mid-size/5,cy+size/5,t,glow);
  draw_line(b,mid+size/5,cy+size/8,mid+size/3,cy+size/5,t,glow);
  draw_line(b,mid+size/3,cy+size/5,mid+size/5,cy+size/3,t,glow);
 }
}

/* Optional original ambient audio and short navigation tones. */
static int audio_init(void){
 audioPortParam p;
 if(audioInit()!=0)return 0;
 memset(&p,0,sizeof(p));
 p.numChannels=AUDIO_PORT_2CH; p.numBlocks=AUDIO_BLOCK_8;
 p.attrib=0; p.level=0.45f;
 if(audioPortOpen(&p,&audio_port)!=0){audioQuit();return 0;}
 if(audioGetPortConfig(audio_port,&audio_cfg)!=0){audioPortClose(audio_port);audioQuit();return 0;}
 audio_write_block=1;
 {int k;for(k=0;k<256;k++)sine_lut[k]=sinf(6.2831853f*(float)k/256.0f);}
 if(audioPortStart(audio_port)!=0){audioPortClose(audio_port);audioQuit();return 0;}
 audio_ready=1; return 1;
}
static void play_nav_tone(int confirm){
 sfx_frequency=confirm?880.0f:660.0f; sfx_phase=0.0f;
 sfx_samples=confirm?3000:1500;
}
static void audio_pump(void){
 int guard=0;
 if(!audio_ready || audioGetPortConfig(audio_port,&audio_cfg)!=0)return;
 while(audio_write_block!=audio_cfg.readIndex && guard++<7){
  float *out=(float*)(uintptr_t)audio_cfg.audioDataStart+(audio_write_block*2*AUDIO_BLOCK_SAMPLES);
  int i;
  for(i=0;i<AUDIO_BLOCK_SAMPLES;i++){
   float sample=0.0f;
   if(music_enabled){
    static const uint32_t inc[4]={9838265u,11718030u,13153337u,8778630u};
    unsigned int section=(music_sample/144000u)%4u;
    music_phase_q+=inc[section];
    sample=0.020f*sine_lut[(music_phase_q>>24)&255u]+0.009f*sine_lut[(music_phase_q>>23)&255u];
   }
   if(sfx_samples>0){
    tone_phase_q+=(uint32_t)(sfx_frequency*89.478485f);
    sample+=0.055f*((float)sfx_samples/3000.0f)*sine_lut[(tone_phase_q>>24)&255u];
    sfx_samples--;
   }
   if(sample>0.12f)sample=0.12f;
   if(sample< -0.12f)sample=-0.12f;
   out[i*2]=sample; out[i*2+1]=sample; music_sample++;
  }
  audio_write_block=(audio_write_block+1)%AUDIO_BLOCK_8;
  if(audioGetPortConfig(audio_port,&audio_cfg)!=0)break;
 }
}
static void audio_shutdown(void){
 if(!audio_ready)return;
 audioPortStop(audio_port); audioPortClose(audio_port); audioQuit(); audio_ready=0;
}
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

static void dashboard(FB*b){
 int w=b->w,h=b->h,left=w/24,top=h/15,i;
 int navx=w/4,navy=h/8,navw=w/2,navh=h/13;
 int cardw=w/7,cardh=h*37/100,gap=w/55,extra=w/35;
 int total=cardw*5+gap*4+extra,startx=(w-total)/2;
 const char*names[5]={"GAMES","LIBRARY","USERS","SETTINGS","STORE"};
 const char*subs[5]={"PLAY YOUR GAMES","GAMES AND APPS","CHOOSE PROFILE","PERSONALIZE","PLAYSTATION STORE"};
 background(b);
 label(b,left,top,"PS5 LAUNCHER",4,0x00FFFFFF);
 label(b,left+2,top+31,"FOR PS3",2,0x00AFC8F5);
 label(b,w-left-126,top+5,"PS3 SYSTEM",1,0x00B8C9E8);
 /* Floating rounded navigation strip */
 round_box(b,navx,navy,navw,navh,navh/2,0x00101D3B);
 for(i=0;i<5;i++){
  int nx=navx+i*(navw/5),nw=navw/5;
  if(i==selected){
   round_box(b,nx+3,navy+3,nw-6,navh-6,navh/2-3,0x00204E9B);
   round_box(b,nx+3,navy+3,nw-6,3,2,0x0048A8FF);
  }
  label(b,nx+nw/2-((int)strlen(names[i])*6),navy+navh/2-4,names[i],1,i==selected?0x00FFFFFF:0x00B8C9E8);
 }
 label(b,left,h*27/100,"WHAT DO YOU WANT TO PLAY",2,0x00EAF4FF);
 for(i=0;i<5;i++){
  int x=startx+i*(cardw+gap)+(i>selected?extra:0),y=h*32/100;
  int cw=cardw+(i==selected?extra:0),active=(i==selected);
  int rad=h/38;if(rad<12)rad=12;
  if(active){
   round_box(b,x-10,y-10,cw+20,cardh+20,rad+10,0x00104A9D);
   round_box(b,x-5,y-5,cw+10,cardh+10,rad+5,0x003B9FFF);
  }
  round_box(b,x,y,cw,cardh,rad,active?0x00152F68:0x000C1A36);
  round_box(b,x+2,y+2,cw-4,4,rad-2,active?0x0074C7FF:0x002A568D);
  tile_art(b,x+cw/2-cardh/3,y+cardh/10,cardh*2/3,i,active);
  label(b,x+18,y+cardh*3/4,names[i],2,0x00FFFFFF);
  label(b,x+18,y+cardh*3/4+25,subs[i],1,active?0x00C9E8FF:0x009BB9E0);
 }
 /* Lower PlayStation-style control bar */
 round_box(b,0,h*89/100,w,h*11/100,0,0x00030D27);
 box(b,0,h*89/100,w,2,0x003A8FE8);
 label(b,left,h*93/100,"D PAD  SELECT",2,0x00DCEBFF);
 label(b,left+190,h*93/100,"X  ENTER",2,0x00DCEBFF);
 label(b,left+360,h*93/100,"O  BACK",2,0x00DCEBFF);
 label(b,w-left-180,h*93/100,"PS5 LAUNCHER",1,0x009CB4D8);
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
 int cur=0,i,init_error=0,pad_ready,rsx_healthy=1;uint32_t previous=0;unsigned int up_hold=0,down_hold=0,left_hold=0,right_hold=0;(void)argc;(void)argv;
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
    uint32_t buttons=0,pressed;
    if(d.BTN_UP)buttons|=1u;
    if(d.BTN_DOWN)buttons|=2u;
    if(d.BTN_CROSS)buttons|=4u;
    if(d.BTN_CIRCLE)buttons|=8u;
    if(d.BTN_LEFT)buttons|=16u;
    if(d.BTN_RIGHT)buttons|=32u;
    if(d.BTN_START)buttons|=64u;
    if(d.BTN_SELECT)buttons|=128u;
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
     if(pressed&16u){selected=(selected+3)%4;play_nav_tone(0);}
     if(pressed&32u){selected=(selected+1)%4;play_nav_tone(0);}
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
  audio_pump();
  if(screen==0)dashboard(&fb[cur]);else page(&fb[cur]);
  if(quick_menu)quick_menu_draw(&fb[cur]);
  if(!present(fb[cur].id)){rsx_healthy=0;break;}
  cur=(cur+1)%NBUF;
  /* VSYNC is the frame clock; do not add a second 16 ms sleep here,
     which would unnecessarily reduce the dashboard refresh rate. */
  sysUtilCheckCallback();
 }
 sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);audio_shutdown();if(pad_ready)ioPadEnd();
 if(rsx_healthy && wait_flip()){
  rsxFinish(ctx,1);ctx=NULL;
  for(i=0;i<NBUF;i++)if(fb[i].p){rsxFree(fb[i].p);fb[i].p=NULL;}
  if(host_mem){free(host_mem);host_mem=NULL;}
 }
 return 0;
}
