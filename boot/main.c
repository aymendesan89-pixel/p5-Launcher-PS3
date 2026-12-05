#include <ppu-lv2.h>
#include <unistd.h>
#include <sysutil/msg.h>
#include <sysutil/sysutil.h>

/*
 * Keep this diagnostic intentionally close to the upstream PSL1GHT
 * msgdialog sample: SYSUTIL callbacks are registered before opening
 * the dialog, and no manual sysModuleLoad call is made.
 */
static volatile int dialog_finished = 0;
static volatile int exit_requested = 0;

static void dialog_callback(msgButton button, void *userdata) {
    (void)button;
    (void)userdata;
    dialog_finished = 1;
}

static void system_callback(u64 status, u64 param, void *userdata) {
    (void)param;
    (void)userdata;
    if (status == SYSUTIL_EXIT_GAME)
        exit_requested = 1;
}

int main(int argc, char **argv) {
    int rc;
    msgType type = (msgType)(MSG_DIALOG_NORMAL | MSG_DIALOG_BTN_OK);
    (void)argc;
    (void)argv;

    rc = sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0, system_callback, NULL);
    if (rc != SYSUTIL_OK)
        return 10;

    rc = msgDialogOpen2(type,
        "BOOT TEST OK. PSL1GHT SYSUTIL dialog is running.",
        dialog_callback, NULL, NULL);
    if (rc != 0) {
        sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
        return 20;
    }

    while (!dialog_finished && !exit_requested) {
        sysUtilCheckCallback();
        usleep(10000);
    }

    msgDialogAbort();
    sysUtilUnregisterCallback(SYSUTIL_EVENT_SLOT0);
    return 0;
}
