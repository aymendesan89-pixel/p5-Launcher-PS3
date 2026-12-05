/* SPDX-License-Identifier: MIT */
#include <io/pad.h>
#include <stdint.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>

SYS_PROCESS_PARAM(1001, 0x100000);

#define LW 1280.0f
#define LH 720.0f
static volatile int running = 1;
static int selected = 2;
static int page = 0;
static int page_item = 0;
static uint32_t previous = 0;
static unsigned frame_no = 0;

static void sysutil_cb(uint64_t status, uint64_t param, void *user)
{
    (void)param; (void)user;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}

static void pads(uint32_t *pressed)
{
    padInfo2 info;
    int i;
    uint32_t buttons = 0;
    *pressed = 0;
    if (ioPadGetInfo2(&info) != 0) return;
    for (i = 0; i < MAX_PORT_NUM; ++i) {
        if (info.port_status[i] & 1u) {
            padData d;
            if (ioPadGetData(i, &d) == 0 && d.len > 0) {
                u16 d1 = d.button[PAD_BUTTON_OFFSET_DIGITAL1];
                u16 d2 = d.button[PAD_BUTTON_OFFSET_DIGITAL2];
                if (d1 & PAD_CTRL_UP) buttons |= 1u;
                if (d1 & PAD_CTRL_DOWN) buttons |= 2u;
                if (d2 & PAD_CTRL_CROSS) buttons |= 4u;
                if (d2 & PAD_CTRL_CIRCLE) buttons |= 8u;
                if (d1 & PAD_CTRL_LEFT) buttons |= 16u;
                if (d1 & PAD_CTRL_RIGHT) buttons |= 32u;
            }
            break;
        }
    }
    *pressed = buttons & ~previous;
    previous = buttons;
}

static void draw_background(float t)
{
    rsxkit_wave wave;
    rsxkit_ui_gradient(0, 0, LW, LH,
        0x061329FFu, 0x071B38FFu, 0x0B2C55FFu, 0x102D59FFu);
    memset(&wave, 0, sizeof(wave));
    wave.y = 470.0f;
    wave.depth = 210.0f;
    wave.amp[0] = 34.0f; wave.amp[1] = 17.0f;
    wave.freq[0] = 1.15f; wave.freq[1] = 2.3f;
    wave.speed[0] = 0.045f; wave.speed[1] = -0.07f;
    wave.phase = 0.12f;
    wave.line = 2.5f;
    wave.crest = 0x48B8FFFFu;
    wave.sheet = 0x1764B880u;
    rsxkit_ui_wave(&wave, t);
    wave.y = 545.0f;
    wave.depth = 150.0f;
    wave.amp[0] = 22.0f; wave.amp[1] = 11.0f;
    wave.freq[0] = 0.8f; wave.freq[1] = 1.7f;
    wave.speed[0] = -0.035f; wave.speed[1] = 0.06f;
    wave.phase = 0.42f;
    wave.line = 1.5f;
    wave.crest = 0x287FD8FFu;
    wave.sheet = 0x124A9B70u;
    rsxkit_ui_wave(&wave, t);
    rsxkit_ui_rect(0, 0, LW, 2, 0x285B8AFFu);
}

static void draw_header(void)
{
    char clockbuf[48] = "00:00";
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    if (tmv) strftime(clockbuf, sizeof(clockbuf), "%H:%M  %a %d %b", tmv);
    rsxkit_ui_text(58, 30, "PS5 LAUNCHER", 2.15f, 0xFFFFFFFFu, 0);
    rsxkit_ui_text(60, 68, "FOR PS3", 1.15f, 0xA9D9FFFFu, 0);
    rsxkit_ui_text(1010, 42, clockbuf, 1.25f, 0xEAF5FFFFu, 0);
    rsxkit_ui_text(1190, 40, ")))", 1.2f, 0x65C8FFFFu, 0);
    rsxkit_ui_rect(58, 105, 1164, 1.5f, 0x345477AAu);
}


