/*
 * Opens dummy rigs whose PTT is keyed on the RTS or DTR line of a serial port
 * of its own, or whose DCD is read from one, and checks how rig_open(),
 * rig_set_ptt() and rig_close() open and hold it, and how a rig_open() that
 * fails after opening it closes it, and that closing it leaves descriptor 0,
 * which is not the port's, open.
 *
 * With ptt_port_shared=1 a PTT port of its own is opened once, at rig_open(),
 * without exclusive use, so that another program can open it too, as one that
 * keys CW on the line the PTT leaves, and it is held until rig_close(), PTT
 * off included, even with ptt_share; a DCD on that port reads the PTT's
 * descriptor. With dcd_port_shared=1 a DCD port of its own is opened without
 * exclusive use and both its lines are set low. Every open of a serial port
 * raises its RTS and DTR (Linux), which keys a rig wired to key from them: a
 * port opened again at PTT on, or for the DCD beside the PTT, would key the
 * other program's line. By default, with port_shared=1, which shares the
 * rig's own port alone, and with the other port's setting, a PTT or DCD port
 * of its own is the rig's alone (TIOCEXCL) and a DCD port's lines are left as
 * its open left them, as they were, so that a squelch contact powered from one
 * of them keeps its power.
 *
 * The port is a pty, which has no modem control lines: this program keeps
 * them for it. Its ioctl(), open() and close() take the C library's place for
 * the library (ELF symbol interposition): ioctl() answers TIOCMGET, TIOCMSET,
 * TIOCMBIS and TIOCMBIC on the pty, open() raises both lines as it opens the
 * pty and counts the opens, and close() counts a close refused for a
 * descriptor of the pty that was closed already, and a close of descriptor 0,
 * on which each case puts /dev/null. Every open and close, and
 * every other request, TIOCEXCL among them, goes to the kernel. Where the
 * library's calls do not reach them, the test is skipped.
 */

#if defined(_WIN32) || defined(WIN32)

int main(void)
{
    return 77;
}

#else

#define _GNU_SOURCE
/* open() is defined here, which a fortified fcntl.h defines inline */
#undef _FORTIFY_SOURCE

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#include "hamlib/rig.h"
#include "hamlib/port.h"
#include "serial.h"

#if !defined(__linux__) || !defined(__GLIBC__)

int main(void)
{
    printf("SKIP: the pty's modem control lines are kept for the library on Linux with glibc only\n");
    return 77;
}

#else

#include <sys/syscall.h>

/* The pty that stands for the port, the modem control lines this program
 * keeps for it, and how many times it was opened */
static dev_t port_device;
static int port_lines;
static int port_opens;

/* The port's descriptors closed, by number, and how many closes of one of
 * them were refused, as it was closed already: the port closed twice */
static char port_closed[1024];
static int closes_refused;

/* How many times descriptor 0, which no port has, was closed */
static int descriptor_0_closes;

/* Whether the descriptor is open on the pty that stands for the port */
static int on_port(int fd)
{
    struct stat st;

    return port_device != 0 && fd >= 0 && fstat(fd, &st) == 0
           && S_ISCHR(st.st_mode) && st.st_rdev == port_device;
}

/* The C library's ioctl(), for the library and this program alike: the port's
 * modem control lines are kept here, every other request is the kernel's */
int ioctl(int fd, unsigned long request, ...)
{
    va_list arguments;
    void *argument;

    va_start(arguments, request);
    argument = va_arg(arguments, void *);
    va_end(arguments);

    if (on_port(fd))
    {
        int *lines = argument;

        switch (request)
        {
        case TIOCMGET:
            *lines = port_lines;
            return 0;

        case TIOCMSET:
            port_lines = *lines;
            return 0;

        case TIOCMBIS:
            port_lines |= *lines;
            return 0;

        case TIOCMBIC:
            port_lines &= ~*lines;
            return 0;

        default:
            break;
        }
    }

    return (int) syscall(SYS_ioctl, fd, request, argument);
}

/* The C library's open(), for the library and this program alike: an open of
 * the port raises both its lines, as Linux raises a serial port's RTS and DTR
 * at every open, and is counted */
