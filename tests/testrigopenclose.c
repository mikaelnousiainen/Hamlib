/*
 * Opens rigs whose open fails after their DCD port, a serial port of its own,
 * is open, and checks that the failed open leaves no descriptor of it open.
 *
 * rig_open() opens the PTT and DCD ports after the rig's port. When a later
 * step fails (a PTT port that cannot be opened, the backend's own open, or a
 * thread of the rig's that cannot be started), it must close them as well as
 * the rig's port. The DCD's serial port is opened for the program's use alone
 * (TIOCEXCL), so one left open makes every later open of it fail as busy for
 * as long as the program runs.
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
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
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

/* A rig of the model given with its DCD read from a pty's DSR line */
static RIG *rig_with_dcd_port(rig_model_t model, const struct pty *dcd)
{
    RIG *rig = rig_init(model);

    if (rig == NULL)
    {
        return NULL;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "dcd_type"), "DSR");
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_pathname"), dcd->name);

    return rig;
}

/* Checks what the failed open of the rig left */
static int check_failed_open(RIG *rig, const struct pty *dcd, int expected)
{
    int failures = 0;
    int status = rig_open(rig);

    printf("rig_open() returned %d\n", status);
    failures += expect(status == expected, "the open fails as expected");
    failures += expect(descriptors_of(dcd->device) == 0,
                       "the failed open leaves no descriptor of the DCD port open");

    return failures;
}

/* The PTT, a parallel port, cannot be opened; the DCD port was opened */
static int ptt_port_missing(const struct pty *dcd)
{
    RIG *rig = rig_with_dcd_port(RIG_MODEL_DUMMY, dcd);
    int failures;

    if (rig == NULL)
    {
        return expect(0, "initialize the dummy rig");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "ptt_type"), "Parallel");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_pathname"),
                 "/nonexistent/hamlib-testrigopenclose-parport");

    failures = check_failed_open(rig, dcd, -RIG_EIO);
    rig_cleanup(rig);

    return failures;
}

/* The backend's own open fails: a Kenwood TS-2000 that answers nothing */
static int backend_open_fails(const struct pty *dcd)
{
    struct pty port;
    RIG *rig;
    int failures;

    if (pty_open(&port) != 0)
    {
        return expect(0, "open a pty for the rig's port");
    }

    rig = rig_with_dcd_port(RIG_MODEL_TS2000, dcd);

    if (rig == NULL)
    {
        close(port.master);
        return expect(0, "initialize the TS-2000 backend");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), port.name);
    rig_set_conf(rig, rig_token_lookup(rig, "timeout"), "100");

    failures = check_failed_open(rig, dcd, -RIG_ETIMEOUT);
    failures += expect(descriptors_of(port.device) == 0,
                       "the failed open leaves no descriptor of the rig's port open");

    rig_cleanup(rig);
    close(port.master);

    return failures;
}

#ifdef RLIMIT_NPROC

static void *thread_returns(void *arg)
{
    return arg;
}

/* Whether a thread can be started: 0 if not, 1 if it can */
static int thread_starts(void)
{
    pthread_t thread;

    if (pthread_create(&thread, NULL, thread_returns, NULL) != 0)
    {
        return 0;
    }

    pthread_join(thread, NULL);

    return 1;
}

/* The rig's Morse data handler, its thread, cannot be started: the process
 * may start no more threads (RLIMIT_NPROC), a limit that binds a user other
 * than root on Linux */
static int thread_cannot_start(const struct pty *dcd)
{
    struct rlimit saved, limited;
    struct pty next_dcd;
    RIG *rig;
    int failures, reopened;

    if (getrlimit(RLIMIT_NPROC, &saved) != 0)
    {
        printf("SKIP: no limit on the number of processes\n");
        return 0;
    }

    limited = saved;
    limited.rlim_cur = 0;

    if (setrlimit(RLIMIT_NPROC, &limited) != 0 || thread_starts())
    {
        setrlimit(RLIMIT_NPROC, &saved);
        printf("SKIP: this process starts threads past its process limit\n");
        return 0;
    }

    setrlimit(RLIMIT_NPROC, &saved);

    rig = rig_with_dcd_port(RIG_MODEL_DUMMY, dcd);

    if (rig == NULL)
    {
        return expect(0, "initialize the dummy rig");
    }

    setrlimit(RLIMIT_NPROC, &limited);
    failures = check_failed_open(rig, dcd, -RIG_EINTERNAL);
    setrlimit(RLIMIT_NPROC, &saved);

    // On a DCD port of its own, the first one's pty keeping its exclusive use
    if (pty_open(&next_dcd) != 0)
    {
        rig_cleanup(rig);
        return failures + expect(0, "open a pty for the next open's DCD port");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "dcd_pathname"), next_dcd.name);
    reopened = rig_open(rig);
    printf("rig_open() again returned %d\n", reopened);
    failures += expect(reopened == RIG_OK,
                       "the rig is left closed: it opens again once the thread can start");

    rig_cleanup(rig);
    close(next_dcd.master);

    return failures;
}

#else

/* The process cannot be held to no more threads here */
static int thread_cannot_start(const struct pty *dcd)
{
    (void) dcd;
    printf("SKIP: no limit on the number of processes\n");
    return 0;
}

#endif

/* Runs a case with a DCD port of its own: a pty keeps its exclusive use
 * after its last close while its master is open, so no case can open the
 * DCD port of another */
static int run_case(int (*run)(const struct pty *dcd), const char *description)
{
    struct pty dcd;
    int failures;

    printf("%s\n", description);

    if (pty_open(&dcd) != 0)
    {
        return expect(0, "open a pty for the DCD port");
    }

    failures = run(&dcd);
    close(dcd.master);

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

    failures += run_case(ptt_port_missing, "A dummy rig whose PTT port cannot be opened");
    failures += run_case(backend_open_fails, "A Kenwood TS-2000 that answers nothing");
    failures += run_case(thread_cannot_start,
                         "A dummy rig whose Morse data handler cannot be started");

    return failures ? 1 : 0;
}

#endif