#define ICON_W 96
#define ICON_H 96
static uint8_t icon_pixels[4][192 * ICON_H * 4];
static void icon_px(int n, int x, int y, uint8_t a)
{
    int k, slot, ox = 0;
    if (x < 0 || x >= ICON_W || y < 0 || y >= ICON_H || n < 0 || n > 4) return;
    slot = n < 3 ? n : 3;
    if (n == 4) ox = 96;
    k = (y * (slot == 3 ? 192 : 96) + x + ox) * 4;
    icon_pixels[slot][k] = 224; icon_pixels[slot][k+1] = 246;
    icon_pixels[slot][k+2] = 255; icon_pixels[slot][k+3] = a;
}
static void icon_disc(int n, int cx, int cy, int r)
{
    int x,y;
    for (y=-r; y<=r; ++y) for (x=-r; x<=r; ++x)
        if (x*x+y*y <= r*r) icon_px(n,cx+x,cy+y,255);
}
static void icon_ring(int n, int cx, int cy, int r, int thick)
{
    int x,y,lo=(r-thick)*(r-thick),hi=r*r;
    for(y=-r;y<=r;++y) for(x=-r;x<=r;++x) {
        int d=x*x+y*y; if(d>=lo && d<=hi) icon_px(n,cx+x,cy+y,255);
    }
}
static void icon_line(int n,int x0,int y0,int x1,int y1,int thick)
{
    int dx=abs(x1-x0), sx=x0<x1?1:-1, dy=-abs(y1-y0), sy=y0<y1?1:-1;
    int err=dx+dy,e2,x,y;
    for(;;) {
        for(y=-thick;y<=thick;++y) for(x=-thick;x<=thick;++x)
            if(x*x+y*y<=thick*thick+1) icon_px(n,x0+x,y0+y,255);
        if(x0==x1 && y0==y1) break;
        e2=2*err; if(e2>=dy){err+=dy;x0+=sx;} if(e2<=dx){err+=dx;y0+=sy;}
    }
}
static void build_icons(void)
{
    int i;
    memset(icon_pixels,0,sizeof(icon_pixels));
    /* USERS: two profile heads and shoulders */
    icon_disc(0,35,29,12); icon_disc(0,66,34,10);
    icon_ring(0,35,76,27,7); icon_ring(0,66,77,23,6);
    /* GAMES: controller body, D-pad and action buttons */
    icon_ring(1,48,51,34,7);
    icon_line(1,23,49,43,49,5); icon_line(1,33,39,33,59,5);
    icon_disc(1,65,43,5); icon_disc(1,77,55,5);
    /* LIBRARY: three upright books */
    icon_line(2,20,22,20,75,5); icon_line(2,43,17,43,75,5);
    icon_line(2,66,24,66,75,5); icon_line(2,17,77,78,77,5);
    icon_line(2,20,22,40,17,5); icon_line(2,43,17,63,24,5);
    /* SETTINGS: gear-like ring with eight spokes */
    icon_ring(3,48,48,25,8); icon_ring(3,48,48,9,5);
    icon_line(3,48,7,48,20,5); icon_line(3,48,76,48,89,5);
    icon_line(3,7,48,20,48,5); icon_line(3,76,48,89,48,5);
    icon_line(3,19,19,28,28,5); icon_line(3,68,68,77,77,5);
    icon_line(3,19,77,28,68,5); icon_line(3,68,28,77,19,5);
    /* POWER: open-circle impression and power stem */
    icon_ring(4,48,51,31,7);
    for(i=0;i<18;++i) {
        int a=i*5;
        /* leave a gap at the top for the vertical power stem */
        (void)a;
    }
    icon_line(4,48,7,48,48,6);
}
static void draw_icon(int n, float x, float y, float size)
{
    int slot = n < 3 ? n : 3;
    float sx = n == 4 ? 96.0f : 0.0f;
    rsxkit_ui_image_part(slot, x, y, size, size, sx, 0, 96, 96, 0xFFFFFFFFu);
}

