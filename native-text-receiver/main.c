/* SPDX-License-Identifier: MIT */
/* Standalone Wi-Fi text receiver test for PS3. */
#include <arpa/inet.h>
#include <netinet/in.h>
#include <net/socket.h>
#include <net/net.h>
#include <sys/select.h>
#include <sys/time.h>
#include <unistd.h>
#include <sysutil/video.h>
#include <io/pad.h>
#include <stdint.h>
#include <sys/process.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sysutil/sysutil.h>
#include <rsxkit/rsxkit.h>
#include <rsxkit/ui.h>

SYS_PROCESS_PARAM(1001, 0x100000);
#define SCREEN_W 1920.0f
#define SCREEN_H 1080.0f
#define RECEIVER_PORT 45454
#define TEXT_CAP 1024

static volatile int running = 1;
static int listener = -1;
static int client = -1;
static int network_started = 0;
static char received_text[TEXT_CAP] = "";
static char status_text[128] = "Starting network...";
static uint32_t previous_buttons = 0;

static void sysutil_callback(uint64_t status, uint64_t param, void *userdata)
{
    (void)param; (void)userdata;
    if (status == SYSUTIL_EXIT_GAME) running = 0;
}

static void close_client(void)
{
    if (client >= 0) { shutdown(client, SHUT_RDWR); close(client); client = -1; }
}

static int start_server(void)
{
    struct sockaddr_in address;
    s32 rc = netInitialize();
    if (rc != 0) {
        snprintf(status_text, sizeof(status_text), "Network init failed: %d", (int)rc);
        return -1;
    }
    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (listener < 0) {
        snprintf(status_text, sizeof(status_text), "Could not create TCP socket");
        return -1;
    }
    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(RECEIVER_PORT);
    if (bind(listener, (struct sockaddr *)&address, sizeof(address)) < 0) {
        snprintf(status_text, sizeof(status_text), "Bind failed on port %d", RECEIVER_PORT);
        return -1;
    }
    if (listen(listener, 2) < 0) {
        snprintf(status_text, sizeof(status_text), "Listen failed");
        return -1;
    }
    snprintf(status_text, sizeof(status_text), "Waiting for phone on TCP port %d", RECEIVER_PORT);
    return 0;
}

static void poll_network(void)
{
    fd_set readfds;
    struct timeval timeout;
    int maxfd = listener;
    int rc;
    FD_ZERO(&readfds);
    if (listener >= 0) FD_SET(listener, &readfds);
    if (client >= 0) { FD_SET(client, &readfds); if (client > maxfd) maxfd = client; }
    timeout.tv_sec = 0;
    timeout.tv_usec = 20000;
    rc = select(maxfd + 1, &readfds, NULL, NULL, &timeout);
    if (rc <= 0) return;

    if (listener >= 0 && FD_ISSET(listener, &readfds)) {
        int incoming = accept(listener, NULL, NULL);
        if (incoming >= 0) {
            close_client();
            client = incoming;
            snprintf(status_text, sizeof(status_text), "Phone connected - waiting for text");
        }
    }
    if (client >= 0 && FD_ISSET(client, &readfds)) {
        char chunk[256];
        int n = recv(client, chunk, sizeof(chunk), 0);
        if (n <= 0) {
            close_client();
            snprintf(status_text, sizeof(status_text), "Phone disconnected - still listening");
        } else {
            size_t used = strlen(received_text);
            size_t i;
            for (i = 0; i < (size_t)n && used + 1 < sizeof(received_text); i++) {
                if (chunk[i] == '\r') continue;
                if (chunk[i] == '\n') {
                    received_text[used] = '\0';
                    snprintf(status_text, sizeof(status_text), "Text received - press X to clear");
                    break;
                }
                received_text[used++] = chunk[i];
                received_text[used] = '\0';
            }
        }
    }
}

