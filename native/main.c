#include <stdint.h>
#include <unistd.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>

/*
 * Initial native PS3 application.
 * This version uses the actual PSL1GHT pad.h type names:
 * padInfo2, port_status, and padData.
 * It currently checks controller input and handles the system exit callback.
 * Graphical rendering and game launching are not implemented yet.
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

    if (ioPadInit(7) != 0) {
        return 1;
    }

    sysUtilRegisterCallback(0, sysutil_callback, NULL);

    while (running) {
        padInfo2 pad_info;

        if (ioPadGetInfo2(&pad_info) == 0) {
            for (uint32_t port = 0; port < MAX_PORT_NUM; ++port) {
                if ((pad_info.port_status[port] & 1u) != 0u) {
                    padData pad_data;
                    if (ioPadGetData(port, &pad_data) == 0) {
                        /* Controller data is now read using the PSL1GHT API.
                         * Dashboard navigation will be added in the next stage.
                         */
                        (void)pad_data;
                    }
                }
            }
        }

        sysUtilCheckCallback();
        usleep(10000);
    }

    sysUtilUnregisterCallback(0);
    ioPadEnd();
    return 0;
}