int open(const char *path, int flags, ...)
{
    int mode = 0;
    int fd;

    if ((flags & O_CREAT) != 0 || (flags & O_TMPFILE) == O_TMPFILE)
    {
        va_list arguments;

        va_start(arguments, flags);
        mode = va_arg(arguments, int);
        va_end(arguments);
    }

    fd = (int) syscall(SYS_openat, AT_FDCWD, path, flags | O_LARGEFILE, mode);

    if (fd >= 0 && fd < (int) sizeof(port_closed))
    {
        port_closed[fd] = 0;
    }

    if (on_port(fd))
    {
        port_lines |= TIOCM_RTS | TIOCM_DTR;
        port_opens++;
    }

    return fd;
}

/* The C library's close(), for the library and this program alike: a close of
 * a descriptor the port had, refused as it was closed already, is counted, and
 * so is a close of descriptor 0 */
int close(int fd)
{
    int was_port = on_port(fd);
    int ret = (int) syscall(SYS_close, fd);

    if (fd == 0)
    {
        descriptor_0_closes++;
    }

    if (fd >= 0 && fd < (int) sizeof(port_closed))
    {
        if (was_port)
        {
            port_closed[fd] = 1;
        }
        else if (ret < 0 && errno == EBADF && port_closed[fd])
        {
            closes_refused++;
        }
    }

    return ret;
}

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
 * and device */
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

/* Puts /dev/null on descriptor 0, where the program's standard input was, so
 * that no port has it, and counts its closes from 0 */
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

    descriptor_0_closes = 0;

    return 0;
}

/* Makes the pty the port, which no program has open: its lines low */
static int pty_port_open(struct pty *port)
{
    if (null_on_descriptor_0() != 0 || pty_open(port) != 0)
    {
        return -1;
    }

    port_device = port->device;
    port_lines = 0;
    port_opens = 0;
    memset(port_closed, 0, sizeof(port_closed));
    closes_refused = 0;

    return 0;
}

static void pty_port_close(struct pty *port)
{
    close(port->master);
    port_device = 0;
}

/* Opens the port as another program would, and settles both lines low, as the
 * open raised them: its descriptor, or -1 */
static int open_beside(const struct pty *port)
{
    int both = TIOCM_RTS | TIOCM_DTR;
    int fd = open(port->name, O_RDWR | O_NOCTTY | O_NONBLOCK);

    if (fd >= 0)
    {
        ioctl(fd, TIOCMBIC, &both);
    }

    return fd;
}

/* A dummy rig keyed on the PTT type given, a line of the pty */
static RIG *rig_keyed_on(const struct pty *port, const char *ptt_type)
{
    RIG *rig = rig_init(RIG_MODEL_DUMMY);

    if (rig == NULL)
    {
        return NULL;
    }

    rig_set_conf(rig, rig_token_lookup(rig, "ptt_type"), ptt_type);
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_pathname"), port->name);

    return rig;
}

/* Reads the rig's DCD from the DCD type given, a line of the pty */
static void dcd_read_from(RIG *rig, const struct pty *port, const char *dcd_type)
{
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_type"), dcd_type);
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_pathname"), port->name);
}

/* Whether the library's opens and line requests reach this program's open()
 * and ioctl(): 1 if a pty the library opens is counted, both its lines raised,
 * and a line the library sets is kept here, 0 if not, -1 if there is no pty */
static int library_lines_kept(void)
{
    struct pty probe;
    hamlib_port_t port;
    int kept;

    if (pty_port_open(&probe) != 0)
    {
        return -1;
    }

    memset(&port, 0, sizeof(port));
    snprintf(port.pathname, sizeof(port.pathname), "%s", probe.name);
    port.fd = ser_open(&port);

    if (port.fd < 0)
    {
        pty_port_close(&probe);
        return -1;
    }

    kept = port_opens == 1 && port_lines == (TIOCM_RTS | TIOCM_DTR)
           && ser_set_rts(&port, 0) == RIG_OK && port_lines == TIOCM_DTR;
    ser_close(&port);
    pty_port_close(&probe);

    return kept;
}

/* With ptt_port_shared=1, and ptt_share=1, which frees a PTT port after each
 * PTT off: the port is opened once, at rig_open(), beside another program,
 * which keys the line the PTT leaves, and held until rig_close() */
