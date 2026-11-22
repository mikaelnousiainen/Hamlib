/*
 * Hamlib Yaesu NewCAT Morse sending tests
 * Copyright (c) 2026 by Hamlib Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

/*
 * newcat_send_morse() plays one of the rig's five CW text memories when the
 * message is its number, 1 to 5, and otherwise writes the message into
 * memory 1 with KM1 and plays memory 1.
 *
 * Most newcat rigs play text memory n with KY and one digit, n + 5: 6 to A
 * (FTDX5000 Series CAT Operation Reference: "6: Message Keyer 1 Playback"
 * to "A: Message Keyer 5 Playback").  The FT-710 takes two digits, KY P1 P2,
 * P1 0 for the text memories and P2 the memory played, 1 to 5 (FT-710 CAT
 * Operation Reference Manual: "P1 0: CW TEXT Memory", "P2 ... 1: CW
 * TEXT/MESSAGE Memory "1" Playback").
 *
 * Each case sends a message over a socket pair and checks the commands the
 * rig is sent, which the rig does not answer, and nothing more.
 */

#ifdef _WIN32

#include <stdio.h>

int main(void)
{
    printf("testnewcatmorse: skipped, requires socketpair()\n");
    return 77;
}

#else

#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "hamlib/rig.h"
#include "hamlib/port.h"
#include "hamlib/rig_state.h"

struct morse_case
{
    const char *name;
    rig_model_t model;
    const char *message;
    const char *commands[3];
};

struct peer
{
    int fd;
    const char *const *commands;
    const char *failure;
    char received[80];
};

static int read_frame(int fd, char *buffer, size_t capacity, int timeout_ms)
{
    size_t used = 0;

    while (used + 1 < capacity)
    {
        struct pollfd descriptor = { .fd = fd, .events = POLLIN };

        if (poll(&descriptor, 1, timeout_ms) != 1
                || read(fd, buffer + used, 1) != 1)
        {
            buffer[used] = '\0';
            return -1;
        }

        if (buffer[used++] == ';')
        {
            buffer[used] = '\0';
            return 0;
        }
    }

    buffer[used] = '\0';
    return -1;
}

static void *run_peer(void *arg)
{
    struct peer *peer = arg;
    const char *const *command;

    for (command = peer->commands; *command != NULL; command++)
    {
        if (read_frame(peer->fd, peer->received, sizeof(peer->received),
                       2000) != 0
                || strcmp(peer->received, *command) != 0)
        {
            peer->failure = *command;
            return NULL;
        }
    }

    peer->failure = NULL;
    return NULL;
}

static int run_case(const struct morse_case *test)
{
    int sockets[2];
    pthread_t thread;
    struct peer peer = { .fd = -1, .commands = test->commands, .failure = "" };
    char extra[80];
    RIG *rig;
    int retval;
    int fail = 0;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != 0)
    {
        perror("socketpair");
        return 1;
    }

    rig = rig_init(test->model);

    if (rig == NULL)
    {
        close(sockets[0]);
        close(sockets[1]);
        return 1;
    }

    RIGPORT(rig)->fd = sockets[0];
    RIGPORT(rig)->timeout = 100;
    RIGPORT(rig)->retry = 0;
    STATE(rig)->powerstat = RIG_POWER_ON;
    peer.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &peer) != 0)
    {
        RIGPORT(rig)->fd = -1;
        rig_cleanup(rig);
        close(sockets[0]);
        close(sockets[1]);
        return 1;
    }

    retval = rig->caps->send_morse(rig, RIG_VFO_CURR, test->message);
    pthread_join(thread, NULL);

    if (peer.failure != NULL)
    {
        fprintf(stderr, "%s: expected %s, got '%s' (send_morse %d)\n",
                test->name, peer.failure, peer.received, retval);
        fail = 1;
    }
    else if (read_frame(sockets[1], extra, sizeof(extra), 200) == 0
             || extra[0] != '\0')
    {
        fprintf(stderr, "%s: sent '%s' after the commands\n", test->name,
                extra);
        fail = 1;
    }
    else if (retval != RIG_OK)
    {
        fprintf(stderr, "%s: expected %d, got %d\n", test->name, RIG_OK,
                retval);
        fail = 1;
    }

    RIGPORT(rig)->fd = -1;
    rig_cleanup(rig);
    close(sockets[0]);
    close(sockets[1]);
    return fail;
}

int main(void)
{
    static const struct morse_case cases[] =
    {
        {
            "FTDX-5000 text", RIG_MODEL_FTDX5000, "CQ TEST",
            { "KM1CQ TEST;", "KY6;", NULL }
        },
        {
            "FTDX-5000 memory 3", RIG_MODEL_FTDX5000, "3",
            { "KY8;", NULL }
        },
        {
            "FTDX-5000 memory 5", RIG_MODEL_FTDX5000, "5",
            { "KYA;", NULL }
        },
        {
            "FTDX-5000 one letter", RIG_MODEL_FTDX5000, "K",
            { "KM1K;", "KY6;", NULL }
        },
        {
            "FT-710 text", RIG_MODEL_FT710, "CQ TEST",
            { "KM1CQ TEST;", "KY01;", NULL }
        },
        {
            "FT-710 memory 3", RIG_MODEL_FT710, "3",
            { "KY03;", NULL }
        }
    };
    size_t i;
    int fail = 0;

    rig_set_debug(RIG_DEBUG_NONE);

    for (i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
    {
        fail |= run_case(&cases[i]);
    }

    return fail;
}

#endif /* !_WIN32 */
