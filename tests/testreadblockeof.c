/*
 * Reads an emulated FT-897D's frequency after its serial port has hung up, as
 * a port does when the rig's USB serial bridge leaves the bus.
 *
 * A terminal that has hung up stays readable, and each read of it returns no
 * data: end of file. read_block() took the readable port to mean data was on
 * its way, read nothing and waited again, so it never reached the port's
 * timeout and never returned. In rigctld, the client thread making the call
 * held the daemon's lock for good, and rigctld, which waits for its clients
 * as it stops, never ended on SIGINT.
 *
 * The rig is opened and its frequency read; then the emulator ends, which
 * hangs the port up. The next read must fail with an I/O error within the
 * time limit.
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

#define CAT_COMMAND_LENGTH 5

/* The read after the hang-up fails at once; the limit only ends a test that
 * would otherwise wait for ever */
#define READ_TIME_LIMIT_S 10

/* 14.074000 MHz as four BCD bytes in 10 Hz units, then the mode, USB */
static const unsigned char frequency_and_mode[5] = { 0x01, 0x40, 0x74, 0x00, 0x01 };

static pid_t emulator;

static int expect(int condition, const char *description)
{
    printf("%s: %s\n", condition ? "PASS" : "FAIL", description);
    return condition ? 0 : 1;
}

/* Answers the FT-897D's five-byte CAT commands that reading its frequency
 * sends: the frequency and mode, and the EEPROM byte that holds the narrow
 * filter setting */
static int emulate(int fd)
{
    unsigned char command[CAT_COMMAND_LENGTH];
    static const unsigned char eeprom[2] = { 0x00, 0x00 };
    int len = 0;

    for (;;)
    {
        if (read(fd, &command[len], 1) != 1)
        {
            return 0;
        }

        if (++len < CAT_COMMAND_LENGTH)
        {
            continue;
        }

        len = 0;

        switch (command[4])
        {
        case 0x03: /* read the frequency and mode */
            if (write(fd, frequency_and_mode, sizeof(frequency_and_mode))
                    != sizeof(frequency_and_mode))
            {
                return 2;
            }

            break;

        case 0xbb: /* read the EEPROM */
            if (write(fd, eeprom, sizeof(eeprom)) != sizeof(eeprom))
            {
                return 2;
            }

            break;

        default:
            break;
        }
    }
}

static void give_up(int sig)
{
    static const char message[] = "FAIL: rig_get_freq() did not return within "
                                  "the time limit after the port hung up\n";
    (void)sig;

    if (write(STDOUT_FILENO, message, sizeof(message) - 1) < 0) {}

    kill(emulator, SIGKILL);
    _exit(1);
}

int main(void)
{
    const char *slave_name;
    int master;
    RIG *rig;
    freq_t freq = 0;
    int status;
    int failures = 0;

    /* Each line out before give_up() ends the test */
    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);
    signal(SIGALRM, give_up);

    master = posix_openpt(O_RDWR | O_NOCTTY);

    if (master < 0 || grantpt(master) < 0 || unlockpt(master) < 0
            || (slave_name = ptsname(master)) == NULL)
    {
        printf("SKIP: no pseudo terminal\n");
        return 77;
    }

    emulator = fork();

    if (emulator < 0)
    {
        perror("fork");
        return 1;
    }

    if (emulator == 0)
    {
        _exit(emulate(master));
    }

    /* The emulator holds the pty's only master, so the port hangs up as it ends */
    close(master);

    rig = rig_init(RIG_MODEL_FT897D);

    if (rig == NULL)
    {
        printf("FAIL: initialize the FT-897D backend\n");
        kill(emulator, SIGKILL);
        waitpid(emulator, NULL, 0);
        return 1;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), slave_name);
    rig_set_cache_timeout_ms(rig, HAMLIB_CACHE_ALL, 0);

    alarm(READ_TIME_LIMIT_S);
    status = rig_open(rig);
    failures += expect(status == RIG_OK, "the rig opens");

    if (status != RIG_OK)
    {
        kill(emulator, SIGKILL);
        waitpid(emulator, NULL, 0);
        rig_cleanup(rig);
        return 1;
    }

    status = rig_get_freq(rig, RIG_VFO_CURR, &freq);
    failures += expect(status == RIG_OK && freq == 14074000,
                       "the rig's frequency reads 14.074 MHz");
    alarm(0);

    /* The rig's USB serial bridge leaves the bus */
    kill(emulator, SIGKILL);
    waitpid(emulator, NULL, 0);
    /* The backend keeps its last answer for a moment */
    usleep(200 * 1000);

    alarm(READ_TIME_LIMIT_S);
    status = rig_get_freq(rig, RIG_VFO_CURR, &freq);
    alarm(0);
    printf("rig_get_freq() after the hang-up returned %d\n", status);
    failures += expect(status == -RIG_EIO,
                       "a read of the port that hung up fails with an I/O error");

    rig_close(rig);
    rig_cleanup(rig);

    return failures ? 1 : 0;
}

#endif