static int shared_ptt_port(const char *ptt_type, int ptt_line, int other_line)
{
    struct pty port;
    RIG *rig;
    int failures = 0, beside, held, opens;

    printf("PTT on %s, ptt_port_shared=1 and ptt_share=1\n", ptt_type);

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the PTT port");
    }

    rig = rig_keyed_on(&port, ptt_type);

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "ptt_port_shared"), "1");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_share"), "1");

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(port.device) == 1, "rig_open() leaves the PTT port open");
    failures += expect(port_opens == 1, "rig_open() opens it once");
    failures += expect(port_lines == 0, "rig_open() sets both lines low, as its open raised them");

    beside = open_beside(&port);
    failures += expect(beside >= 0, "another program opens the PTT port beside the rig");
    held = beside >= 0 ? 2 : 1;
    opens = port_opens;

    if (beside >= 0)
    {
        // The other program keys its line, as a CW key held down
        ioctl(beside, TIOCMBIS, &other_line);
    }
    else
    {
        port_lines |= other_line;
    }

    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_ON) == RIG_OK, "PTT on");
    failures += expect(port_lines == (ptt_line | other_line),
                       "PTT on raises the PTT line and leaves the other program's line as it is");
    failures += expect(port_opens == opens && descriptors_of(port.device) == held,
                       "PTT on opens the port no more");

    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_OFF) == RIG_OK, "PTT off");
    failures += expect(port_lines == other_line, "PTT off lowers the PTT line alone");
    failures += expect(port_opens == opens && descriptors_of(port.device) == held,
                       "PTT off leaves the port open, ptt_share notwithstanding");

    if (beside >= 0)
    {
        close(beside);
    }

    rig_close(rig);
    failures += expect(descriptors_of(port.device) == 0, "rig_close() closes the PTT port");
    failures += expect(closes_refused == 0, "rig_close() closes it once");
    failures += expect(descriptor_0_closes == 0, "rig_close() leaves descriptor 0 open");

    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

/* With ptt_port_shared=1 and dcd_port_shared=1, the PTT keyed on RTS and the
 * DCD read from CTS of one port of their own, as one radio may hold a port for
 * both: the port is opened once, the DCD reading the PTT's descriptor, as a
 * second open would raise both lines again after rig_open() set them low */
static int ptt_and_dcd_port(void)
{
    struct pty port;
    RIG *rig;
    dcd_t dcd = RIG_DCD_OFF;
    int failures = 0;

    printf("PTT on RTS and DCD from CTS of one port, ptt_port_shared=1 and dcd_port_shared=1\n");

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the PTT and DCD port");
    }

    rig = rig_keyed_on(&port, "RTS");

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    dcd_read_from(rig, &port, "CTS");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_port_shared"), "1");
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_port_shared"), "1");

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(port.device) == 1 && port_opens == 1,
                       "the PTT and the DCD hold the port by one open");
    failures += expect(port_lines == 0, "rig_open() leaves both lines low");

    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_ON) == RIG_OK
                       && port_lines == TIOCM_RTS, "PTT on raises RTS alone");

    // The rig raises CTS, its squelch open
    port_lines |= TIOCM_CTS;
    failures += expect(rig_get_dcd(rig, RIG_VFO_CURR, &dcd) == RIG_OK && dcd == RIG_DCD_ON,
                       "the DCD is read from CTS of the same port");
    port_lines &= ~TIOCM_CTS;

    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_OFF) == RIG_OK
                       && port_lines == 0, "PTT off lowers RTS");

    rig_close(rig);
    failures += expect(descriptors_of(port.device) == 0, "rig_close() closes the port");
    failures += expect(closes_refused == 0, "rig_close() closes it once");

    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

/* With dcd_port_shared=1, the DCD read from CTS of a port of its own: opened
 * once, at rig_open(), which sets both its lines low, as the open raised them
 * and another program may key from them, and held until rig_close() */
