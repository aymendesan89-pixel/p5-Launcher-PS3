/* SPDX-License-Identifier: MIT */
/* PS5-inspired user hub for PS3 / RSXKit. 1080p-first output, profile hub UI. */
#include <io/pad.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <sysutil/video.h>
#include <sysutil/osk.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>

SYS_PROCESS_PARAM(1001, 0x100000);

#define W 1920.0f
#define H 1080.0f
#define MAX_USERS 8
#define NAME_LEN 16
#define USER_FILE "/dev_hdd0/p5_launcher_users.dat"

static volatile int running=1;
static uint32_t previous=0;
static unsigned frame_no=0;
static int screen=0; /* 0 welcome, 1 profiles, 2 name/avatar editor, 3 selected user */
static int selected=0, avatar=0, user_count=0;
static int editor_action=0;
static char new_name[NAME_LEN+1];
static volatile int osk_event=0;
static int osk_open=0;
static oskCallbackReturnParam osk_result;
static u16 osk_message[]={'E','n','t','e','r',' ','p','r','o','f','i','l','e',' ','n','a','m','e',0};
static u16 osk_start_text[NAME_LEN+1];
static struct { char name[NAME_LEN+1]; int avatar; } users[MAX_USERS];


static void sysutil_cb(uint64_t s,uint64_t p,void*u){
    (void)p;(void)u;
    if(s==SYSUTIL_EXIT_GAME)running=0;
    else if(s==SYSUTIL_OSK_DONE)osk_event=1;
    else if(s==SYSUTIL_OSK_INPUT_CANCELED)osk_event=2;
}
static int open_ps3_keyboard(void){
    oskParam param;
    oskInputFieldInfo input;
    int i;
    memset(&param,0,sizeof(param));
    memset(&input,0,sizeof(input));
    memset(osk_start_text,0,sizeof(osk_start_text));
    for(i=0;i<NAME_LEN && new_name[i];i++)osk_start_text[i]=(u16)(unsigned char)new_name[i];
    param.allowedPanels=OSK_PANEL_TYPE_DEFAULT|OSK_PANEL_TYPE_ENGLISH|OSK_PANEL_TYPE_ALPHABET;
    param.firstViewPanel=OSK_PANEL_TYPE_ENGLISH;
    param.controlPoint.x=0.0f;
    param.controlPoint.y=0.0f;
    param.prohibitFlags=0;
    input.message=osk_message;
    input.startText=osk_start_text;
    input.maxLength=NAME_LEN;
    osk_event=0;
    osk_open=1;
    oskSetInitialInputDevice(OSK_DEVICE_PAD);
    oskSetKeyLayoutOption(OSK_FULLKEY_PANEL);
    if(oskLoadAsync((sys_mem_container_t)0xFFFFFFFFu,&param,&input)!=0){
        osk_open=0;
        return -1;
    }
    return 0;
}
static void finish_ps3_keyboard(void){
    int i,n=0;
    u16 *result_text=NULL;
    if(osk_event==1){
        memset(&osk_result,0,sizeof(osk_result));
        if(oskGetInputText(&osk_result)==0 && osk_result.res==OSK_OK && osk_result.str){
            result_text=osk_result.str;
            for(i=0;i<osk_result.len && n<NAME_LEN;i++){
                uint32_t ch=(uint32_t)result_text[i];
                if(ch>=32u && ch<=126u)new_name[n++]=(char)ch;
                else if(ch>=160u && n<NAME_LEN)new_name[n++]='?';
            }
            new_name[n]='\0';
        }
        oskUnloadAsync(&osk_result);
    }else if(osk_event==2){
        oskUnloadAsync(NULL);
    }
    if(osk_event){osk_event=0;osk_open=0;}
}
static void save_users(void);
static void save_profile(void){
    if(!new_name[0] || user_count>=MAX_USERS)return;
    strncpy(users[user_count].name,new_name,NAME_LEN);
    users[user_count].name[NAME_LEN]='\0';
    users[user_count].avatar=avatar;
    user_count++;
    selected=user_count-1;
    save_users();
    screen=1;
}
static void read_pads(uint32_t *pressed){
    padInfo2 info; uint32_t b=0; int i; *pressed=0;
    if(ioPadGetInfo2(&info)!=0)return;
    for(i=0;i<MAX_PORT_NUM;i++) if(info.port_status[i]&1u){
        padData d; if(ioPadGetData(i,&d)==0&&d.len>0){
            u16 a=d.button[PAD_BUTTON_OFFSET_DIGITAL1],c=d.button[PAD_BUTTON_OFFSET_DIGITAL2];
            if(a&PAD_CTRL_UP)b|=1u;if(a&PAD_CTRL_DOWN)b|=2u;
            if(c&PAD_CTRL_CROSS)b|=4u;if(c&PAD_CTRL_CIRCLE)b|=8u;
            if(a&PAD_CTRL_LEFT)b|=16u;if(a&PAD_CTRL_RIGHT)b|=32u;
        } break;
    }
    *pressed=b&~previous; previous=b;
}
static void load_users(void){
    FILE *f=fopen(USER_FILE,"r"); char line[64];
    user_count=0;if(!f)return;
    while(user_count<MAX_USERS&&fgets(line,sizeof(line),f)){
        char *comma=strchr(line,','); if(!comma)continue; *comma++='\0';
        line[strcspn(line,"\r\n")]='\0'; comma[strcspn(comma,"\r\n")]='\0';
        if(!line[0])continue;
        strncpy(users[user_count].name,line,NAME_LEN);users[user_count].name[NAME_LEN]='\0';
        users[user_count].avatar=atoi(comma)%8;user_count++;
    } fclose(f);
}
static void save_users(void){
    FILE *f=fopen(USER_FILE,"w");int i;if(!f)return;
    for(i=0;i<user_count;i++)fprintf(f,"%s,%d\n",users[i].name,users[i].avatar);
    fclose(f);
}
static void rect(float x,float y,float w,float h,uint32_t c){rsxkit_ui_rect(x,y,w,h,c);}
static void circle(float cx,float cy,float r,uint32_t c){
    int i; for(i=0;i<48;i++){float yy=((float)i-50.0f)*r/50.0f;float half=sqrtf(r*r-yy*yy);rect(cx-half,cy+yy,half*2.0f, r/24.0f+1.2f,c);}
}
static void ring(float cx,float cy,float r,float thick,uint32_t c){
    int i;for(i=0;i<32;i++){float a=(float)i*6.2831853f/32.0f;float x=cx+cosf(a)*r,y=cy+sinf(a)*r;rect(x-thick,y-thick,thick*2.0f,thick*2.0f,c);}
}
static void background(float t){
    int i;rsxkit_ui_gradient(0,0,W,H,0x010205FFu,0x050914FFu,0x080B18FFu,0x010205FFu);
    /* Broad soft aurora ribbons. */
    for(i=0;i<2;i++){
        rsxkit_wave q;memset(&q,0,sizeof(q));q.y=650.0f+(float)i*75.0f;
        q.depth=260.0f;q.amp[0]=38.0f+(float)i*7.0f;q.amp[1]=17.0f;
        q.freq[0]=0.72f;q.freq[1]=1.55f;q.speed[0]=0.018f+(float)i*0.003f;
        q.speed[1]=-0.025f;q.phase=(float)i*0.19f;q.line=2.2f;
        q.crest=(i&1)?0x5A8BFFFFu:0xA06CFFFFu;
        q.sheet=(i&1)?0x153C8A38u:0x361A6330u;rsxkit_ui_wave(&q,t);
    }
    for(i=0;i<70;i++){
        float seed=(float)(i*97+31),x=fmodf(seed*19.73f,W);
        float y=fmodf(seed*11.37f+t*(9.0f+(float)(i%9)*3.0f),H);
        float z=(i%11==0)?4.0f:((i%3==0)?2.5f:1.4f);
        uint32_t c=(i%4==0)?0x82CFFFFFu:((i%4==1)?0xB49AFFFFu:0xDCEBFFFFu);
        circle(x,y,z,c);
    }

}
static void centered(float y,const char*s,float scale,uint32_t color){float tw=rsxkit_ui_text_width(s,scale);rsxkit_ui_text((W-tw)*0.5f,y,s,scale,color,128);}
static void logo(float cx,float cy,float r){
    circle(cx,cy,r,0x0B1834D0u);
    ring(cx,cy,r,3.5f,0x78C9FFFFu);
    ring(cx,cy,r-13.0f,1.4f,0xA58BFFFFu);
    /* stylised PlayStation mark and SONY wordmark, not a copied bitmap */
    rsxkit_ui_text(cx-34,cy-48,"PS",5.0f,0xF4F8FFFFu,8);
    rsxkit_ui_text(cx-48,cy+28,"SONY",1.8f,0x9EDBFFFFu,12);
}
static void welcome(void){
    background((float)frame_no/60.0f);
    logo(W*0.5f,430.0f,170.0f);
    centered(690,"PLAYSTATION USER HUB",2.5f,0xF4F8FFFFu);
    centered(755,"A NEW WAY TO START YOUR PS3",1.25f,0xA9CFFFFFu);
    ring(W*0.5f,900,33.0f,2.0f,0x70CFFFFFu);
    centered(887,"PRESS X TO CONTINUE",1.8f,0xFFFFFFFFu);
}
static void avatar_draw(float cx,float cy,float r,int id,int active){
    static const uint32_t colors[8]={0x36B9FFFFu,0xB36CFFFFu,0xFF9A62FFu,0x54D6B0FFu,0xF06F9BFFu,0xE7C45EFFu,0x6D8CFFFFu,0x9DD86BFFu};
    uint32_t c=colors[id%8];circle(cx,cy,r,0x071126FFu);
    circle(cx,cy,r-5,c);circle(cx,cy,r-13,0x101A35FFu);
    if(id==0){circle(cx,cy-17,r*0.22f,0xD8E9FFFFu);circle(cx,cy+25,r*0.34f,0xD8E9FFFFu);}
    else if(id==1){circle(cx,cy,r*0.34f,0xEADFFFFFu);ring(cx,cy,r*0.48f,3,c);}
    else if(id==2){circle(cx,cy-12,r*0.23f,0xFFE5D6FFu);rect(cx-r*.34f,cy+12,r*.68f,r*.34f,0xFFE5D6FFu);}
    else if(id==3){circle(cx,cy,r*.42f,0xD7FFF3FFu);circle(cx,cy,r*.22f,c);}
    else if(id==4){circle(cx,cy,r*.38f,0xFFE0EAFFu);rect(cx-r*.36f,cy+10,r*.72f,r*.35f,0xFFE0EAFFu);}
    else if(id==5){for(int k=0;k<8;k++){float a=k*0.785398f;circle(cx+cosf(a)*r*.29f,cy+sinf(a)*r*.29f,r*.11f,0xFFF0B0FFu);}circle(cx,cy,r*.17f,0xFFF0B0FFu);}
    else if(id==6){circle(cx,cy,r*.42f,0xDCE5FFFFu);rect(cx-r*.3f,cy-3,r*.6f,5, c);}
    else {circle(cx,cy,r*.39f,0xE7FFD4FFu);circle(cx,cy,r*.16f,c);}
    if(active){ring(cx,cy,r+10,3.5f,0xD5F5FFFFu);ring(cx,cy,r+18,1.5f,0x6CBFFFFFu);}
}
static void profiles(void){
    int i;float start=(W-(float)user_count*190.0f)*0.5f;
    background((float)frame_no/60.0f);
    centered(150,"WHO'S USING TODAY?",2.5f,0xF7FAFFFFu);
    centered(205,"CHOOSE A PROFILE OR ADD A NEW USER",1.1f,0xA9CFFFFFu);
    for(i=0;i<user_count;i++){
        float x=start+(float)i*190.0f;avatar_draw(x,490,67,users[i].avatar,i==selected);
        rsxkit_ui_text(x-55,590,users[i].name,1.1f,i==selected?0xFFFFFFFFu:0xC2D8F2FFu,14);
    }
    {float x=start+(float)user_count*190.0f;circle(x,490,67,0x10264AFFu);ring(x,490,70,3,0x73C9FFFFu);
     rect(x-4,454,8,72,0xF1FAFFFFu);rect(x-36,486,72,8,0xF1FAFFFFu);
     rsxkit_ui_text(x-34,590,"ADD +",1.15f,0xEAF7FFFFu,0);}
    centered(850,"LEFT / RIGHT  MOVE     X  SELECT     O  BACK",1.0f,0xB9D5F4FFu);
}
static void editor(void){
    int i;
    const char *actions[3]={"OPEN PS3 KEYBOARD","SAVE PROFILE","CANCEL"};
    background((float)frame_no/60.0f);
    centered(125,"CREATE NEW USER",2.4f,0xF6FAFFFFu);
    centered(195,"USE THE ORIGINAL PLAYSTATION 3 KEYBOARD",1.15f,0xA9CFFFFFu);
    circle(W*.5f,340,74,0x10264AFFu);avatar_draw(W*.5f,340,68,avatar,1);
    centered(455,"AVATAR PREVIEW  -  UP / DOWN TO CHANGE",1.15f,0xD0E6FFFFu);
    rect(W*.5f-330,520,660,82,0x10264AFFu);
    ring(W*.5f,561,8,2,0x72C9FFFFu);
    rsxkit_ui_text(W*.5f-290,550,new_name[0]?new_name:"NO NAME ENTERED",1.65f,0xFFFFFFFFu,NAME_LEN);
    for(i=0;i<3;i++){
        float x=W*.5f-360.0f+(float)i*360.0f;
        uint32_t fill=(i==editor_action)?0x3476BFFFu:0x112447D0u;
        rect(x-145,690,290,76,fill);
        ring(x,728,34,2.0f,(i==editor_action)?0xB6EDFFFFu:0x4779B0AAu);
        centered(718,actions[i],1.0f,(i==editor_action)?0xFFFFFFFFu:0xC5DFFFFFu);
    }
    centered(865,"LEFT / RIGHT: CHOOSE   UP / DOWN: AVATAR   X: CONFIRM",1.15f,0xFFFFFFFFu);
    centered(920,"THE SAVE PROFILE BUTTON STORES THE USER ON THIS PS3",1.0f,0x8FE7FFFFu);
}
static void selected_user(void){
    background((float)frame_no/60.0f);
    centered(160,"WELCOME BACK",2.5f,0xF5F9FFFFu);
    if(user_count>0){avatar_draw(W*.5f,460,112,users[selected].avatar,1);centered(620,users[selected].name,2.2f,0xFFFFFFFFu);}
    centered(760,"YOUR PROFILE IS READY",1.1f,0xA9CFFFFFu);
    centered(900,"O  BACK TO USER SELECT",1.0f,0xC5DFFFFFu);
}
int main(void){
    int rc;int32_t modes[2]={VIDEO_RESOLUTION_1080,VIDEO_RESOLUTION_720};rsxkit_config cfg;
    memset(&cfg,0,sizeof(cfg));cfg.modes=modes;cfg.num_modes=2;
    ioPadInit(7);sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0,sysutil_cb,NULL);
    rc=rsxkit_init(&cfg);if(rc!=RSXKIT_OK){printf("rsxkit_init failed: %d\n",rc);ioPadEnd();return 1;}
    {const rsxkit_screen*s=rsxkit_screen_info();printf("User Hub video mode: %ux%u (prefers 1080p)\n",(unsigned)s->width,(unsigned)s->height);}
    rc=rsxkit_ui_init();if(rc!=RSXKIT_OK){printf("rsxkit_ui_init failed: %d\n",rc);rsxkit_shutdown();ioPadEnd();return 2;}
    load_users();selected=0;
    while(running){
        uint32_t p=0;
        sysUtilCheckCallback();
        /* The system OSK owns the display while open. Do not submit RSXKit
           frames underneath it; only pump system callbacks until it closes. */
        if(osk_open){
            if(osk_event)finish_ps3_keyboard();
            continue;
        }
        if(osk_event)finish_ps3_keyboard();
        read_pads(&p);
        if(screen==0){if(p&4u)screen=1;}
        else if(screen==1){
            int max=user_count; /* final slot is Add */
            if((p&16u)&&max>0)selected=(selected+max)%(max+1);
            if((p&32u))selected=(selected+1)%(max+1);
            if(p&8u)screen=0;
            if(p&4u){if(selected==user_count){if(user_count<MAX_USERS){screen=2;avatar=0;new_name[0]='\0';editor_action=0;}}else screen=3;}
        }else if(screen==2){
            if(!osk_open){
                if(p&16u)editor_action=(editor_action+2)%3;
                if(p&32u)editor_action=(editor_action+1)%3;
                if(p&1u)avatar=(avatar+7)%8;
                if(p&2u)avatar=(avatar+1)%8;
                if(p&8u)screen=1;
                if(p&4u){
                    if(editor_action==0)open_ps3_keyboard();
                    else if(editor_action==1)save_profile();
                    else screen=1;
                }
            }
        }else if(screen==3){if(p&8u)screen=1;}
        if(!rsxkit_frame_ready())continue;
        rsxkit_frame_begin(0x030611u);rsxkit_ui_begin(W,H);
        if(screen==0)welcome();else if(screen==1)profiles();else if(screen==2)editor();else selected_user();
        rsxkit_ui_end();rsxkit_frame_end();frame_no++;
    }
    rsxkit_finish();rsxkit_shutdown();ioPadEnd();sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);return 0;
}
