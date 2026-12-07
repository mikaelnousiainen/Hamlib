/*
 * Opens an FT-897D whose serial port refuses the RTS or DTR setting asked
 * for, and checks that the failed open leaves no descriptor of the port open.
 *
 * port_open() returned the error of setting RTS or DTR without closing the
 * port serial_open() had just opened for its own use alone (TIOCEXCL). The
 * descriptor was lost and held the port for as long as the program ran, and
 * every later open of the port was refused as busy (EBUSY). A USB serial
 * bridge that is leaving the bus fails the request with EIO; a pty, which has
 * no modem control lines, fails it with ENOTTY.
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
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "hamlib/rig.h"

static int expect(int condition, const char *description)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    return condition ? 0 : 1;
}

/* How many of the process's descriptors are open on the device given */
static int descriptors_of(dev_t device)
{
    long max = sysconf(_SC_OPEN_MAX);
    int count = 0;

    if (max < 0 || max > 4096)
    {
        max = 4096;
    }

    for (int fd = 0; fd < max; fd++)
    {
        struct stat st;

        if (fstat(fd, &st) == 0 && S_ISCHR(st.st_mode) && st.st_rdev == device)
        {
            count++;
        }
    }

    return count;
}

/* Whether this system's ptys refuse a modem control line setting, as Linux's
 * do with ENOTTY: 1 if they refuse it; 0 if they take it, so that no pty can
 * stand in for a port that refuses it; -1 if there is no pty */
static int pty_refuses_modem_lines(void)
{
    int master = posix_openpt(O_RDWR | O_NOCTTY);
    const char *slave_name;
    int lines = TIOCM_RTS;
    int slave, refused;

    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0
            || (slave_name = ptsname(master)) == NULL
            || (slave = open(slave_name, O_RDWR | O_NOCTTY)) < 0)
    {
        if (master >= 0)
        {
            close(master);
        }

        return -1;
    }

    refused = ioctl(slave, TIOCMBIC, &lines) < 0;
    close(slave);
    close(master);

    return refused;
}

/* Opens the rig with the control line setting given, which the pty refuses,
 * and checks what the failed open leaves */
static int open_refused(const char *setting, const char *description)
{
    const char *slave_name;
    struct stat slave;
    int master, status;
    int failures = 0;
    RIG *rig;

    printf("%s\n", description);

    master = posix_openpt(O_RDWR | O_NOCTTY);

    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0
            || (slave_name = ptsname(master)) == NULL
            || stat(slave_name, &slave) != 0)
    {
        perror("posix_openpt");
        return 1;
    }

    rig = rig_init(RIG_MODEL_FT897D);

    if (rig == NULL)
    {
        printf("FAIL: initialize the FT-897D backend\n");
        close(master);
        return 1;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), slave_name);
    rig_set_conf(rig, rig_token_lookup(rig, setting), "OFF");

    status = rig_open(rig);
    printf("rig_open() returned %d\n", status);
    failures += expect(status == -RIG_EIO,
                       "the open fails with an I/O error, the port refusing the setting");
    failures += expect(descriptors_of(slave.st_rdev) == 0,
                       "the failed open leaves no descriptor of the port open");

    rig_cleanup(rig);
    close(master);

    return failures;
}

int main(void)
{
    int failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    switch (pty_refuses_modem_lines())
    {
    case -1:
        printf("SKIP: no pseudo terminal\n");
        return 77;

    case 0:
        printf("SKIP: this system's pseudo terminals take RTS and DTR settings\n");
        return 77;

    default:
        break;
    }

    failures += open_refused("rts_state", "RTS off asked for, the port refusing it");
    failures += open_refused("dtr_state", "DTR off asked for, the port refusing it");

    return failures ? 1 : 0;
}

#endif
