/*
 * Opens a Green Heron RT-21 rotator with a second serial port, for its
 * elevation, and checks that no descriptor of either port is left open when
 * the second port cannot be opened, or once the rotator is closed.
 *
 * rot_open() opens the RT-21's second port after its first. When the second
 * fails to open, the first must be closed, and rot_close() must close both.
 * serial_open() takes a port for the program's use alone (TIOCEXCL), so a port
 * left open makes every later open of it fail as busy for as long as the
 * program runs.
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
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "hamlib/rotator.h"
#include "hamlib/port.h"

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

/* A pty for a port: its master, which the test holds, and its slave's name
 * and device. Nothing answers on it. */
struct pty
{
    int master;
    char name[256];
    dev_t device;
};

static int pty_open(struct pty *pty)
{
    const char *name;
    struct stat st;

    pty->master = posix_openpt(O_RDWR | O_NOCTTY);

    if (pty->master < 0 || grantpt(pty->master) < 0 || unlockpt(pty->master) < 0
            || (name = ptsname(pty->master)) == NULL || stat(name, &st) != 0)
    {
        if (pty->master >= 0)
        {
            close(pty->master);
        }

        return -1;
    }

    snprintf(pty->name, sizeof(pty->name), "%s", name);
    pty->device = st.st_rdev;

    return 0;
}

/* An RT-21 on the two ports named */
static ROT *rt21_on(const char *first, const char *second)
{
    ROT *rot = rot_init(ROT_MODEL_RT21);

    if (rot == NULL)
    {
        return NULL;
    }

    rot_set_conf(rot, rot_token_lookup(rot, "rot_pathname"), first);
    snprintf(ROTPORT2(rot)->pathname, HAMLIB_FILPATHLEN, "%s", second);

    return rot;
}

/* The second port does not exist */
static int second_port_missing(void)
{
    struct pty first;
    ROT *rot;
    int status, failures = 0;

    printf("An RT-21 whose second port cannot be opened\n");

    if (pty_open(&first) != 0)
    {
        return expect(0, "open a pty for the first port");
    }

    rot = rt21_on(first.name, "/nonexistent/hamlib-testrotopenclose-elevation");

    if (rot == NULL)
    {
        close(first.master);
        return expect(0, "initialize the RT-21 backend");
    }

    status = rot_open(rot);
    printf("rot_open() returned %d\n", status);
    failures += expect(status != RIG_OK, "the open fails");
    failures += expect(descriptors_of(first.device) == 0,
                       "the failed open leaves no descriptor of the first port open");

    rot_cleanup(rot);
    close(first.master);

    return failures;
}

/* Both ports open, then the rotator is closed */
static int both_ports_closed(void)
{
    struct pty first, second;
    ROT *rot;
    int status, failures = 0;

    printf("An RT-21 opened on both ports and closed\n");

    if (pty_open(&first) != 0 || pty_open(&second) != 0)
    {
        return expect(0, "open a pty for each port");
    }

    rot = rt21_on(first.name, second.name);

    if (rot == NULL)
    {
        close(first.master);
        close(second.master);
        return expect(0, "initialize the RT-21 backend");
    }

    status = rot_open(rot);
    printf("rot_open() returned %d\n", status);
    failures += expect(status == RIG_OK, "the rotator opens");
    failures += expect(descriptors_of(second.device) == 1, "its second port is open");

    status = rot_close(rot);
    printf("rot_close() returned %d\n", status);
    failures += expect(descriptors_of(first.device) == 0,
                       "the close leaves no descriptor of the first port open");
    failures += expect(descriptors_of(second.device) == 0,
                       "the close leaves no descriptor of the second port open");

    rot_cleanup(rot);
    close(first.master);
    close(second.master);

    return failures;
}

int main(void)
{
    struct pty probe;
    int failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    if (pty_open(&probe) != 0)
    {
        printf("SKIP: no pseudo terminal\n");
        return 77;
    }

    close(probe.master);

    failures += second_port_missing();
    failures += both_ports_closed();

    return failures ? 1 : 0;
}

#endif
