/* SPDX-License-Identifier: MIT */
/* Astro Bot themed PS3 home screen. User/profile and OSK screens removed. */
#include <io/pad.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>
#include "astro_wallpaper.h"

SYS_PROCESS_PARAM(1001, 0x100000);

#define W 1920.0f
#define H 1080.0f
static volatile int running=1;
static uint32_t previous=0;
static unsigned frame_no=0;
static int selected=0;
static int wallpaper_ready=0;
static char status_text[96]="USE LEFT / RIGHT TO MOVE  -  X TO SELECT";

static void sysutil_cb(uint64_t s,uint64_t p,void*u){
    (void)p;(void)u;
    if(s==SYSUTIL_EXIT_GAME)running=0;
}
static void read_pads(uint32_t *pressed){
    padInfo2 info; uint32_t b=0; int i; *pressed=0;
    if(ioPadGetInfo2(&info)!=0)return;
    for(i=0;i<MAX_PORT_NUM;i++) if(info.port_status[i]&1u){
        padData d; if(ioPadGetData(i,&d)==0&&d.len>0){
            u16 a=d.button[PAD_BUTTON_OFFSET_DIGITAL1],c=d.button[PAD_BUTTON_OFFSET_DIGITAL2];
            if(a&PAD_CTRL_UP)b|=1u;
            if(a&PAD_CTRL_DOWN)b|=2u;
            if(c&PAD_CTRL_CROSS)b|=4u;
            if(c&PAD_CTRL_CIRCLE)b|=8u;
            if(a&PAD_CTRL_LEFT)b|=16u;
            if(a&PAD_CTRL_RIGHT)b|=32u;
        } break;
    }
    *pressed=b&~previous;
    previous=b;
}
static void centered(float y,const char*s,float scale,uint32_t color){
    float tw=rsxkit_ui_text_width(s,scale);
    rsxkit_ui_text((W-tw)*0.5f,y,s,scale,color,128);
}
static void background(float t){
    if(wallpaper_ready)
        rsxkit_ui_image(0,0,0,W,H,0xFFFFFFFFu);
    else
        rsxkit_ui_gradient(0,0,W,H,0x06142DFFu,0x123B78FFu,0x06142DFFu,0x020611FFu);

    /* Dark translucent overlays keep the menu readable over the artwork. */
    rsxkit_ui_gradient(0,0,W,H,0x02081735u,0x02081718u,0x020817A8u,0x020817D8u);
    rsxkit_ui_gradient(0,0,W,180,0x020817B8u,0x02081700u,0x02081700u,0x02081700u);
    (void)t;
}
static void home(void){
    static const char *items[3]={"GAME LIBRARY","SETTINGS","ABOUT"};
    int i;
    background((float)frame_no/60.0f);
    rsxkit_ui_text(92,68,"PLAYSTATION",1.6f,0xEAF5FFFFu,24);
    rsxkit_ui_text(92,108,"PS3 HOME",1.0f,0x9CCBFFFFu,24);

    /* Main title sits over the quieter center of the Astro Bot wallpaper. */
    centered(210,"ASTRO BOT",4.0f,0xFFFFFFFFu);
    centered(285,"A SPACE ADVENTURE STARTS HERE",1.35f,0xD5E9FFFFu);

    for(i=0;i<3;i++){
        float x=W*0.5f-390.0f+(float)i*390.0f;
        uint32_t fill=(i==selected)?0x1768BBD8u:0x07152CBAu;
        rsxkit_ui_ui_rect:
        rsxkit_ui_rect(x-160,835,320,86,fill);
        if(i==selected){
            rsxkit_ui_rect(x-160,835,320,4,0x8EDBFFFFu);
            rsxkit_ui_rect(x-160,917,320,4,0x8EDBFFFFu);
        }
        {
            float tw=rsxkit_ui_text_width(items[i],1.25f);
            rsxkit_ui_text(x-tw*0.5f,868,items[i],1.25f,
                (i==selected)?0xFFFFFFFFu:0xC4D9F2FFu,32);
        }
    }
    centered(970,status_text,1.05f,0xE0F1FFFFu);
    centered(1020,"D-PAD: NAVIGATE     X: SELECT     O: CLEAR MESSAGE",0.95f,0xA9C7E8FFu);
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
    if(rc!=RSXKIT_OK){
        printf("rsxkit_init failed: %d\n",rc);
        ioPadEnd();
        return 1;
    }
    {
        const rsxkit_screen*s=rsxkit_screen_info();
        printf("Astro Bot home: %ux%u (prefers 1080p)\n",
            (unsigned)s->width,(unsigned)s->height);
    }
    rc=rsxkit_ui_init();
    if(rc!=RSXKIT_OK){
        printf("rsxkit_ui_init failed: %d\n",rc);
        rsxkit_shutdown();
        ioPadEnd();
        return 2;
    }
    wallpaper_ready=(rsxkit_ui_image_set(0,astro_wallpaper_rgba,
        ASTRO_WALLPAPER_WIDTH,ASTRO_WALLPAPER_HEIGHT)==RSXKIT_OK);

    while(running){
        uint32_t p=0;
        sysUtilCheckCallback();
        read_pads(&p);
        if(p&16u)selected=(selected+2)%3;
        if(p&32u)selected=(selected+1)%3;
        if(p&8u)strncpy(status_text,"USE LEFT / RIGHT TO MOVE  -  X TO SELECT",sizeof(status_text)-1);
        if(p&4u){
            if(selected==0)
                strncpy(status_text,"GAME LIBRARY: NO GAMES HAVE BEEN ADDED YET",sizeof(status_text)-1);
            else if(selected==1)
                strncpy(status_text,"SETTINGS: MORE OPTIONS WILL BE ADDED LATER",sizeof(status_text)-1);
            else
                strncpy(status_text,"ASTRO BOT THEMED PS5-INSPIRED PS3 HOME",sizeof(status_text)-1);
        }
        if(!rsxkit_frame_ready())continue;
        rsxkit_frame_begin(0x020817u);
        rsxkit_ui_begin(W,H);
        home();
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
