#include <ppu-lv2.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <stdint.h>
#include <sysutil/sysutil.h>
#include <sysutil/msg.h>
#include <sys/process.h>
#include <stdio.h>

SYS_PROCESS_PARAM(1001, 0x100000);

static volatile int diag_done = 0;
static void diag_callback(msgButton button, void *userdata) {
    (void)button;
    (void)userdata;
    diag_done = 1;
}
static void show_diag_error(int code) {
    char message[160];
    msgType type = (msgType)(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_OK);
    snprintf(message, sizeof(message),
             "RSX test could not initialize display. Error stage: %d. Report this number.",
             code);
    diag_done = 0;
    if (msgDialogOpen2(type, message, diag_callback, NULL, NULL) == 0) {
        while (!diag_done) {
            sysUtilCheckCallback();
            usleep(10000);
        }
        msgDialogAbort();
    }
}

#include <sysutil/video.h>
#include <io/pad.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>

#define CB_SIZE 0x100000
#define HOST_SIZE (32*1024*1024)
#define NBUF 2
#define GCM_LABEL_INDEX 255

typedef struct {
    uint32_t *ptr;
    uint32_t offset;
    uint16_t width, height;
    int id;
} SmokeBuffer;

static gcmContextData *context;
static void *host_addr;
static SmokeBuffer buffers[NBUF];
static volatile int running = 1;
static u32 pitch;

static void waitFlip(void) {
    while (gcmGetFlipStatus() != 0)
        usleep(200);
    gcmResetFlipStatus();
}

static int flip(int id) {
    if (gcmSetFlip(context, id) == 0) {
        rsxFlushBuffer(context);
        gcmSetWaitFlip(context);
        return 1;
    }
    return 0;
}

static void waitFinish(gcmContextData *ctx, u32 value) {
    rsxSetWriteBackendLabel(ctx, GCM_LABEL_INDEX, value);
    rsxFlushBuffer(ctx);
    while (*(volatile u32 *)gcmGetLabelAddress(GCM_LABEL_INDEX) != value)
        usleep(30);
}

static void waitRSXIdle(gcmContextData *ctx) {
    u32 value = 1;
    rsxSetWriteBackendLabel(ctx, GCM_LABEL_INDEX, value);
    rsxSetWaitLabel(ctx, GCM_LABEL_INDEX, value);
    waitFinish(ctx, value + 1);
}

static int initScreen(void) {
    videoState state;
    videoResolution resolution;
    videoConfiguration config;
    int i;

    host_addr = memalign(1024 * 1024, HOST_SIZE);
    if (!host_addr)
        return 1;

    if (rsxInit(&context, CB_SIZE, HOST_SIZE, host_addr) != 0 || !context)
        return 2;

    if (videoGetState(0, 0, &state) != 0 || state.state != 0)
        return 3;

    if (videoGetResolution(state.displayMode.resolution, &resolution) != 0)
        return 4;

    memset(&config, 0, sizeof(config));
    config.resolution = state.displayMode.resolution;
    config.format = VIDEO_BUFFER_FORMAT_XRGB;
    config.pitch = resolution.width * sizeof(u32);
    config.aspect = state.displayMode.aspect;

    waitRSXIdle(context);
    if (videoConfigure(0, &config, NULL, 0) != 0)
        return 5;
    if (videoGetState(0, 0, &state) != 0)
        return 6;

    gcmSetFlipMode(GCM_FLIP_VSYNC);
    pitch = resolution.width * sizeof(u32);

    for (i = 0; i < NBUF; ++i) {
        buffers[i].width = resolution.width;
        buffers[i].height = resolution.height;
        buffers[i].id = i;
        buffers[i].ptr = (u32 *)rsxMemalign(64, pitch * resolution.height);
        if (!buffers[i].ptr)
            return 7 + i;
        memset(buffers[i].ptr, 0, pitch * resolution.height);
        if (rsxAddressToOffset(buffers[i].ptr, &buffers[i].offset) != 0)
            return 9 + i;
        if (gcmSetDisplayBuffer(i, buffers[i].offset, pitch,
                                resolution.width, resolution.height) != 0)
            return 11 + i;
    }
    gcmResetFlipStatus();
    return 0;
}

static void drawTestPattern(SmokeBuffer *b, unsigned frame) {
    unsigned x, y;
    const u32 colors[4] = {
        0x00102040, 0x002050A0, 0x003080C0, 0x0000A060
    };
    for (y = 0; y < b->height; ++y) {
        u32 *row = b->ptr + y * b->width;
        unsigned band = (y * 4) / b->height;
        for (x = 0; x < b->width; ++x) {
            u32 c = colors[band];
            if (x > b->width / 4 && x < (b->width * 3) / 4 &&
                y > b->height / 4 && y < (b->height * 3) / 4)
                c = ((frame & 1) ? 0x00E0E8F0 : 0x00F0B040);
            row[x] = c;
        }
    }
}

int main(int argc, char **argv) {
    int rc, i, current = 0;
    unsigned frame = 0;
    padInfo padinfo;
    padData paddata;
    (void)argc;
    (void)argv;

    rc = initScreen();
    if (rc != 0) {
        show_diag_error(rc);
        return 20 + rc;
    }

    ioPadInit(7);
    flip(NBUF - 1);

    while (running) {
        ioPadGetInfo(&padinfo);
        for (i = 0; i < MAX_PADS; ++i) {
            if (padinfo.status[i]) {
                if (ioPadGetData(i, &paddata) == 0 && paddata.BTN_START)
                    running = 0;
            }
        }

        waitFlip();
        drawTestPattern(&buffers[current], frame++);
        flip(buffers[current].id);
        current = (current + 1) % NBUF;
        sysUtilCheckCallback();
    }

    gcmSetWaitFlip(context);
    for (i = 0; i < NBUF; ++i)
        if (buffers[i].ptr)
            rsxFree(buffers[i].ptr);
    rsxFinish(context, 1);
    free(host_addr);
    ioPadEnd();
    return 0;
}
