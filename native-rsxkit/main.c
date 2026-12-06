/* SPDX-License-Identifier: MIT */
/* PS5 Premium V - Astro Bot themed Arabic PS3 home screen. */
#include <io/pad.h>
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <curl/curl.h>
#include "png_cover.h"
#include <sys/process.h>
#include <sys/file.h>
#include <sysutil/sysutil.h>
#include <sysutil/osk.h>
#include <sys/memory.h>
#include <sysutil/video.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>
#include <rsxkit/sysfont.h>
#include "translator.h"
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
static int screen_mode=0;
static int settings_selected=0;
static int setting_glow=1;
static int setting_labels=1;
static int setting_animations=1;
#define MAX_GAMES 64
typedef struct { char name[64]; char eboot[256]; char root[256]; char icon0[320]; } GameEntry;
static GameEntry games[MAX_GAMES];
static int game_count=0, game_selected=0, game_scroll=0;
static char library_message[96]="";
static int cover_page_loaded=-1;
static uint8_t *cover_atlas=NULL;
static int cover_atlas_ready=0;
static char translator_input[512]="";
static char translator_output[2048]="";
static char translator_status[128]="Press X to enter text";
static int translator_action=0;
static int translator_target=0;
static int translator_osk_open=0;
static sys_mem_container_t translator_osk_container=-1;
static oskCallbackReturnParam translator_osk_return;
static int translator_font_ready=0;
static int translator_arabic_glyphs=0;
static void translator_make_display_text(const char *src,char *dst,size_t cap);
static char translator_display_output[2048]="";
static const char *translator_lang_names[]={"Arabic","English","French","Spanish","German","Italian","Turkish","Russian","Portuguese","Chinese","Japanese","Korean"};
static const char *translator_lang_codes[]={"ar","en","fr","es","de","it","tr","ru","pt","zh-CN","ja","ko"};
#define TRANSLATOR_LANG_COUNT 12
static const u16 translator_osk_message[]={'E','n','t','e','r',' ','t','e','x','t',' ','t','o',' ','t','r','a','n','s','l','a','t','e',0};
static const u16 translator_osk_empty[]={0};
static u16 translator_osk_buffer[512];


