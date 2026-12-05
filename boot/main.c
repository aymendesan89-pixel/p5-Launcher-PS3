#include <ppu-lv2.h>
#include <stdio.h>
#include <unistd.h>
#include <sys/process.h>
#include <sysmodule/sysmodule.h>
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
    int rc;
    (void)argc;
    (void)argv;

    rc = sysModuleLoad(SYSMODULE_SYSUTIL);
    if (rc != SYSMODULE_OK && rc != SYSMODULE_ERR_DUPLICATE)
        return 10;

    msgType type = (msgType)(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_OK);
    rc = msgDialogOpen2(type,
        "BOOT TEST OK. SYSUTIL loaded and the PS3 application reached the system dialog.",
        on_dialog, NULL, NULL);
    if (rc != 0) {
        sysModuleUnload(SYSMODULE_SYSUTIL);
        return 20;
    }

    while (!finished) {
        sysUtilCheckCallback();
        usleep(10000);
    }
    msgDialogAbort();
    sysModuleUnload(SYSMODULE_SYSUTIL);
    return 0;
}
