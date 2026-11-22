/*
 * Hamlib Yaesu NewCAT CAT time-out timer tests
 * Copyright (c) 2026 by Hamlib Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

/*
 * newcat_open() sets the CAT time-out timer (CAT TOT) of the models whose
 * default of 10 ms is too short to 100 ms, and reads it back: menu 032 of
 * the FT-991 and menu 033 of the FTDX-5000 (FTDX5000 Series CAT Operation
 * Reference: "033 CAT TIME OUT TIMER 0: 10, 1: 100, 2: 1000, 3: 3000").
 *
 * Each model is opened over a socket pair, the peer answering as the radio
 * does: AI0 to the Auto Information read, the model's ID to ID, and the
 * menu's new value to its read.  Nothing more is sent.
 */

#ifdef _WIN32

#include <stdio.h>

int main(void)
{
    printf("testnewcatcattot: skipped, requires socketpair()\n");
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

/* A command the radio is sent, and its answer, NULL for none */
struct step
{
    const char *command;
    const char *answer;
};

struct open_case
{
    const char *name;
    rig_model_t model;
    struct step steps[5];
};

struct peer
{
    int fd;
    const struct step *steps;
    const char *failure;
    char received[64];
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
    const struct step *step;

    for (step = peer->steps; step->command != NULL; step++)
    {
        if (read_frame(peer->fd, peer->received, sizeof(peer->received),
                       2000) != 0)
        {
            peer->failure = step->command;
            return NULL;
        }

        if (strcmp(peer->received, step->command) != 0)
        {
            peer->failure = step->command;
            return NULL;
        }

        if (step->answer != NULL
                && write(peer->fd, step->answer, strlen(step->answer))
                != (ssize_t) strlen(step->answer))
        {
            peer->failure = step->command;
            return NULL;
        }
    }

    peer->failure = NULL;
    return NULL;
}

static int run_case(const struct open_case *test)
{
    int sockets[2];
    pthread_t thread;
    struct peer peer = { .fd = -1, .steps = test->steps, .failure = "" };
    char extra[64];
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

    retval = rig->caps->rig_open(rig);
    pthread_join(thread, NULL);

    if (peer.failure != NULL)
    {
        fprintf(stderr, "%s: expected %s, got '%s'\n", test->name,
                peer.failure, peer.received);
        fail = 1;
    }
    else if (read_frame(sockets[1], extra, sizeof(extra), 200) == 0
             || extra[0] != '\0')
    {
        fprintf(stderr, "%s: sent '%s' after the steps\n", test->name, extra);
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
    static const struct open_case cases[] =
    {
        {
            "FT-991", RIG_MODEL_FT991,
            {
                { "AI;", "AI0;" },
                { "ID;", "ID0570;" },
                { "EX0321;", NULL },
                { "EX032;", "EX0321;" },
                { NULL, NULL }
            }
        },
        {
            "FTDX-5000", RIG_MODEL_FTDX5000,
            {
                { "AI;", "AI0;" },
                { "ID;", "ID0362;" },
                { "EX0331;", NULL },
                { "EX033;", "EX0331;" },
                { NULL, NULL }
            }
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
