/*
 * Checks that a rig's retry count is kept after an open that fails.
 *
 * rig_open() takes the port's retries away while the backend opens the rig, so that a rig that does not answer is
 * found soon, and gives them back once it is open. A Kenwood TS-2000 on a terminal that nothing answers on cannot
 * be opened: its retry count must still be the one set, for the next open and every command after it.
 */

#if defined(_WIN32) || defined(WIN32)

int main(void)
{
    return 77;
}

#else

#define _XOPEN_SOURCE 600

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "hamlib/rig.h"

int main(void)
{
    int terminal = posix_openpt(O_RDWR | O_NOCTTY);
    char retry[16] = "";
    int opened, failures = 0;
    RIG *rig;

    if (terminal < 0 || grantpt(terminal) != 0 || unlockpt(terminal) != 0)
    {
        printf("SKIP: no pseudo terminal\n");
        return 77;
    }

    rig_set_debug(RIG_DEBUG_NONE);
    rig = rig_init(RIG_MODEL_TS2000);

    if (rig == NULL)
    {
        printf("FAIL: rig_init\n");
        return 1;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), ptsname(terminal));
    rig_set_conf(rig, rig_token_lookup(rig, "retry"), "3");
    rig_set_conf(rig, rig_token_lookup(rig, "timeout"), "100");

    // Nothing answers on the terminal, so the backend's open fails
    opened = rig_open(rig);

    if (opened == RIG_OK)
    {
        printf("FAIL: a rig that answers nothing was opened\n");
        failures++;
        rig_close(rig);
    }

    rig_get_conf2(rig, rig_token_lookup(rig, "retry"), retry, sizeof(retry));

    if (strcmp(retry, "3") == 0)
    {
        printf("PASS: the retry count is 3 after a failed open\n");
    }
    else
    {
        printf("FAIL: the retry count is '%s' after a failed open, want 3\n", retry);
        failures++;
    }

    rig_cleanup(rig);
    close(terminal);
    return failures == 0 ? 0 : 1;
}

#endif
