#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>

/*
 * Initial PS3 native starter.
 * This is not yet the graphical launcher and has not been compiled here.
 * Next steps: initialize a supported graphics library, render the UI,
 * enumerate installed content through documented PS3 APIs, then test on hardware.
 */

static volatile int running = 1;

static void sysutil_callback(uint64_t status, uint64_t param, void *userdata)
{
    (void)param;
    (void)userdata;
    if (status == SYSUTIL_EXIT_GAME) {
        running = 0;
    }
}

int main(int argc, char **argv)
{
    (void)argc;
    (void)argv;

    sysUtilRegisterCallback(0, sysutil_callback, NULL);
    ioPadInit(7);

    while (running) {
        ioPadInfo2 pad_info;
        if (ioPadGetInfo2(&pad_info) == 0) {
            for (int i = 0; i < 7; ++i) {
                if (pad_info.status[i]) {
                    ioPadData pad_data;
                    if (ioPadGetData(i, &pad_data) == 0) {
                        /* Controller input is detected here.
                         * UI rendering and navigation are not implemented yet.
                         */
                    }
                }
            }
        }

        sysUtilCheckCallback();
        usleep(10000);
    }

    ioPadEnd();
    return 0;
}