static uint32_t read_buttons(void)
{
    padInfo2 info;
    uint32_t now = 0, pressed;
    int i;
    if (ioPadGetInfo2(&info) == 0) {
        for (i = 0; i < MAX_PORT_NUM; i++) {
            if (info.port_status[i] & 1u) {
                padData data;
                if (ioPadGetData(i, &data) == 0 && data.len > 0) {
                    if (data.button[PAD_BUTTON_OFFSET_DIGITAL2] & PAD_CTRL_CROSS) now |= 1u;
                    if (data.button[PAD_BUTTON_OFFSET_DIGITAL2] & PAD_CTRL_CIRCLE) now |= 2u;
                }
                break;
            }
        }
    }
    pressed = now & ~previous_buttons;
    previous_buttons = now;
    return pressed;
}

static void draw_screen(void)
{
    rsxkit_ui_gradient(0, 0, SCREEN_W, SCREEN_H,
        0x06142DFFu, 0x123B78FFu, 0x06142DFFu, 0x020611FFu);
    rsxkit_ui_text(160, 100, "PS3 TEXT RECEIVER", 2.8f, 0xFFFFFFFFu, 64);
    rsxkit_ui_text(160, 190, "PHONE TO PS3 - LOCAL WI-FI TEST", 1.0f, 0x8EDBFFFFu, 64);
    rsxkit_ui_rect(130, 280, 1660, 120, 0x07152CE8u);
    rsxkit_ui_text(170, 315, "CONNECTION", 0.9f, 0x8EDBFFFFu, 32);
    rsxkit_ui_text_fit(170, 365, status_text, 1.15f, 0xFFFFFFFFu, 1550.0f);
    rsxkit_ui_rect(130, 450, 1660, 400, 0x020817E8u);
    rsxkit_ui_text(170, 480, "RECEIVED TEXT", 0.9f, 0x8EDBFFFFu, 32);
    if (received_text[0])
        rsxkit_ui_text_fit(170, 555, received_text, 1.25f, 0xFFFFFFFFu, 1540.0f);
    else
        rsxkit_ui_text(170, 555, "No message yet. Send UTF-8 text from your phone.", 1.0f, 0xBBD8FFFFu, 80);
    rsxkit_ui_text(160, 930, "PHONE SEND FORMAT: TCP CONNECT, SEND TEXT, THEN NEWLINE", 0.85f, 0xBBD8FFFFu, 96);
    rsxkit_ui_text(160, 985, "X: CLEAR TEXT     O: EXIT TO XMB", 0.85f, 0x8EDBFFFFu, 64);
}

int main(void)
{
    int32_t modes[2] = { VIDEO_RESOLUTION_1080, VIDEO_RESOLUTION_720 };
    rsxkit_config config;
    int rc;
    memset(&config, 0, sizeof(config));
    config.modes = modes;
    config.num_modes = 2;
    ioPadInit(7);
    sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, sysutil_callback, NULL);
    rc = rsxkit_init(&config);
    if (rc != RSXKIT_OK) { ioPadEnd(); return 1; }
    rc = rsxkit_ui_init();
    if (rc != RSXKIT_OK) { rsxkit_shutdown(); ioPadEnd(); return 2; }
    snprintf(status_text, sizeof(status_text), "Graphics ready - preparing network");
    while (running) {
        uint32_t pressed;
        sysUtilCheckCallback();
        pressed = read_buttons();
        if (pressed & 1u) {
            received_text[0] = '\0';
            snprintf(status_text, sizeof(status_text), "Text cleared - listening");
        }
        if (pressed & 2u) running = 0;
        if (listener >= 0) poll_network();
        if (!rsxkit_frame_ready()) continue;
        rsxkit_frame_begin(0x020817u);
        rsxkit_ui_begin(SCREEN_W, SCREEN_H);
        draw_screen();
        rsxkit_ui_end();
        rsxkit_frame_end();
        /* Present the first UI frame before network initialization. This separates
           graphics startup failures from any delay or failure in netInitialize(). */
        if (!network_started) {
            network_started = 1;
            (void)start_server();
        }
    }
    close_client();
    if (listener >= 0) close(listener);
    netDeinitialize();
    rsxkit_finish();
    rsxkit_shutdown();
    ioPadEnd();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    return 0;
}
