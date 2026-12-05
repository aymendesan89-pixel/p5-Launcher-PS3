#include <ppu-lv2.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/process.h>
#include <sysutil/sysutil.h>
#include <sysutil/msg.h>

SYS_PROCESS_PARAM(1001, 0x100000);

static volatile int finished = 0;
static void on_dialog(msgButton button, void *userdata) {
    (void)button;
    (void)userdata;
    finished = 1;
}

int main(int argc, char **argv) {
    (void)argc;
    (void)argv;
    msgType type = (msgType)(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_OK);
    int rc = msgDialogOpen2(type,
        "BOOT TEST OK. The PS3 application started and reached the system dialog.",
        on_dialog, NULL, NULL);
    if (rc != 0) return 10;
    while (!finished) {
        sysUtilCheckCallback();
        usleep(10000);
    }
    msgDialogAbort();
    return 0;
}