static int shared_dcd_port(void)
{
    struct pty port;
    RIG *rig;
    dcd_t dcd = RIG_DCD_OFF;
    int failures = 0, beside;

    printf("DCD from CTS, dcd_port_shared=1\n");

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the DCD port");
    }

    rig = rig_init(RIG_MODEL_DUMMY);

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    dcd_read_from(rig, &port, "CTS");
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_port_shared"), "1");

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(port.device) == 1 && port_opens == 1,
                       "rig_open() opens the DCD port once and holds it");
    failures += expect(port_lines == 0, "rig_open() sets both lines low, as its open raised them");

    beside = open_beside(&port);
    failures += expect(beside >= 0, "another program opens the DCD port beside the rig");

    // The rig raises CTS, its squelch open
    port_lines |= TIOCM_CTS;
    failures += expect(rig_get_dcd(rig, RIG_VFO_CURR, &dcd) == RIG_OK && dcd == RIG_DCD_ON,
                       "the DCD is read from CTS");

    if (beside >= 0)
    {
        close(beside);
    }

    rig_close(rig);
    failures += expect(descriptors_of(port.device) == 0, "rig_close() closes the DCD port");
    failures += expect(closes_refused == 0, "rig_close() closes it once");

    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

/* By default a DCD port of its own is the rig's alone, and rig_open() leaves
 * its lines as its open left them, as it did, so that a squelch contact
 * powered from one of them keeps its power; the setting given, when there is
 * one, set to 1, changes none of it */
static int dcd_port_alone(const char *setting)
{
    struct pty port;
    RIG *rig;
    int failures = 0, beside;

    printf("DCD from CTS, %s%s\n", setting != NULL ? setting : "by default",
           setting != NULL ? "=1 alone" : "");

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the DCD port");
    }

    rig = rig_init(RIG_MODEL_DUMMY);

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    dcd_read_from(rig, &port, "CTS");

    if (setting != NULL)
    {
        rig_set_conf(rig, rig_token_lookup(rig, setting), "1");
    }

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(port.device) == 1 && port_opens == 1,
                       "rig_open() opens the DCD port once and holds it");
    failures += expect(port_lines == (TIOCM_RTS | TIOCM_DTR),
                       "rig_open() leaves its lines as its open left them");

    if (geteuid() == 0)
    {
        printf("SKIP: run as root, whose opens a port's exclusive use does not refuse\n");
    }
    else
    {
        beside = open_beside(&port);
        failures += expect(beside < 0 && errno == EBUSY,
                           "the DCD port is the rig's alone: another program's open is refused");

        if (beside >= 0)
        {
            close(beside);
        }
    }

    rig_close(rig);
    failures += expect(descriptors_of(port.device) == 0, "rig_close() closes the DCD port");

    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

/* With ptt_port_shared=1 and dcd_port_shared=1, the PTT keyed on RTS and the
 * DCD read from CTS of one port of their own, the backend's own open failing
 * after them: a Kenwood TS-2000 that answers nothing. The failed open closes
 * the port, once */
static int failed_open_ptt_and_dcd_port(void)
{
    struct pty cat, port;
    RIG *rig;
    int failures = 0, status;

    printf("PTT on RTS and DCD from CTS of one port, ptt_port_shared=1 and dcd_port_shared=1, the backend's open failing\n");

    if (pty_open(&cat) != 0)
    {
        return expect(0, "open a pty for the rig's port");
    }

    if (pty_port_open(&port) != 0)
    {
        close(cat.master);
        return expect(0, "open a pty for the PTT and DCD port");
    }

    rig = rig_init(RIG_MODEL_TS2000);

    if (rig == NULL)
    {
        pty_port_close(&port);
        close(cat.master);
        return expect(0, "initialize the TS-2000 backend");
    }

    rig_set_conf(rig, rig_token_lookup(rig, "rig_pathname"), cat.name);
    rig_set_conf(rig, rig_token_lookup(rig, "timeout"), "100");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_type"), "RTS");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_pathname"), port.name);
    dcd_read_from(rig, &port, "CTS");
    rig_set_conf(rig, rig_token_lookup(rig, "ptt_port_shared"), "1");
    rig_set_conf(rig, rig_token_lookup(rig, "dcd_port_shared"), "1");

    status = rig_open(rig);
    printf("rig_open() returned %d\n", status);
    failures += expect(status == -RIG_ETIMEOUT, "the backend's open fails");
    failures += expect(port_opens == 1, "the PTT and the DCD held the port by one open");
    failures += expect(descriptors_of(port.device) == 0, "the failed open closes the port");
    failures += expect(closes_refused == 0, "it closes it once");

    rig_cleanup(rig);
    pty_port_close(&port);
    close(cat.master);

    return failures;
}

