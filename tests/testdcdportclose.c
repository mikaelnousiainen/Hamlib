/*
 * Opens dummy rigs whose DCD is read from a serial port of its own, and checks
 * that closing that port, or failing to open it, leaves descriptor 0 open.
 *
 * rig_open() opens a PTT or DCD port of the rig's own with ser_open(), which
 * sets up none of the port's synchronous data pipes, so their descriptors are
 * 0, as rig_init() allocated the port. Closing such a port with port_close()
 * closes those pipes too: descriptor 0, the program's standard input or
 * whatever has that number then. Each case puts /dev/null on descriptor 0 and
 * checks that it is still open afterwards. A PTT port of its own is closed the
 * same way, but is not opened here: rig_open() sets its RTS and DTR, which a
 * pty does not have.
 */

#if defined(_WIN32) || defined(WIN32)

int main(void)
{
    return 77;
}

#else

#define _XOPEN_SOURCE 600

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "hamlib/rig.h"

static int expect(int condition, const char *description)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    return condition ? 0 : 1;
}

/* Puts /dev/null on descriptor 0, where the program's standard input was */
static int null_on_descriptor_0(void)
{
    int fd = open("/dev/null", O_RDONLY);

    if (fd < 0)
    {
        return -1;
    }

    if (fd != 0)
    {
        int moved = dup2(fd, 0);

        close(fd);

        if (moved != 0)
        {
            return -1;
        }
    }

    return 0;
}

static int descriptor_0_open(void)
{
    return fcntl(0, F_GETFD) != -1;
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

/* A pty for the DCD port: its master, which the test holds, and its slave's
 * name and device */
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

/* A rig of the model given with its DCD read from the CTS line of the port
 * named */
static RIG *rig_with_dcd_port(rig_model_t model, const char *pathname)
{
    RIG *rig = rig_init(model);

    if (rig == NULL)
    {
        return NULL;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "dcd_type"), "CTS");
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_pathname"), pathname);

    return rig;
}

/* The DCD port is opened with the rig and closed with it */
static int dcd_port_closed(void)
{
    struct pty dcd;
    RIG *rig;
    int failures = 0;

    printf("DCD from CTS of a port of its own, opened and closed\n");

    if (null_on_descriptor_0() != 0 || pty_open(&dcd) != 0)
    {
        return expect(0, "put /dev/null on descriptor 0 and open a pty for the DCD port");
    }

    rig = rig_with_dcd_port(RIG_MODEL_DUMMY, dcd.name);

    if (rig == NULL)
    {
        close(dcd.master);
        return expect(0, "initialize the dummy rig");
    }

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(dcd.device) == 1, "rig_open() opens the DCD port");
    failures += expect(rig_close(rig) == RIG_OK, "the rig closes");
    failures += expect(descriptors_of(dcd.device) == 0, "rig_close() closes the DCD port");
    failures += expect(descriptor_0_open(), "rig_close() leaves descriptor 0 open");

    rig_cleanup(rig);
    close(dcd.master);

    return failures;
}

/* The DCD port cannot be opened, so the rig's open fails: a Kenwood TS-2000 on
 * a pty, whose own port is open when the DCD's open fails, as the dummy rig
 * has no port descriptor */
static int dcd_port_missing(void)
{
    struct pty cat;
    RIG *rig;
    int failures = 0, status;

    printf("DCD from CTS of a port of its own that does not exist\n");

    if (null_on_descriptor_0() != 0 || pty_open(&cat) != 0)
    {
        return expect(0, "put /dev/null on descriptor 0 and open a pty for the rig's port");
    }

    rig = rig_with_dcd_port(RIG_MODEL_TS2000, "/nonexistent/testdcdportclose");

    if (rig == NULL)
    {
        close(cat.master);
        return expect(0, "initialize the TS-2000");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), cat.name);

    status = rig_open(rig);
    printf("rig_open() returned %d\n", status);
    failures += expect(status == -RIG_EIO, "the open fails, the DCD port missing");
    failures += expect(descriptors_of(cat.device) == 0, "the failed open closes the rig's port");
    failures += expect(descriptor_0_open(), "the failed open leaves descriptor 0 open");

    rig_cleanup(rig);
    close(cat.master);

    return failures;
}

int main(void)
{
    int failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    failures += dcd_port_closed();
    failures += dcd_port_missing();

    return failures ? 1 : 0;
}

#endif