static void rounded_panel(float x, float y, float w, float h, float radius,
                            uint32_t top, uint32_t bottom)
{
    int i, bands = 28;
    float band = h / (float)bands;
    for (i = 0; i < bands; ++i) {
        float yy = y + i * band;
        float inset = 0.0f;
        float edge_y = (i < 14) ? (yy + band * 0.5f - y) :
                       (y + h - (yy + band * 0.5f));
        if (edge_y < radius) {
            float q = radius * radius - (radius - edge_y) * (radius - edge_y);
            if (q > 0.0f) inset = radius - (float)sqrt(q);
        }
        {
            float t = (float)i / (float)(bands - 1);
            uint32_t rr = (uint32_t)((((top >> 24) & 255) * (1.0f-t)) + (((bottom >> 24) & 255) * t));
            uint32_t gg = (uint32_t)((((top >> 16) & 255) * (1.0f-t)) + (((bottom >> 16) & 255) * t));
            uint32_t bb = (uint32_t)((((top >> 8) & 255) * (1.0f-t)) + (((bottom >> 8) & 255) * t));
            uint32_t aa = (uint32_t)(((top & 255) * (1.0f-t)) + ((bottom & 255) * t));
            uint32_t color = (rr<<24) | (gg<<16) | (bb<<8) | aa;
            rsxkit_ui_rect(x + inset, yy, w - inset * 2.0f, band + 1.0f, color);
        }
    }
}
static void draw_card(int index, float x, float y, float w, float h, int active)
{
    static const char *names[5] = {"USERS", "GAMES", "LIBRARY", "SETTINGS", "POWER"};
    static const char *subs[5] = {
        "CHOOSE PROFILE", "PLAY YOUR GAMES", "ALL CONTENT",
        "SYSTEM OPTIONS", "EXIT TO XMB"
    };
    uint32_t base = active ? 0x155BA8F0u : 0x102B568Fu;
    /* layered shadow and rounded glass panel */
    rounded_panel(x - 7, y + 8, w + 14, h + 12, 26.0f,
                  active ? 0x07152C90u : 0x030A1880u,
                  0x02071250u);
    rounded_panel(x, y, w, h, 23.0f,
                  active ? 0x245C91F5u : 0x193B68E8u,
                  active ? 0x0B244BFAu : 0x08182FF0u);
    rounded_panel(x + 2, y + 2, w - 4, 3, 2.0f,
                  active ? 0x9ADFFFFFu : 0x5A8DBFFFu,
                  active ? 0x2C83DFFFu : 0x244E7FFFu);
    /* soft neon layers behind a real procedural icon texture */
    rounded_panel(x + w * 0.22f, y + 36, w * 0.56f, w * 0.56f, 18.0f,
                  active ? 0x3C9AE0E0u : 0x214D7A90u,
                  active ? 0x123E78C0u : 0x0C244590u);
    draw_icon(index, x + (w - (active ? 88.0f : 76.0f)) * 0.5f,
              y + 48.0f, active ? 88.0f : 76.0f);
    rsxkit_ui_text(x + 16, y + h - 58, names[index],
                   active ? 1.65f : 1.45f, 0xFFFFFFFFu, 0);
    rsxkit_ui_text(x + 16, y + h - 31, subs[index],
                   0.82f, 0xC5E2FFFFu, 22);
}

static void draw_dashboard(void)
{
    int i;
    float widths[5], x[5], total = 0.0f, gap = 17.0f;
    const float y = 245.0f;
    for (i = 0; i < 5; ++i) {
        widths[i] = (i == selected) ? 214.0f : 190.0f;
        total += widths[i];
    }
    total += gap * 4.0f;
    x[0] = (LW - total) * 0.5f;
    for (i = 1; i < 5; ++i) x[i] = x[i-1] + widths[i-1] + gap;
    draw_background((float)frame_no / 60.0f);
    draw_header();
    for (i = 0; i < 5; ++i)
        draw_card(i, x[i], y - (i == selected ? 12.0f : 0.0f),
                  widths[i], i == selected ? 292.0f : 266.0f, i == selected);
    rounded_panel(36, 650, 1208, 58, 16, 0x132A4ADD, 0x08172DFA);
    rsxkit_ui_rect(0, 654, LW, 1.5f, 0x477FB8AAu);
    rsxkit_ui_text(58, 680, "D PAD  SELECT", 1.05f, 0xF1F7FFFFu, 0);
    rsxkit_ui_text(245, 680, "X  ACCEPT", 1.05f, 0xF1F7FFFFu, 0);
    rsxkit_ui_text(405, 680, "O  BACK", 1.05f, 0xF1F7FFFFu, 0);
    rsxkit_ui_text(1050, 682, "PS5 LAUNCHER V1", 0.85f, 0xB8D2F0FFu, 0);
}