/* By default the PTT port is the rig's alone, as it was: rig_open() opens it
 * for its own use (TIOCEXCL), sets both lines low and closes it again; the
 * setting given, when there is one, set to 1, changes none of it */
static int ptt_port_alone(const char *setting)
{
    struct pty port;
    RIG *rig;
    int failures = 0, beside;

    printf("PTT on RTS, %s%s\n", setting != NULL ? setting : "by default",
           setting != NULL ? "=1 alone" : "");

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the PTT port");
    }

    rig = rig_keyed_on(&port, "RTS");

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    if (setting != NULL)
    {
        rig_set_conf(rig, rig_token_lookup(rig, setting), "1");
    }

    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");
    failures += expect(descriptors_of(port.device) == 0, "rig_open() closes the PTT port again");
    failures += expect(port_lines == 0, "rig_open() sets both lines low");

    // A pty keeps its exclusive use after its last close while its master is
    // open, so the refusal shows how rig_open() opened it
    if (geteuid() == 0)
    {
        printf("SKIP: run as root, whose opens a port's exclusive use does not refuse\n");
    }
    else
    {
        beside = open_beside(&port);
        failures += expect(beside < 0 && errno == EBUSY,
                           "rig_open() opened the PTT port for its use alone: another program's open is refused");

        if (beside >= 0)
        {
            close(beside);
        }
    }

    rig_close(rig);
    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

/* By default the PTT port is opened again at PTT on and kept until
 * rig_close(), which closes it, and it alone */
static int ptt_port_keyed(void)
{
    struct pty port;
    RIG *rig;
    int failures = 0, held;

    printf("PTT on RTS by default, keyed\n");

    if (pty_port_open(&port) != 0)
    {
        return expect(0, "open a pty for the PTT port");
    }

    rig = rig_keyed_on(&port, "RTS");

    if (rig == NULL)
    {
        pty_port_close(&port);
        return expect(0, "initialize the dummy rig");
    }

    // A pty keeps the exclusive use rig_open() leaves on it after the close,
    // while its master is open, which a real port's last close ends: the test
    // ends it through a descriptor of its own, opened before
    held = open_beside(&port);
    failures += expect(rig_open(rig) == RIG_OK, "the rig opens");

    if (held >= 0)
    {
        ioctl(held, TIOCNXCL);
        close(held);
    }

    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_ON) == RIG_OK, "PTT on");
    failures += expect(rig_set_ptt(rig, RIG_VFO_CURR, RIG_PTT_OFF) == RIG_OK, "PTT off");
    failures += expect(descriptors_of(port.device) == 1, "the PTT port is open after PTT off");

    rig_close(rig);
    failures += expect(descriptors_of(port.device) == 0, "rig_close() closes the PTT port");
    failures += expect(descriptor_0_closes == 0, "rig_close() leaves descriptor 0 open");

    rig_cleanup(rig);
    pty_port_close(&port);

    return failures;
}

int main(void)
{
    int failures = 0;

    setvbuf(stdout, NULL, _IOLBF, 0);
    rig_set_debug(RIG_DEBUG_NONE);

    switch (library_lines_kept())
    {
    case -1:
        printf("SKIP: no pseudo terminal\n");
        return 77;

    case 0:
        printf("SKIP: the library's open() and ioctl() are not this program's here, so the pty has no modem control lines\n");
        return 77;

    default:
        break;
    }

    failures += shared_ptt_port("RTS", TIOCM_RTS, TIOCM_DTR);
    failures += shared_ptt_port("DTR", TIOCM_DTR, TIOCM_RTS);
    failures += ptt_and_dcd_port();
    failures += shared_dcd_port();
    failures += dcd_port_alone(NULL);
    failures += dcd_port_alone("port_shared");
    failures += dcd_port_alone("ptt_port_shared");
    failures += failed_open_ptt_and_dcd_port();
    failures += ptt_port_alone(NULL);
    failures += ptt_port_alone("port_shared");
    failures += ptt_port_alone("dcd_port_shared");
    failures += ptt_port_keyed();

    return failures ? 1 : 0;
}

#endif

#endif
