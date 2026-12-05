/* SPDX-License-Identifier: MIT */
/* PS5 Premium V - Astro Bot themed Arabic PS3 home screen. */
#include <io/pad.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>
#include "astro_wallpaper.h"
#include "premium_atlas.h"

SYS_PROCESS_PARAM(1001, 0x100000);
#define W 1920.0f
#define H 1080.0f

static volatile int running=1;
static uint32_t previous=0;
static unsigned frame_no=0;
static int selected=0;
static int wallpaper_ready=0;
static int atlas_ready=0;
static int welcome_screen=1;

static void sysutil_cb(uint64_t s,uint64_t p,void*u){
    (void)p;(void)u;
    if(s==SYSUTIL_EXIT_GAME)running=0;
}
static void read_pads(uint32_t *pressed){
    padInfo2 info; uint32_t b=0; int i; *pressed=0;
    if(ioPadGetInfo2(&info)!=0)return;
    for(i=0;i<MAX_PORT_NUM;i++) if(info.port_status[i]&1u){
        padData d;
        if(ioPadGetData(i,&d)==0&&d.len>0){
            u16 a=d.button[PAD_BUTTON_OFFSET_DIGITAL1],c=d.button[PAD_BUTTON_OFFSET_DIGITAL2];
            if(a&PAD_CTRL_UP)b|=1u;
            if(a&PAD_CTRL_DOWN)b|=2u;
            if(c&PAD_CTRL_CROSS)b|=4u;
            if(c&PAD_CTRL_CIRCLE)b|=8u;
            if(a&PAD_CTRL_LEFT)b|=16u;
            if(a&PAD_CTRL_RIGHT)b|=32u;
        }
        break;
    }
    *pressed=b&~previous;
    previous=b;
}
static void centered(float y,const char*s,float scale,uint32_t color){
    float tw=rsxkit_ui_text_width(s,scale);
    rsxkit_ui_text((W-tw)*0.5f,y,s,scale,color,128);
}
static void arabic_part(float sx,float sy,float sw,float sh,
                        float x,float y,float w,float h){
    if(atlas_ready)
        rsxkit_ui_image_part(1,x,y,w,h,sx,sy,sw,sh,0xFFFFFFFFu);
}
static void background(void){
    if(wallpaper_ready)
        rsxkit_ui_image(0,0,0,W,H,0xFFFFFFFFu);
    else
        rsxkit_ui_gradient(0,0,W,H,0x06142DFFu,0x123B78FFu,0x06142DFFu,0x020611FFu);
    rsxkit_ui_gradient(0,0,W,H,0x02081738u,0x02081728u,0x020817B8u,0x020817E0u);
    rsxkit_ui_gradient(0,0,W,170,0x020817C8u,0x02081700u,0x02081700u,0x02081700u);
}
static void splash(void){
    background();
    centered(270,"PS",7.0f,0xFFFFFFFFu);
    centered(385,"PLAYSTATION 3",1.7f,0xBBD8FFFFu);
    arabic_part(0,260,320,48,650,510,620,92);
    arabic_part(0,312,320,52,650,680,620,92);
    rsxkit_ui_rect(720,815,480,5,0x55B8FFFFu);
}
static void home(void){
    static const char *titles[3]={"GAME LIBRARY","SETTINGS","ABOUT"};
    int i;
    background();
    arabic_part(0,260,320,48,770,62,380,58);
    centered(160,"ASTRO BOT",3.3f,0xFFFFFFFFu);
    centered(225,"PS5 PREMIUM V",1.35f,0xD6E9FFFFu);

    for(i=0;i<3;i++){
        float cx=360.0f+(float)i*600.0f;
        float card_x=cx-205.0f;
        uint32_t panel=(i==selected)?0x1768BBDCu:0x07152CB8u;
        rsxkit_ui_rect(card_x,385,410,340,panel);
        if(i==selected){
            rsxkit_ui_rect(card_x,385,410,5,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x,720,410,5,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x,385,5,340,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x+405,385,5,340,0x8EDBFFFFu);
        }
        if(atlas_ready){
            if(i==0)rsxkit_ui_image_part(1,cx-76,435,152,152,0,0,96,96,0xFFFFFFFFu);
            else if(i==1)rsxkit_ui_image_part(1,cx-76,435,152,152,112,0,96,112,0xFFFFFFFFu);
            else rsxkit_ui_image_part(1,cx-76,435,152,152,224,0,96,96,0xFFFFFFFFu);
            if(i==0)arabic_part(0,112,320,42,cx-190,625,380,58);
            else if(i==1)arabic_part(0,162,320,42,cx-190,625,380,58);
            else arabic_part(0,212,320,42,cx-190,625,380,58);
        }else{
            float tw=rsxkit_ui_text_width(titles[i],1.5f);
            rsxkit_ui_text(cx-tw*0.5f,650,titles[i],1.5f,0xFFFFFFFFu,32);
        }
    }
    arabic_part(0,375,320,38,660,900,600,52);
    arabic_part(0,410,320,38,660,958,600,52);
}
int main(void){
    int rc;
    int32_t modes[2]={VIDEO_RESOLUTION_1080,VIDEO_RESOLUTION_720};
    rsxkit_config cfg;
    memset(&cfg,0,sizeof(cfg));
    cfg.modes=modes;
    cfg.num_modes=2;

    ioPadInit(7);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0,sysutil_cb,NULL);
    rc=rsxkit_init(&cfg);
    if(rc!=RSXKIT_OK){ioPadEnd();return 1;}
    rc=rsxkit_ui_init();
    if(rc!=RSXKIT_OK){rsxkit_shutdown();ioPadEnd();return 2;}

    wallpaper_ready=(rsxkit_ui_image_set(0,astro_wallpaper_rgba,
        ASTRO_WALLPAPER_WIDTH,ASTRO_WALLPAPER_HEIGHT)==RSXKIT_OK);
    atlas_ready=(rsxkit_ui_image_set(1,premium_atlas_rgba,
        PREMIUM_ATLAS_WIDTH,PREMIUM_ATLAS_HEIGHT)==RSXKIT_OK);

    while(running){
        uint32_t p=0;
        sysUtilCheckCallback();
        read_pads(&p);
        if(welcome_screen){
            if(p&4u)welcome_screen=0;
        }else{
            if(p&16u)selected=(selected+2)%3;
            if(p&32u)selected=(selected+1)%3;
            if(p&8u)welcome_screen=1;
            /* X selects the highlighted tile. Its full app action is a later feature. */
            if(p&4u)frame_no++;
        }
        if(!rsxkit_frame_ready())continue;
        rsxkit_frame_begin(0x020817u);
        rsxkit_ui_begin(W,H);
        if(welcome_screen)splash();else home();
        rsxkit_ui_end();
        rsxkit_frame_end();
        frame_no++;
    }
    rsxkit_finish();
    rsxkit_shutdown();
    ioPadEnd();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    return 0;
}