static void draw_page(void)
{
    static const char *titles[5] = {"USERS", "GAMES", "LIBRARY", "SETTINGS", "POWER"};
    static const char *rows[5][3] = {
        {"PLAYER 1", "ADD USER", "BACK"},
        {"SCAN GAMES", "GAME FOLDERS", "BACK"},
        {"ALL CONTENT", "RECENT ITEMS", "BACK"},
        {"DISPLAY", "CONTROLLER", "BACK"},
        {"EXIT TO XMB", "CANCEL", "BACK"}
    };
    int i;
    draw_background((float)frame_no / 60.0f);
    draw_header();
    rsxkit_ui_text(80, 160, titles[selected], 2.0f, 0xFFFFFFFFu, 0);
    for (i = 0; i < 3; ++i) {
        float yy = 245.0f + i * 92.0f;
        rsxkit_ui_rect(80, yy, 1120, 66,
            i == page_item ? 0x24538DFFu : 0x122B50DDu);
        if (i == page_item) rsxkit_ui_rect(80, yy, 4, 66, 0x69BFFFFFu);
        rsxkit_ui_text(110, yy + 22, rows[selected][i], 1.35f,
            i == page_item ? 0xFFFFFFFFu : 0xBFD8F2FFu, 0);
    }
    rsxkit_ui_text(80, 680, "X  SELECT     O  BACK", 1.0f, 0xEAF4FFFFu, 0);
}

int main(void)
{
    int rc;
    ioPadInit(7);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_cb, NULL);
    rc = rsxkit_init(NULL);
    if (rc != RSXKIT_OK) {
        printf("rsxkit_init failed: %d\n", rc);
        ioPadEnd();
        return 1;
    }
    rc = rsxkit_ui_init();
    if (rc != RSXKIT_OK) {
        printf("rsxkit_ui_init failed: %d\n", rc);
        rsxkit_shutdown();
        ioPadEnd();
        return 2;
    }
    build_icons();
    for (int icon_id = 0; icon_id < 3; ++icon_id) {
        if (rsxkit_ui_image_set(icon_id, icon_pixels[icon_id], 96, 96) != RSXKIT_OK) {
            printf("icon upload failed: %d\\n", icon_id);
            rsxkit_shutdown(); ioPadEnd(); return 3;
        }
    }
    if (rsxkit_ui_image_set(3, icon_pixels[3], 192, 96) != RSXKIT_OK) {
        printf("combined icon upload failed\\n");
        rsxkit_shutdown(); ioPadEnd(); return 4;
    }
    while (running) {
        uint32_t pressed = 0;
        sysUtilCheckCallback();
        pads(&pressed);
        if (page == 0) {
            if (pressed & 16u) selected = (selected + 4) % 5;
            if (pressed & 32u) selected = (selected + 1) % 5;
            if (pressed & 4u) { page = 1; page_item = 0; }
        } else {
            if (pressed & 1u) page_item = (page_item + 2) % 3;
            if (pressed & 2u) page_item = (page_item + 1) % 3;
            if (pressed & 8u) page = 0;
            if ((pressed & 4u) && selected == 4 && page_item == 0) {
                running = 0;
                sysProcessExit(0);
            }
            if ((pressed & 4u) && page_item == 2) page = 0;
        }
        if (!rsxkit_frame_ready()) continue;
        rsxkit_frame_begin(0x061329u);
        rsxkit_ui_begin(LW, LH);
        if (page == 0) draw_dashboard();
        else draw_page();
        rsxkit_ui_end();
        rsxkit_frame_end();
        ++frame_no;
    }
    rsxkit_finish();
    rsxkit_shutdown();
    ioPadEnd();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    return 0;
}
