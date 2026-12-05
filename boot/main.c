#include <ppu-lv2.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <stdint.h>
#include <sysutil/sysutil.h>
#include <sysutil/msg.h>
#include <sysutil/video.h>
#include <rsx/gcm_sys.h>
#include <rsx/rsx.h>

#define CB_SIZE   0x100000
#define HOST_SIZE (32 * 1024 * 1024)
#define NBUF      2

static gcmContextData *context;
static void *host_addr;
static uint32_t *buffers[NBUF];
static uint32_t offsets[NBUF];
static uint32_t pitch;
static uint16_t width, height;
static volatile int dialog_done;
static volatile int exit_requested;

static void dialog_callback(msgButton button, void *userdata) {
    (void)button;
    (void)userdata;
    dialog_done = 1;
}

static void system_callback(u64 status, u64 param, void *userdata) {
    (void)param;
    (void)userdata;
    if (status == SYSUTIL_EXIT_GAME)
        exit_requested = 1;
}

/* Follow the upstream PSL1GHT sample's frame/callback servicing pattern. */
static void wait_flip(void) {
    while (gcmGetFlipStatus() != 0)
        usleep(200);
    gcmResetFlipStatus();
}

static void do_flip(int id) {
    sysUtilCheckCallback();
    wait_flip();
    if (gcmSetFlip(context, id) == 0) {
        rsxFlushBuffer(context);
        gcmSetWaitFlip(context);
    }
}

static void wait_rsx_idle(void) {
    const uint32_t label_index = 255;
    uint32_t value = 1;
    rsxSetWriteBackendLabel(context, label_index, value);
    rsxSetWaitLabel(context, label_index, value);
    rsxSetWriteBackendLabel(context, label_index, value + 1);
    rsxFlushBuffer(context);
    while (*(volatile uint32_t *)gcmGetLabelAddress(label_index) != value + 1)
        usleep(30);
}

static int init_display(void) {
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
    wait_rsx_idle();
    config.resolution = state.displayMode.resolution;
    config.format = VIDEO_BUFFER_FORMAT_XRGB;
    config.pitch = resolution.width * sizeof(uint32_t);
    config.aspect = state.displayMode.aspect;

    if (videoConfigure(0, &config, NULL, 0) != 0)
        return 5;
    if (videoGetState(0, 0, &state) != 0)
        return 6;

    width = resolution.width;
    height = resolution.height;
    pitch = width * sizeof(uint32_t);
    gcmSetFlipMode(GCM_FLIP_VSYNC);

    for (i = 0; i < NBUF; ++i) {
        buffers[i] = (uint32_t *)rsxMemalign(64, pitch * height);
        if (!buffers[i])
            return 7 + i;
        memset(buffers[i], 0, pitch * height);
        if (rsxAddressToOffset(buffers[i], &offsets[i]) != 0)
            return 9 + i;
        if (gcmSetDisplayBuffer(i, offsets[i], pitch, width, height) != 0)
            return 11 + i;
    }

    gcmResetFlipStatus();
    do_flip(NBUF - 1);
    return 0;
}

static void cleanup(void) {
    int i;
    if (context) {
        gcmSetWaitFlip(context);
        for (i = 0; i < NBUF; ++i) {
            if (buffers[i]) {
                rsxFree(buffers[i]);
                buffers[i] = NULL;
            }
        }
        rsxFinish(context, 1);
        context = NULL;
    }
    if (host_addr) {
        free(host_addr);
        host_addr = NULL;
    }
}

int main(int argc, char **argv) {
    int rc, frame = 0;
    msgType type = (msgType)(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_OK);
    (void)argc;
    (void)argv;

    rc = init_display();
    if (rc != 0) {
        cleanup();
        return 30 + rc;
    }

    if (sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, system_callback, NULL) != SYSUTIL_OK) {
        cleanup();
        return 50;
    }

    dialog_done = 0;
    rc = msgDialogOpen2(type,
        "BOOT TEST 53 OK. RSX display and SYSUTIL callbacks are active.",
        dialog_callback, NULL, NULL);
    if (rc != 0) {
        sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
        cleanup();
        return 60;
    }

    while (!dialog_done && !exit_requested) {
        do_flip(frame++ % NBUF);
        usleep(10000);
    }

    msgDialogAbort();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    cleanup();
    return 0;
}
