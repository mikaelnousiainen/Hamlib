/*
 * Opens an ATS-Mini emulated on a pty that sends part of a monitor line and
 * then stops or hangs up, or sends 400 bytes with no newline, and checks that
 * the open ends with an error in a bounded time.
 *
 * ats_mini_open() takes a byte from the radio as a sign that it is in its
 * monitor mode, and reads the rest of the line before switching the mode off.
 * That read must end when the radio stops sending, sends no newline or hangs
 * up, where an unbounded one keeps the open going forever.
 */

#if defined(_WIN32) || defined(WIN32)

int main(void)
{
    return 77;
}

#else

#define _XOPEN_SOURCE 600

#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "hamlib/rig.h"

/* How long an open may take before the test fails: the backend waits 1 s for
 * the radio before it reads, and gives up on a silent radio after 200 failed
 * reads, about 2 s */
#define OPEN_LIMIT_S 15

/* An open of an ATS-Mini whose radio sends the bytes given once the open has
 * flushed the port, then nothing, and the error the open must end with. A
 * radio that hangs up closes the pty 1.5 s after it has sent, while the open
 * reads the line, as a USB serial port leaving the bus hangs up. */
struct open_case
{
    const char *description;
    const char *bytes;
    size_t length;
    int expected;
    int hangs_up;
};

static int expect(int condition, const char *description)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    return condition ? 0 : 1;
}

static void open_never_ended(int sig)
{
    static const char message[] = "FAIL: the open did not end\n";

    (void)sig;

    if (write(STDOUT_FILENO, message, sizeof(message) - 1) < 0)
    {
        _exit(2);
    }

    _exit(1);
}

/* The radio, holding the pty open until the open it sends to has ended */
static pid_t radio_sends(int master, const struct open_case *open_case)
{
    pid_t tester = getpid();
    pid_t pid = fork();

    if (pid == 0)
    {
        usleep(500 * 1000);

        if (write(master, open_case->bytes, open_case->length)
                != (ssize_t)open_case->length)
        {
            _exit(1);
        }

        if (open_case->hangs_up)
        {
            usleep(1500 * 1000);
            _exit(0);
        }

        while (getppid() == tester)
        {
            sleep(1);
        }

        _exit(0);
    }

    return pid;
}

/* Opens an ATS-Mini on a pty whose radio sends as the case says, and checks
 * that the open fails with the error expected */
static int open_with_radio(const struct open_case *open_case)
{
    const char *slave_name;
    int master, status, failures = 0;
    pid_t radio;
    RIG *rig;

    master = posix_openpt(O_RDWR | O_NOCTTY);

    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0
            || (slave_name = ptsname(master)) == NULL)
    {
        return expect(0, "open a pty");
    }

    rig = rig_init(RIG_MODEL_ATS_MINI);

    if (rig == NULL)
    {
        close(master);
        return expect(0, "initialize the ATS-Mini backend");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), slave_name);

    radio = radio_sends(master, open_case);
    // The radio holds the pty's master alone, so that it hangs up as the radio ends
    close(master);

    if (radio < 0)
    {
        rig_cleanup(rig);
        return expect(0, "start the emulated radio");
    }

    signal(SIGALRM, open_never_ended);
    alarm(OPEN_LIMIT_S);
    status = rig_open(rig);
    alarm(0);

    printf("rig_open() returned %d\n", status);
    failures += expect(status == open_case->expected,
                       "the open ends with the error expected");

    kill(radio, SIGKILL);
    waitpid(radio, NULL, 0);
    rig_cleanup(rig);

    return failures;
}

/* Runs a case in a process of its own, so that an open that never ends fails
 * that case alone */
static int run_case(const struct open_case *open_case)
{
    int status;
    pid_t tester;

    printf("%s\n", open_case->description);
    fflush(stdout);

    tester = fork();

    if (tester == 0)
    {
        _exit(open_with_radio(open_case) ? 1 : 0);
    }

    if (tester < 0 || waitpid(tester, &status, 0) != tester)
    {
        return expect(0, "run the case");
    }

    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}

int main(void)
{
    static const char part_of_a_line[] = "7074.000,";
    static char long_line[400];
    const struct open_case cases[] =
    {
        {
            "A radio that stops sending in the middle of a line",
            part_of_a_line, sizeof(part_of_a_line) - 1, -RIG_ETIMEOUT, 0
        },
        {
            "A radio that sends 400 bytes with no newline",
            long_line, sizeof(long_line), -RIG_EPROTO, 0
        },
        {
            "A radio whose port hangs up in the middle of a line",
            part_of_a_line, sizeof(part_of_a_line) - 1, -RIG_EIO, 1
        },
    };
    int probe, failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    probe = posix_openpt(O_RDWR | O_NOCTTY);

    if (probe < 0)
    {
        printf("SKIP: no pseudo terminal\n");
        return 77;
    }

    close(probe);
    memset(long_line, 'x', sizeof(long_line));

    for (size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        failures += run_case(&cases[i]);
    }

    return failures ? 1 : 0;
}

#endif