static void utf16_to_utf8(const u16 *src,char *dst,size_t cap){
    size_t used=0;
    if(!dst||cap==0)return;
    dst[0]=0;
    while(src&&*src&&used+4<cap){
        unsigned long cp=*src++;
        unsigned char b[4];size_t n;
        if(cp>=0xD800&&cp<=0xDBFF&&*src>=0xDC00&&*src<=0xDFFF)
            cp=0x10000+((cp-0xD800)<<10)+(*src++-0xDC00);
        if(cp<=0x7F){b[0]=(unsigned char)cp;n=1;}
        else if(cp<=0x7FF){b[0]=(unsigned char)(0xC0|(cp>>6));b[1]=(unsigned char)(0x80|(cp&63));n=2;}
        else if(cp<=0xFFFF){b[0]=(unsigned char)(0xE0|(cp>>12));b[1]=(unsigned char)(0x80|((cp>>6)&63));b[2]=(unsigned char)(0x80|(cp&63));n=3;}
        else{b[0]=(unsigned char)(0xF0|(cp>>18));b[1]=(unsigned char)(0x80|((cp>>12)&63));b[2]=(unsigned char)(0x80|((cp>>6)&63));b[3]=(unsigned char)(0x80|(cp&63));n=4;}
        if(used+n>=cap)break;
        memcpy(dst+used,b,n);used+=n;dst[used]=0;
    }
}
static void sysutil_cb(uint64_t s,uint64_t p,void*u){
    (void)p;(void)u;
    if(s==SYSUTIL_EXIT_GAME){running=0;return;}
    if(s==SYSUTIL_OSK_DONE){
        oskUnloadAsync(&translator_osk_return);
        if(translator_osk_return.res==OSK_OK){
            utf16_to_utf8(translator_osk_return.str,translator_input,sizeof(translator_input));
            if(translator_input[0])snprintf(translator_status,sizeof(translator_status),"Text entered - choose Translate");
            else snprintf(translator_status,sizeof(translator_status),"No text entered");
        }else{
            snprintf(translator_status,sizeof(translator_status),"Input cancelled");
        }
    }else if(s==SYSUTIL_OSK_INPUT_CANCELED){
        oskAbort();
        oskUnloadAsync(&translator_osk_return);
        snprintf(translator_status,sizeof(translator_status),"Input cancelled");
    }else if(s==SYSUTIL_OSK_UNLOADED){
        translator_osk_open=0;
        if(translator_osk_container!=-1){
            sysMemContainerDestroy(translator_osk_container);
            translator_osk_container=-1;
        }
    }
}
static void translator_open_keyboard(void){
    oskParam param;
    oskInputFieldInfo field;
    memset(&param,0,sizeof(param));
    memset(&field,0,sizeof(field));
    param.allowedPanels=OSK_PANEL_TYPE_DEFAULT|OSK_PANEL_TYPE_ALPHABET|OSK_PANEL_TYPE_ENGLISH|OSK_PANEL_TYPE_LATIN;
    param.firstViewPanel=OSK_PANEL_TYPE_ENGLISH;
    param.controlPoint.x=0.0f;
    param.controlPoint.y=0.0f;
    param.prohibitFlags=0;
    field.message=(u16*)translator_osk_message;
    field.startText=(u16*)translator_osk_empty;
    field.maxLength=500;
    oskSetInitialInputDevice(OSK_DEVICE_PAD);
    oskSetKeyLayoutOption(OSK_FULLKEY_PANEL);
    oskSetLayoutMode(OSK_LAYOUTMODE_HORIZONTAL_ALIGN_CENTER|OSK_LAYOUTMODE_VERTICAL_ALIGN_CENTER);
    if(sysMemContainerCreate(&translator_osk_container,4*1024*1024)!=0){
        translator_osk_container=-1;
        snprintf(translator_status,sizeof(translator_status),"Could not allocate keyboard memory");
        return;
    }
    memset(&translator_osk_return,0,sizeof(translator_osk_return));
    translator_osk_return.len=511;
    translator_osk_return.str=translator_osk_buffer;
    if(oskLoadAsync(translator_osk_container,&param,&field)==0)
        translator_osk_open=1;
    else{
        sysMemContainerDestroy(translator_osk_container);
        translator_osk_container=-1;
        snprintf(translator_status,sizeof(translator_status),"Could not open PS3 keyboard");
    }
}
static void translator_run(void){
    if(!translator_input[0]){
        snprintf(translator_status,sizeof(translator_status),"Enter text before translating");
        return;
    }
    snprintf(translator_status,sizeof(translator_status),"Connecting securely...");
    translator_output[0]=0;
    if(translator_translate(translator_input,translator_lang_codes[translator_target],
                            translator_output,sizeof(translator_output))==0){
        if(translator_target==0)
            translator_make_display_text(translator_output,translator_display_output,sizeof(translator_display_output));
        else
            snprintf(translator_display_output,sizeof(translator_display_output),"%s",translator_output);
        snprintf(translator_status,sizeof(translator_status),"Translation complete");
    }else{
        translator_display_output[0]=0;
        snprintf(translator_status,sizeof(translator_status),"%s",translator_last_error());
    }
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

static int file_exists(const char *path){
    sysFSStat st;
    return sysLv2FsStat(path,&st)==0 && st.st_size>0;
}
static void add_game(const char *name,const char *eboot,const char *root,const char *icon0){
    int i;
    if(game_count>=MAX_GAMES || !file_exists(eboot))return;
    for(i=0;i<game_count;i++) if(strcmp(games[i].eboot,eboot)==0)return;
    strncpy(games[game_count].name,name,sizeof(games[game_count].name)-1);
    games[game_count].name[sizeof(games[game_count].name)-1]=0;
    strncpy(games[game_count].eboot,eboot,sizeof(games[game_count].eboot)-1);
    games[game_count].eboot[sizeof(games[game_count].eboot)-1]=0;
    strncpy(games[game_count].root,root,sizeof(games[game_count].root)-1);
    games[game_count].root[sizeof(games[game_count].root)-1]=0;
    strncpy(games[game_count].icon0,icon0,sizeof(games[game_count].icon0)-1);
    games[game_count].icon0[sizeof(games[game_count].icon0)-1]=0;
    game_count++;
}
static void scan_game_root(const char *root,int installed_layout){
    int fd;
    u64 bytes;
    sysFSDirent ent;
    if(sysLv2FsOpenDir(root,&fd)!=0)return;
    for(;;){
        char base[256],candidate[320],icon0[320];
        bytes=sizeof(ent);
        memset(&ent,0,sizeof(ent));
        if(sysLv2FsReadDir(fd,&ent,&bytes)!=0 || bytes==0)break;
        if(ent.d_name[0]=='.' || !(ent.d_type&1))continue;
        if(snprintf(base,sizeof(base),"%s/%s",root,ent.d_name)>=(int)sizeof(base))continue;
        if(installed_layout){
            if(snprintf(candidate,sizeof(candidate),"%s/USRDIR/EBOOT.BIN",base)>=(int)sizeof(candidate))continue;
            if(snprintf(icon0,sizeof(icon0),"%s/ICON0.PNG",base)>=(int)sizeof(icon0))continue;
        }else{
            if(snprintf(candidate,sizeof(candidate),"%s/PS3_GAME/USRDIR/EBOOT.BIN",base)>=(int)sizeof(candidate))continue;
            if(snprintf(icon0,sizeof(icon0),"%s/PS3_GAME/ICON0.PNG",base)>=(int)sizeof(icon0))continue;
        }
        add_game(ent.d_name,candidate,base,icon0);
    }
    sysLv2FsCloseDir(fd);
}
static void scan_games(void){
    game_count=0; game_selected=0; game_scroll=0;
    scan_game_root("/dev_hdd0/GAMES",0);
    scan_game_root("/dev_hdd0/game",1);
    add_game("DISC GAME","/dev_bdvd/PS3_GAME/USRDIR/EBOOT.BIN","/dev_bdvd","/dev_bdvd/PS3_GAME/ICON0.PNG");
    cover_page_loaded=-1;
    if(game_count==0)strncpy(library_message,"No supported games found",sizeof(library_message)-1);
    else snprintf(library_message,sizeof(library_message),"%d items found",game_count);
}

static int load_cover_page(void){
    uint8_t *atlas;
    int i, loaded=0;
    if(game_count<=0){cover_atlas_ready=0;cover_page_loaded=game_scroll;return -1;}
    atlas=(uint8_t*)malloc(320u*448u*4u);
    if(!atlas){cover_atlas_ready=0;return -1;}
    memset(atlas,0,320u*448u*4u);
    for(i=0;i<16;i++){
        int idx=game_scroll*8+i;
        uint8_t *rgba=NULL;
        uint32_t w=0,h=0,x,y;
        if(idx>=game_count)break;
        if(png_cover_load_rgba(games[idx].icon0,&rgba,&w,&h)==0 && rgba && w && h){
            for(y=0;y<112;y++)for(x=0;x<80;x++){
                uint32_t sx=(x*w)/80u, sy=(y*h)/112u;
                memcpy(atlas+(((uint32_t)(i/4)*112u+y)*320u+((uint32_t)(i%4)*80u+x))*4u,
                       rgba+((sy*w+sx)*4u),4u);
            }
            loaded++;
            free(rgba);
        }else{
            uint32_t color=0x174B80FFu+(uint32_t)(i*0x00050900u);
            uint32_t px,py;
            for(py=0;py<112;py++)for(px=0;px<80;px++){
                uint8_t *q=atlas+(((uint32_t)(i/4)*112u+py)*320u+((uint32_t)(i%4)*80u+px))*4u;
                q[0]=(uint8_t)(color>>24);q[1]=(uint8_t)(color>>16);q[2]=(uint8_t)(color>>8);q[3]=255;
            }
        }
    }
    if(rsxkit_ui_image_set(2,atlas,320,448)==RSXKIT_OK){
        if(cover_atlas)free(cover_atlas);
        cover_atlas=atlas;cover_atlas_ready=(loaded>0);
        cover_page_loaded=game_scroll;
        return loaded;
    }
    free(atlas);cover_atlas_ready=0;cover_page_loaded=game_scroll;
    return -1;
}
static size_t webman_discard_body(char *ptr,size_t size,size_t nmemb,void *userdata){
    (void)ptr;(void)userdata;return size*nmemb;
}
static int webman_play_selected(void){
    CURL *curl=NULL;
    CURLcode rc;
    char *escaped=NULL,*p;
    char url[1024];
    long http_code=0;
    const char *root;
    if(game_selected<0 || game_selected>=game_count)return -1;
    if(translator_init()!=0){
        snprintf(library_message,sizeof(library_message),"webMAN unavailable - use multiMAN");
        return -1;
    }
    root=games[game_selected].root;
    curl=curl_easy_init();
    if(!curl){snprintf(library_message,sizeof(library_message),"webMAN request unavailable");return -1;}
    escaped=curl_easy_escape(curl,root,0);
    if(!escaped){curl_easy_cleanup(curl);snprintf(library_message,sizeof(library_message),"Path encoding failed - use multiMAN");return -1;}
    for(p=escaped;*p;p++){
        if(p[0]=='%' && p[1]=='2' && (p[2]=='F'||p[2]=='f')){
            p[0]='/';memmove(p+1,p+3,strlen(p+3)+1);
        }
    }
    while(*escaped=='/')memmove(escaped,escaped+1,strlen(escaped));
    if(snprintf(url,sizeof(url),"http://127.0.0.1/play.ps3/%s",escaped)>=(int)sizeof(url)){
        curl_free(escaped);snprintf(library_message,sizeof(library_message),"Game path too long");return -1;
    }
    curl_easy_setopt(curl,CURLOPT_URL,url);
    curl_easy_setopt(curl,CURLOPT_CONNECTTIMEOUT,2L);
    curl_easy_setopt(curl,CURLOPT_TIMEOUT,4L);
    curl_easy_setopt(curl,CURLOPT_NOSIGNAL,1L);
    curl_easy_setopt(curl,CURLOPT_WRITEFUNCTION,webman_discard_body);
    rc=curl_easy_perform(curl);
    if(rc==CURLE_OK)curl_easy_getinfo(curl,CURLINFO_RESPONSE_CODE,&http_code);
    curl_easy_cleanup(curl);curl_free(escaped);
    if(rc==CURLE_OK && http_code>=200 && http_code<400){
        snprintf(library_message,sizeof(library_message),"webMAN request sent - start Disc icon in XMB");
        return 0;
    }
    snprintf(library_message,sizeof(library_message),"webMAN not detected - mount this game in multiMAN");
    return -1;
}

static void library_screen(void){
    int i;
    /* PS5-style cover grid: 8 columns x 2 rows; 16 real ICON0 covers in one atlas. */
    const int cols=8, visible_rows=2;
    const float tile=142.0f, tile_h=198.0f, gap_x=22.0f, gap_y=42.0f;
    const float start_x=315.0f, start_y=175.0f;
    static const uint32_t tile_colors[8]={
        0x1768B8FFu,0x6A3BA8FFu,0x168A91FFu,0xA34D36FFu,
        0x3767AFFFu,0x9A6A26FFu,0x397B58FFu,0x76508FFFu
    };
    background();
    rsxkit_ui_text(105.0f,62.0f,"GAME LIBRARY",2.15f,0xFFFFFFFFu,32);
    rsxkit_ui_text(105.0f,112.0f,"YOUR GAMES",0.88f,0xBBD8FFFFu,24);
    if(game_count==0){
        centered(420,"NO GAMES FOUND",1.8f,0xFFFFFFFFu);
        centered(500,"Check that games are installed on the PS3 HDD",0.85f,0xBBD8FFFFu);
    }else{
        for(i=0;i<cols*visible_rows;i++){
            int idx=game_scroll*cols+i;
            int col=i%cols, row=i/cols;
            float x=start_x+(float)col*(tile+gap_x);
            float y=start_y+(float)row*(tile_h+gap_y);
            uint32_t base=tile_colors[idx%8];
            if(idx>=game_count)break;
            if(idx==game_selected){
                rsxkit_ui_rect(x-6,y-6,tile+12,tile+12,0xA6E8FFFFu);
                rsxkit_ui_rect(x-2,y-2,tile+4,tile+4,0xFFFFFFFFu);
            }
            rsxkit_ui_rect(x,y,tile,tile_h,0x061126FFu);
            if(cover_atlas_ready){
                int atlas_x=(i%4)*80, atlas_y=(i/4)*112;
                rsxkit_ui_image_part(2,x,y,tile,tile_h,(float)atlas_x,(float)atlas_y,80.0f,112.0f,0xFFFFFFFFu);
            }else{
                rsxkit_ui_gradient(x+3,y+3,tile-6,tile_h-6,(idx==game_selected)?0x2B8FE8FFu:base,0x10294AFFu,base,0x07152CFFu);
                rsxkit_ui_text(x+16,y+27,"PS3",1.35f,0xFFFFFFFFu,16);
                rsxkit_ui_text(x+16,y+78,"GAME",0.72f,0xD8EEFFFFu,16);
            }
            if(setting_labels)rsxkit_ui_text_fit(x-5,y+tile_h+8,games[idx].name,0.73f,
                (idx==game_selected)?0xFFFFFFFFu:0xD6E9FFFFu,tile+10);
        }
    }
    /* Compact bottom navigation strip. */
    rsxkit_ui_rect(0,900,W,180,0x020817E8u);
    rsxkit_ui_rect(0,900,W,3,0x55B8FFFFu);
    rsxkit_ui_text(250,965,"HOME",1.0f,0xBBD8FFFFu,16);
    rsxkit_ui_text(650,965,"GAMES",1.15f,0xFFFFFFFFu,16);
    rsxkit_ui_rect(645,1004,115,4,0x8EDBFFFFu);
    rsxkit_ui_text(1050,965,"SETTINGS",1.0f,0xBBD8FFFFu,24);
    rsxkit_ui_text(1490,965,"ABOUT",1.0f,0xBBD8FFFFu,16);
    rsxkit_ui_text(650,1030,"D-PAD: MOVE    X: PLAY    O: HOME",0.72f,0x9EDBFFFFu,40);
    rsxkit_ui_text_fit(250,875,library_message,0.72f,0xBBD8FFFFu,1400.0f);
}


typedef struct {
    uint32_t cp, isolated, final_form, initial_form, medial_form;
    uint8_t joins_previous, joins_next;
} ArabicForm;

static const ArabicForm arabic_forms[] = {
    {0x0621,0xFE80,0,0,0,0,0},
    {0x0622,0xFE81,0xFE82,0,0,1,0},
    {0x0623,0xFE83,0xFE84,0,0,1,0},
    {0x0624,0xFE85,0xFE86,0,0,1,0},
    {0x0625,0xFE87,0xFE88,0,0,1,0},
    {0x0626,0xFE89,0xFE8A,0xFE8B,0xFE8C,1,1},
    {0x0627,0xFE8D,0xFE8E,0,0,1,0},
    {0x0628,0xFE8F,0xFE90,0xFE91,0xFE92,1,1},
    {0x0629,0xFE93,0xFE94,0,0,1,0},
    {0x062A,0xFE95,0xFE96,0xFE97,0xFE98,1,1},
    {0x062B,0xFE99,0xFE9A,0xFE9B,0xFE9C,1,1},
    {0x062C,0xFE9D,0xFE9E,0xFE9F,0xFEA0,1,1},
    {0x062D,0xFEA1,0xFEA2,0xFEA3,0xFEA4,1,1},
    {0x062E,0xFEA5,0xFEA6,0xFEA7,0xFEA8,1,1},
    {0x062F,0xFEA9,0xFEAA,0,0,1,0},
    {0x0630,0xFEAB,0xFEAC,0,0,1,0},
    {0x0631,0xFEAD,0xFEAE,0,0,1,0},
    {0x0632,0xFEAF,0xFEB0,0,0,1,0},
    {0x0633,0xFEB1,0xFEB2,0xFEB3,0xFEB4,1,1},
    {0x0634,0xFEB5,0xFEB6,0xFEB7,0xFEB8,1,1},
    {0x0635,0xFEB9,0xFEBA,0xFEBB,0xFEBC,1,1},
    {0x0636,0xFEBD,0xFEBE,0xFEBF,0xFEC0,1,1},
    {0x0637,0xFEC1,0xFEC2,0xFEC3,0xFEC4,1,1},
    {0x0638,0xFEC5,0xFEC6,0xFEC7,0xFEC8,1,1},
    {0x0639,0xFEC9,0xFECA,0xFECB,0xFECC,1,1},
    {0x063A,0xFECD,0xFECE,0xFECF,0xFED0,1,1},
    {0x0640,0x0640,0x0640,0x0640,0x0640,1,1},
    {0x0641,0xFED1,0xFED2,0xFED3,0xFED4,1,1},
    {0x0642,0xFED5,0xFED6,0xFED7,0xFED8,1,1},
    {0x0643,0xFED9,0xFEDA,0xFEDB,0xFEDC,1,1},
    {0x0644,0xFEDD,0xFEDE,0xFEDF,0xFEE0,1,1},
    {0x0645,0xFEE1,0xFEE2,0xFEE3,0xFEE4,1,1},
    {0x0646,0xFEE5,0xFEE6,0xFEE7,0xFEE8,1,1},
    {0x0647,0xFEE9,0xFEEA,0xFEEB,0xFEEC,1,1},
    {0x0648,0xFEED,0xFEEE,0,0,1,0},
    {0x0649,0xFEEF,0xFEF0,0,0,1,0},
    {0x064A,0xFEF1,0xFEF2,0xFEF3,0xFEF4,1,1}
};

static const ArabicForm *arabic_form(uint32_t cp){
    size_t i;
    for(i=0;i<sizeof(arabic_forms)/sizeof(arabic_forms[0]);i++)
        if(arabic_forms[i].cp==cp)return &arabic_forms[i];
    return NULL;
}
static int utf8_next(const char **p,uint32_t *cp){
    const unsigned char *s=(const unsigned char *)*p;
    if(!*s)return 0;
    if(s[0]<0x80){*cp=s[0];*p+=1;return 1;}
    if(s[0]>=0xC2&&s[0]<=0xDF&&s[1]){
        *cp=((uint32_t)(s[0]&0x1F)<<6)|(s[1]&0x3F);*p+=2;return 1;
    }
    if(s[0]>=0xE0&&s[0]<=0xEF&&s[1]&&s[2]){
        *cp=((uint32_t)(s[0]&0x0F)<<12)|((uint32_t)(s[1]&0x3F)<<6)|(s[2]&0x3F);*p+=3;return 1;
    }
    if(s[0]>=0xF0&&s[0]<=0xF4&&s[1]&&s[2]&&s[3]){
        *cp=((uint32_t)(s[0]&7)<<18)|((uint32_t)(s[1]&0x3F)<<12)|((uint32_t)(s[2]&0x3F)<<6)|(s[3]&0x3F);*p+=4;return 1;
    }
    *cp=0xFFFD;*p+=1;return 1;
}
static int utf8_put(char *out,size_t cap,size_t *used,uint32_t cp){
    unsigned char b[4];size_t n;
    if(cp<0x80){b[0]=(unsigned char)cp;n=1;}
    else if(cp<0x800){b[0]=(unsigned char)(0xC0|(cp>>6));b[1]=(unsigned char)(0x80|(cp&63));n=2;}
    else if(cp<0x10000){b[0]=(unsigned char)(0xE0|(cp>>12));b[1]=(unsigned char)(0x80|((cp>>6)&63));b[2]=(unsigned char)(0x80|(cp&63));n=3;}
    else{b[0]=(unsigned char)(0xF0|(cp>>18));b[1]=(unsigned char)(0x80|((cp>>12)&63));b[2]=(unsigned char)(0x80|((cp>>6)&63));b[3]=(unsigned char)(0x80|(cp&63));n=4;}
    if(*used+n>=cap)return 0;
    memcpy(out+*used,b,n);*used+=n;out[*used]=0;return 1;
}
static int rtl_codepoint(uint32_t cp){
    return (cp>=0x0600&&cp<=0x06FF)||(cp>=0x0750&&cp<=0x077F)||
           (cp>=0xFB50&&cp<=0xFDFF)||(cp>=0xFE70&&cp<=0xFEFF);
}
static int whitespace_codepoint(uint32_t cp){
    return cp==0x20||cp==0x09||cp==0x0A||cp==0x0D;
}
static void shape_arabic_run(uint32_t *cp,size_t begin,size_t end){
    size_t i;
    for(i=begin;i<end;i++){
        const ArabicForm *cur=arabic_form(cp[i]);
        const ArabicForm *prev=(i>begin)?arabic_form(cp[i-1]):NULL;
        const ArabicForm *next=(i+1<end)?arabic_form(cp[i+1]):NULL;
        int joins_prev=cur&&prev&&cur->joins_previous&&prev->joins_next;
        int joins_next=cur&&next&&cur->joins_next&&next->joins_previous;
        if(!cur)continue;
        if(joins_prev&&joins_next&&cur->medial_form)cp[i]=cur->medial_form;
        else if(joins_prev&&cur->final_form)cp[i]=cur->final_form;
        else if(joins_next&&cur->initial_form)cp[i]=cur->initial_form;
        else cp[i]=cur->isolated;
    }
}
static void translator_make_display_text(const char *src,char *dst,size_t cap){
    uint32_t cp[700];
    size_t count=0,used=0,start,end,i;
    const char *p=src;
    dst[0]=0;
    while(*p&&count<700)utf8_next(&p,&cp[count++]);
    end=count;
    while(end>0){
        int kind;
        size_t token_end;
        uint32_t ch=cp[end-1];
        kind=whitespace_codepoint(ch)?2:(rtl_codepoint(ch)&&!(ch>=0x0660&&ch<=0x0669)?1:0);
        start=end-1;
        while(start>0){
            uint32_t q=cp[start-1];
            int qkind=whitespace_codepoint(q)?2:(rtl_codepoint(q)&&!(q>=0x0660&&q<=0x0669)?1:0);
            if(qkind!=kind)break;
            start--;
        }
        token_end=end;
        if(kind==1){
            shape_arabic_run(cp,start,token_end);
            for(i=token_end;i>start;i--)
                if(!utf8_put(dst,cap,&used,cp[i-1]))return;
        }else{
            for(i=start;i<token_end;i++)
                if(!utf8_put(dst,cap,&used,cp[i]))return;
        }
        end=start;
    }
}
static void settings_screen(void){
    const char *names[3]={"SELECTION GLOW","GAME NAME LABELS","HOME ANIMATION"};
    int values[3]={setting_glow,setting_labels,setting_animations};
    int i;
    background();
    centered(105,"LAUNCHER SETTINGS",2.35f,0xFFFFFFFFu);
    centered(160,"Use UP / DOWN to select, X to change, O to return",0.9f,0xBBD8FFFFu);
    for(i=0;i<3;i++){
        float y=285.0f+(float)i*150.0f;
        uint32_t panel=(i==settings_selected)?0x1768BBDCu:0x07152CE8u;
        rsxkit_ui_rect(390,y,1140,105,panel);
        if(i==settings_selected)rsxkit_ui_rect(390,y,7,105,0x8EDBFFFFu);
        rsxkit_ui_text(435,y+34,names[i],1.05f,0xFFFFFFFFu,32);
        rsxkit_ui_rect(1280,y+25,190,55,values[i]?0x167B62FFu:0x713C48FFu);
        rsxkit_ui_text(1330,y+42,values[i]?"ON":"OFF",0.95f,0xFFFFFFFFu,16);
    }
    rsxkit_ui_rect(390,790,1140,3,0x55B8FFFFu);
    centered(850,"SETTINGS ARE APPLIED IMMEDIATELY",0.9f,0x8EDBFFFFu);
    centered(930,"O: BACK",0.9f,0xBBD8FFFFu);
}
static void translation_screen(void){
    background();
    centered(65,"PS3 ONLINE TRANSLATOR",2.2f,0xFFFFFFFFu);
    centered(122,"AUTODETECT SOURCE LANGUAGE",0.95f,0x8EDBFFFFu);
    rsxkit_ui_rect(220,190,1480,175,0x07152CE8u);
    rsxkit_ui_text(250,210,"INPUT TEXT",0.9f,0x8EDBFFFFu,24);
    if(translator_input[0])rsxkit_ui_text_fit(250,258,translator_input,1.05f,0xFFFFFFFFu,1400);
    else rsxkit_ui_text(250,258,"No text entered - press X on Enter Text",1.0f,0xBBD8FFFFu,60);
    rsxkit_ui_rect(220,390,1480,92,0x07152CE8u);
    rsxkit_ui_text(250,410,"TARGET LANGUAGE",0.8f,0x8EDBFFFFu,24);
    rsxkit_ui_text(720,410,translator_lang_names[translator_target],1.25f,0xFFFFFFFFu,32);
    rsxkit_ui_text(1100,414,"LEFT / RIGHT TO CHANGE",0.72f,0xBBD8FFFFu,32);
    rsxkit_ui_rect(220,500,1480,285,0x020817E8u);
    rsxkit_ui_rect(220,500,1480,3,0x55B8FFFFu);
    rsxkit_ui_text(250,520,"TRANSLATION RESULT",0.9f,0x8EDBFFFFu,32);
    if(translator_display_output[0]){
        const char *line=translator_display_output;
        int row;
        for(row=0;row<4&&line&&*line;row++){
            const char *next=NULL;
            size_t bytes=rsxkit_ui_text_wrap(line,1.0f,1390.0f,&next);
            char linebuf[512];
            if(bytes>=sizeof(linebuf))bytes=sizeof(linebuf)-1;
            memcpy(linebuf,line,bytes);linebuf[bytes]=0;
            rsxkit_ui_text(250,570.0f+(float)row*43.0f,linebuf,1.0f,0xFFFFFFFFu,0);
            if(!next||next<=line)break;
            line=next;
        }
    }else{
        rsxkit_ui_text(250,575,"Your translated text will appear here.",1.0f,0xBBD8FFFFu,64);
    }
    {
        const char *labels[4]={"ENTER TEXT","CHANGE TARGET","TRANSLATE","CONNECT PHONE"};
        int i;
        for(i=0;i<4;i++){
            float x=90.0f+(float)i*455.0f;
            uint32_t col=(translator_action==i)?0x1768BBDCu:0x07152CE8u;
            rsxkit_ui_rect(x,825,420,76,col);
            if(translator_action==i)rsxkit_ui_rect(x,825,420,4,0x8EDBFFFFu);
            rsxkit_ui_text(x+28,850,labels[i],0.95f,0xFFFFFFFFu,32);
        }
    }
    rsxkit_ui_text_fit(250,930,translator_status,0.85f,0xBBD8FFFFu,1400.0f);
    centered(1015,"PHONE: TCP 45454   SELECT CONNECT PHONE TO START   O: BACK",0.72f,0x8EDBFFFFu);
    if(!translator_font_ready)
        centered(1050,"SYSTEM FONT UNAVAILABLE - EXTENDED CHARACTERS MAY NOT DISPLAY",0.65f,0xFFCC88FFu);
    else if(!translator_arabic_glyphs)
        centered(1050,"ARABIC GLYPHS NOT CONFIRMED BY SYSTEM FONT",0.65f,0xFFCC88FFu);
}
static void store_unavailable_screen(void){
    background();
    centered(300,"PLAYSTATION STORE",2.4f,0xFFFFFFFFu);
    centered(430,"OFFICIAL PS3 STORE APP WAS NOT FOUND",1.15f,0xBBD8FFFFu);
    centered(505,"Install or restore the official Store app, then try again",0.82f,0xFFFFFFFFu);
    centered(850,"PRESS O TO RETURN",1.0f,0x8EDBFFFFu);
}
static void draw_home_icon(int kind,float cx,float cy){
    uint32_t c=0xE8F6FFFFu;
    if(kind==0){
        rsxkit_ui_rect(cx-62,cy-35,124,70,c);
        rsxkit_ui_rect(cx-43,cy-8,38,8,0x1768B8FFu);
        rsxkit_ui_rect(cx-28,cy-23,8,38,0x1768B8FFu);
        rsxkit_ui_rect(cx+27,cy-17,12,12,0x1768B8FFu);
        rsxkit_ui_rect(cx+45,cy+3,12,12,0x1768B8FFu);
    }else if(kind==1){
        rsxkit_ui_rect(cx-48,cy-38,96,76,c);
        rsxkit_ui_rect(cx-58,cy-45,116,9,0x8EDBFFFFu);
        rsxkit_ui_rect(cx-38,cy-20,76,6,0x1768B8FFu);
        rsxkit_ui_rect(cx-28,cy+5,56,6,0x1768B8FFu);
    }else if(kind==2){
        rsxkit_ui_rect(cx-10,cy-57,20,114,c);
        rsxkit_ui_rect(cx-57,cy-10,114,20,c);
        rsxkit_ui_rect(cx-36,cy-36,72,72,0x1768B8FFu);
        rsxkit_ui_rect(cx-16,cy-16,32,32,c);
    }else{
        rsxkit_ui_rect(cx-58,cy-38,116,70,c);
        rsxkit_ui_rect(cx-38,cy+32,22,18,c);
        rsxkit_ui_rect(cx-35,cy-15,70,6,0x1768B8FFu);
        rsxkit_ui_rect(cx-35,cy+4,52,6,0x1768B8FFu);
    }
}
static void home(void){
    static const char *titles[4]={"GAME LIBRARY","STORE","SETTINGS","TRANSLATION"};
    int i;
    background();
    arabic_part(0,260,320,48,770,62,380,58);
    centered(160.0f+(setting_animations?sinf((float)frame_no*0.045f)*5.0f:0.0f),"ASTRO BOT",3.3f,0xFFFFFFFFu);
    centered(225,"PS5 PREMIUM V",1.35f,0xD6E9FFFFu);
    for(i=0;i<4;i++){
        float cx=240.0f+(float)i*480.0f;
        float card_x=cx-180.0f;
        uint32_t panel=(i==selected)?0x1768BBDCu:0x07152CB8u;
        rsxkit_ui_rect(card_x,385,360,340,panel);
        if(i==selected && setting_glow){
            rsxkit_ui_rect(card_x,385,360,5,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x,720,360,5,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x,385,5,340,0x8EDBFFFFu);
            rsxkit_ui_rect(card_x+355,385,5,340,0x8EDBFFFFu);
        }
        if(atlas_ready && i!=1){
            if(i==0)rsxkit_ui_image_part(1,cx-76,435,152,152,0,0,96,96,0xFFFFFFFFu);
            else if(i==2)rsxkit_ui_image_part(1,cx-76,435,152,152,112,0,96,112,0xFFFFFFFFu);
            else rsxkit_ui_image_part(1,cx-76,435,152,152,224,0,96,96,0xFFFFFFFFu);
        }else draw_home_icon(i,cx,510);
        if(i==0)arabic_part(0,112,320,42,cx-170,625,340,58);
        else if(i==2)arabic_part(0,162,320,42,cx-170,625,340,58);
        else if(i==3)arabic_part(0,212,320,42,cx-170,625,340,58);
        else {
            float tw=rsxkit_ui_text_width(titles[i],1.5f);
            rsxkit_ui_text(cx-tw*0.5f,650,titles[i],1.25f,0xFFFFFFFFu,32);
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
    translator_font_ready=(rsxkit_sysfont_open(RSXKIT_SYSFONT_LATIN,0)==RSXKIT_OK);
    if(translator_font_ready){
        rsxkit_ui_font(rsxkit_sysfont_source());
        translator_arabic_glyphs=rsxkit_sysfont_has(0x0627)&&rsxkit_sysfont_has(0xFE8D);
    }

    wallpaper_ready=(rsxkit_ui_image_set(0,astro_wallpaper_rgba,
        ASTRO_WALLPAPER_WIDTH,ASTRO_WALLPAPER_HEIGHT)==RSXKIT_OK);
    atlas_ready=(rsxkit_ui_image_set(1,premium_atlas_rgba,
        PREMIUM_ATLAS_WIDTH,PREMIUM_ATLAS_HEIGHT)==RSXKIT_OK);

    while(running){
        uint32_t p=0;
        sysUtilCheckCallback();
        read_pads(&p);
        if(screen_mode==4 && !translator_osk_open &&
           translator_phone_poll(translator_input,sizeof(translator_input))==1){
            translator_display_output[0]=0;
            snprintf(translator_status,sizeof(translator_status),"Phone text received - choose Translate");
        }
        if(welcome_screen){
            if(p&4u)welcome_screen=0;
        }else if(screen_mode==4){
            if(!translator_osk_open){
                if(p&8u){translator_phone_stop();screen_mode=0;}
                if(p&1u)translator_action=(translator_action+3)%4;
                if(p&2u)translator_action=(translator_action+1)%4;
                if((p&16u)||(p&32u)){
                    if(translator_action==1){
                        if(p&16u)translator_target=(translator_target+TRANSLATOR_LANG_COUNT-1)%TRANSLATOR_LANG_COUNT;
                        if(p&32u)translator_target=(translator_target+1)%TRANSLATOR_LANG_COUNT;
                    }else{
                        if(p&16u)translator_action=(translator_action+3)%4;
                        if(p&32u)translator_action=(translator_action+1)%4;
                    }
                }
                if(p&4u){
                    if(translator_action==0)translator_open_keyboard();
                    else if(translator_action==1)translator_target=(translator_target+1)%TRANSLATOR_LANG_COUNT;
                    else if(translator_action==2)translator_run();
                    else if(translator_phone_start()==0)
                        snprintf(translator_status,sizeof(translator_status),"Phone link ready - TCP port 45454");
                    else
                        snprintf(translator_status,sizeof(translator_status),"%s",translator_last_error());
                }
            }
        }else if(screen_mode==2){
            if(p&8u)screen_mode=0;
        }else if(screen_mode==3){
            if(p&8u)screen_mode=0;
            if(p&1u)settings_selected=(settings_selected+2)%3;
            if(p&2u)settings_selected=(settings_selected+1)%3;
            if(p&4u){
                if(settings_selected==0)setting_glow=!setting_glow;
                else if(settings_selected==1)setting_labels=!setting_labels;
                else setting_animations=!setting_animations;
            }
        }else if(screen_mode==1){
            int row=game_selected/8, col=game_selected%8;
            if(p&16u){ if(col>0)game_selected--; }
            if(p&32u){ if(col<7 && game_selected+1<game_count)game_selected++; }
            if(p&1u){ if(row>0)game_selected-=8; }
            if(p&2u){ if(game_selected+8<game_count)game_selected+=8; }
            if(game_selected/8<game_scroll)game_scroll=game_selected/8;
            if(game_selected/8>=game_scroll+2)game_scroll=game_selected/8-1;
            if(p&8u)screen_mode=0;
            if((p&4u)&&game_count>0)webman_play_selected();
        }else{
            if(p&16u)selected=(selected+3)%4;
            if(p&32u)selected=(selected+1)%4;
            if(p&8u)welcome_screen=1;
            if((p&4u)&&selected==0){scan_games();screen_mode=1;}
            else if((p&4u)&&selected==1){
                const char *store_eboot="/dev_hdd0/game/NPXS10015/USRDIR/EBOOT.BIN";
                if(file_exists(store_eboot)){
                    sysProcessExitSpawn2(store_eboot,NULL,NULL,NULL,0,1001,SYS_PROCESS_SPAWN_STACK_SIZE_1M);
                    screen_mode=2;
                }else screen_mode=2;
            }else if((p&4u)&&selected==2)screen_mode=3;
            else if((p&4u)&&selected==3){
                screen_mode=4;
                translator_action=0;
                snprintf(translator_status,sizeof(translator_status),"Translator opened - choose Connect Phone when ready");
            }
            else if(p&4u)frame_no++;
        }
        if(screen_mode==1 && game_count>0 && cover_page_loaded!=game_scroll)load_cover_page();
        if(!rsxkit_frame_ready())continue;
        rsxkit_frame_begin(0x020817u);
        rsxkit_ui_begin(W,H);
        if(welcome_screen)splash();else if(screen_mode==1)library_screen();else if(screen_mode==2)store_unavailable_screen();else if(screen_mode==3)settings_screen();else if(screen_mode==4)translation_screen();else home();
        rsxkit_ui_end();
        rsxkit_frame_end();
        frame_no++;
    }
    if(cover_atlas)free(cover_atlas);
    translator_shutdown();
    if(translator_font_ready){
        rsxkit_ui_font(NULL);
        rsxkit_sysfont_close();
    }
    rsxkit_finish();
    rsxkit_shutdown();
    ioPadEnd();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    return 0;
}
