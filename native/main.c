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
 int y,x;
 /* Deep navy-to-blue vertical gradient. */
 for(y=0;y<b->h;y++){
  int t=(y*100)/b->h;
  int r=3+(t*3)/100,g=7+(t*12)/100,bl=25+(t*45)/100;
  uint32_t c=(uint32_t)((r<<16)|(g<<8)|bl);
  box(b,0,y,b->w,1,c);
 }
 /* Subtle blue atmospheric glow behind the dashboard. */
 box(b,0,b->h/3,b->w,b->h/3,0x00091435);
 /* Small distant stars, deterministic and inexpensive to render. */
 for(x=0;x<42;x++){
  int sx=(x*197+83)%b->w,sy=(x*113+41)%(b->h*3/4);
  int sz=(x%7==0)?3:2;
  box(b,sx,sy,sz,sz,(x%4==0)?0x004A9DFF:0x00204E9A);
 }
 /* Layered flowing light ribbons across the lower half. */
 draw_wave(b,b->h*3/4,b->h/3,b->w*3/2,0,13,0x000A2868);
 draw_wave(b,b->h*3/4-8,b->h/3,b->w*3/2,b->w/5,7,0x00104DAA);
 draw_wave(b,b->h*3/4-12,b->h/3,b->w*3/2,b->w/5,3,0x00308CFF);
 draw_wave(b,b->h*4/5,b->h/4,b->w*5/4,b->w/2,5,0x00134C9B);
 draw_wave(b,b->h*4/5-4,b->h/4,b->w*5/4,b->w/2,2,0x0044A9FF);
 /* PlayStation-inspired outline symbols near the bottom-right. */
 {
  int s=b->h/10,cy=b->h*4/5,cx=b->w*3/4,i;
  uint32_t glow=0x00245FAF,bright=0x003B8FFF;
  draw_line(b,cx,cy-s,cx-s,cy+s,4,glow);draw_line(b,cx-s,cy+s,cx+s,cy+s,4,glow);draw_line(b,cx+s,cy+s,cx,cy-s,4,bright);
  cx+=s*2;
  for(i=0;i<360;i+=4){int a=i*314/180;int dx=(s*3/4);int xx=cx+(dx*(i<180?1:-1));(void)a;(void)xx;}
  for(i=-s;i<=s;i+=2){
   int yy=(i*i*s)/(s*s);
   box(b,cx+s/2+i,cy+yy,2,2,bright);
   box(b,cx+s/2+i,cy-yy,2,2,bright);
  }
  cx+=s*2;
  draw_line(b,cx-s/2,cy-s,cx+s/2,cy+s,5,glow);
  draw_line(b,cx-s/2,cy+s,cx+s/2,cy-s,5,bright);
  cx+=s*2;
  draw_line(b,cx-s,cy-s,cx+s,cy-s,4,glow);draw_line(b,cx+s,cy-s,cx+s,cy+s,4,glow);
  draw_line(b,cx+s,cy+s,cx-s,cy+s,4,glow);draw_line(b,cx-s,cy+s,cx-s,cy-s,4,bright);
 }
}
static void header(FB*b,const char*name){
 int left=b->w/12,top=b->h/9;
 label(b,left,top,name,3,0x00F4F6FF);
 box(b,left,top+34,b->w-left*2,2,0x0030405A);
 label(b,left,b->h-58,"CIRCLE BACK",1,0x0096A0B5);
}
static void tile_art(FB*b,int x,int y,int size,int kind,int active){
 uint32_t accent=active?0x006C8CFF:0x00445B83;
 int mid=x+size/2, top=y+size/2;
 if(kind==0){
  box(b,mid-size/5,top-size/5,size*2/5,size*2/5,accent);
  box(b,mid-size/8,top-size/8,size/4,size/4,0x00DCE8FF);
  box(b,mid-size/3,top+size/4,size*2/3,3,accent);
 }else if(kind==1){
  box(b,mid-size/3,top-size/4,size*2/3,size/2,accent);
  box(b,mid-size/4,top-size/6,size/2,size/3,0x00DCE8FF);
  box(b,mid-size/3,top+size/3,size*2/3,3,accent);
 }else if(kind==2){
  box(b,mid-size/4,top-size/3,size/2,size*2/3,accent);
  box(b,mid-size/6,top-size/4,size/3,size/3,0x00DCE8FF);
  box(b,mid-size/6,top+size/6,size/3,3,0x00070B18);
 }else{
  box(b,mid-size/3,top-size/3,size*2/3,size*2/3,accent);
  box(b,mid-size/5,top-size/5,size*2/5,size*2/5,0x00DCE8FF);
  box(b,mid-2,top-size/3,4,size*2/3,0x00070B18);
  box(b,mid-size/3,top-2,size*2/3,4,0x00070B18);
 }
}
static void dashboard(FB*b){
 int w=b->w,h=b->h,left=w/12,top=h/8,cw=w/5,ch=h/4,gap=w/40,i;
 const char*names[4]={"GAMES","LIBRARY","USERS","SETTINGS"};
 background(b);
 /* Soft geometric bands keep the UI lightweight for the PS3 RSX. */
 box(b,left,top+72,w-left*2,h/7,0x00101D38);
 box(b,left,top+72,5,h/7,0x006C8CFF);
 label(b,left+28,top/2,"PLAYSTATION",3,0x00F4F6FF);
 label(b,left+28,top/2+32,"WELCOME BACK",1,0x0096A0B5);
 label(b,w-left-150,top/2+8,"PS3 SYSTEM",1,0x0096A0B5);
 label(b,left+28,top+104,"WHAT DO YOU WANT TO PLAY",2,0x00DCE8FF);
 for(i=0;i<4;i++){
  int x=left+i*(cw+gap),y=h/2-ch/2+36;
  uint32_t panel=i==selected?0x00243C72:0x00131E35;
  box(b,x+5,y+7,cw,ch,0x00030710);
  box(b,x,y,cw,ch,panel);
  box(b,x,y,cw,5,i==selected?0x006C8CFF:0x0030405A);
  tile_art(b,x+cw/2-ch/2,y+18,ch-36,i,i==selected);
  label(b,x+16,y+ch-32,names[i],2,i==selected?0x00FFFFFF:0x0096A0B5);
  if(i==selected){
   box(b,x,y+ch+12,cw,4,0x006C8CFF);
   box(b,x,y+ch+20,32,2,0x00DCE8FF);
  }
 }
 box(b,left,h-88,w-left*2,1,0x0030405A);
 label(b,left+8,h-65,"ARROWS MOVE",1,0x0096A0B5);
 label(b,left+190,h-65,"CROSS OPEN",1,0x0096A0B5);
 label(b,w-190,h-65,"CIRCLE BACK",1,0x00FFFFFF);
}
static void page(FB*b){
 int w=b->w,h=b->h,left=w/12,top=h/5,i;
 const char *title[4]={"GAMES","LIBRARY","USERS","SETTINGS"};
 const char *items[4][3]={
  {"SCAN GAMES","GAME FOLDERS","BACK"},
  {"ALL CONTENT","RECENT ITEMS","BACK"},
  {"PLAYER 1","ADD USER","BACK"},
  {"DISPLAY","CONTROLLER","ABOUT"}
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
 else label(b,left,h-112,"SETTINGS CONTROLS NOT IMPLEMENTED",1,0x00E0B8A0);
}
int main(int argc,char**argv){
 int cur=0,i,init_error=0,pad_ready,rsx_healthy=1;uint32_t previous=0;unsigned int up_hold=0,down_hold=0,left_hold=0,right_hold=0;(void)argc;(void)argv;
 if(sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0,callback,NULL)!=SYSUTIL_OK) return 31;
 if(video_init(&init_error)!=0){sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);return 40+(init_error?init_error:99);}
 /* Controller initialization is optional: never quit to XMB just because
    the pad service is unavailable. The dashboard must still be displayed. */
 pad_ready=(ioPadInit(7)==0);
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
    /* D-pad repeats while held: immediate move, then 300 ms delay and 100 ms repeat at 60 Hz. */
    pressed=(buttons&12u)&~previous;
    if(buttons&1u){up_hold++;if(up_hold==1u||(up_hold>=18u&&((up_hold-18u)%6u)==0u))pressed|=1u;}else up_hold=0;
    if(buttons&2u){down_hold++;if(down_hold==1u||(down_hold>=18u&&((down_hold-18u)%6u)==0u))pressed|=2u;}else down_hold=0;
    if(buttons&16u){left_hold++;if(left_hold==1u||(left_hold>=18u&&((left_hold-18u)%6u)==0u))pressed|=16u;}else left_hold=0;
    if(buttons&32u){right_hold++;if(right_hold==1u||(right_hold>=18u&&((right_hold-18u)%6u)==0u))pressed|=32u;}else right_hold=0;
    previous=buttons;
    if(screen==0){
     if(pressed&1u)selected=(selected+3)%4;
     if(pressed&2u)selected=(selected+1)%4;
     if(pressed&16u)selected=(selected+3)%4;
     if(pressed&32u)selected=(selected+1)%4;
     if(pressed&4u){screen=selected+1;page_selected=0;}
    }else{
     if(pressed&1u)page_selected=(page_selected+2)%3;
     if(pressed&2u)page_selected=(page_selected+1)%3;
     if(pressed&8u){screen=0;page_selected=0;}
     if((pressed&4u)&&screen==3&&page_selected==2){screen=0;page_selected=0;}
     if((pressed&4u)&&page_selected==2&&screen!=3){screen=0;page_selected=0;}
    }
   }
  }
  if(screen==0)dashboard(&fb[cur]);else page(&fb[cur]);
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
