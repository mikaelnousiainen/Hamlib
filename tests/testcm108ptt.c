/*
 * Opens a Kenwood TS-2000 on a pty with its PTT on a CM108 that is not there,
 * and checks that the PTT's set-up leaves the rig's own port as it was given
 * and keys the PTT's GPIO bit: its default, 2, or the one ptt_bitnum sets.
 *
 * The rig's port and the PTT's are two ports. rig_open() must open the PTT on
 * the path ptt_pathname gives, and leave the rig's path alone, which the next
 * open of the rig, as rigctld makes after errors, opens again; ptt_bitnum is
 * the PTT port's, and must not change the rig's serial speed.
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

#define MISSING_CM108 "/nonexistent/hamlib-testcm108ptt-hidraw"

static int expect(int condition, const char *description)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    return condition ? 0 : 1;
}

/* The value of the rig's configuration parameter given */
static const char *conf_of(RIG *rig, const char *name, char *value, size_t length)
{
    memset(value, 0, length);
    rig_get_conf2(rig, rig_token_lookup(rig, name), value, (int) length);
    return value;
}

/* Opens the TS-2000 on the pty given, its PTT on the missing CM108 and its
 * GPIO bit set by ptt_bitnum when bitnum is not NULL, and checks the ports */
static int open_with_cm108_ptt(const char *pty_name, const char *bitnum,
                               const char *expected_bitnum)
{
    char speed_before[64], speed_after[64], path[HAMLIB_FILPATHLEN], value[64];
    RIG *rig = rig_init(RIG_MODEL_TS2000);
    int failures = 0, status;

    if (rig == NULL)
    {
        return expect(0, "initialize the TS-2000 backend");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), pty_name);
    conf_of(rig, "serial_speed", speed_before, sizeof(speed_before));
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_type"), "CM108");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_pathname"), MISSING_CM108);

    if (bitnum != NULL)
    {
        rig_set_conf(rig, rig_token_lookup(rig, "ptt_bitnum"), bitnum);
    }

    conf_of(rig, "serial_speed", speed_after, sizeof(speed_after));
    printf("serial_speed %s, then %s\n", speed_before, speed_after);
    failures += expect(strcmp(speed_before, speed_after) == 0,
                       "the PTT's settings leave the rig's serial speed as it was");

    status = rig_open(rig);
    printf("rig_open() returned %d\n", status);
    failures += expect(status == -RIG_EIO, "the open fails on the missing CM108");

    conf_of(rig, "rig_pathname", path, sizeof(path));
    printf("rig_pathname %s\n", path);
    failures += expect(strcmp(path, pty_name) == 0,
                       "the rig's port path is the one given");

    conf_of(rig, "ptt_bitnum", value, sizeof(value));
    printf("ptt_bitnum %s\n", value);
    failures += expect(strcmp(value, expected_bitnum) == 0,
                       "the PTT keys the GPIO bit expected");

    rig_cleanup(rig);

    return failures;
}

int main(void)
{
    const char *name;
    int master, failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    master = posix_openpt(O_RDWR | O_NOCTTY);

    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0
            || (name = ptsname(master)) == NULL)
    {
        printf("SKIP: no pseudo terminal\n");
        return 77;
    }

    printf("A TS-2000 with its PTT on a CM108, its GPIO bit the default\n");
    failures += open_with_cm108_ptt(name, NULL, "2");
    printf("A TS-2000 with its PTT on a CM108, its GPIO bit set to 3\n");
    failures += open_with_cm108_ptt(name, "3", "3");

    close(master);

    return failures ? 1 : 0;
}

#endif
