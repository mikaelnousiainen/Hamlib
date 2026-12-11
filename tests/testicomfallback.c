/*
 * Hamlib Icom optional command fallback tests
 * Copyright (c) 2026 by Hamlib Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

#include <pthread.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <unistd.h>
#endif

#include "hamlib/rig.h"
#include "hamlib/port.h"
#include "hamlib/rig_state.h"
#include "icom.h"
#include "misc.h"

#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

extern struct rig_caps ic7100_caps;
extern struct rig_caps ic7300_caps;
extern struct rig_caps ic785x_caps;
extern struct rig_caps g90_caps;
extern struct rig_caps ic7610_caps;
extern struct rig_caps ic718_caps;
extern struct rig_caps ic7000_caps;
extern struct rig_caps ic7200_caps;
extern struct rig_caps x6100_caps;
extern struct rig_caps ic756pro_caps;

static int close_test_socket(int fd)
{
#ifdef _WIN32
    return closesocket(fd);
#else
    return close(fd);
#endif
}

static int read_test_socket(int fd, void *buffer, size_t length)
{
#ifdef _WIN32
    return recv(fd, buffer, (int) length, 0);
#else
    return (int) read(fd, buffer, length);
#endif
}

static int write_test_socket(int fd, const void *buffer, size_t length)
{
#ifdef _WIN32
    return send(fd, buffer, (int) length, 0);
#else
    return (int) write(fd, buffer, length);
#endif
}

static int open_test_connection(int sockets[2])
{
#ifdef _WIN32
    SOCKET listener;
    SOCKET client;
    SOCKET peer;
    struct sockaddr_in address;
    int address_length = sizeof(address);

    listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (listener == INVALID_SOCKET) { return -1; }

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;

    if (bind(listener, (struct sockaddr *) &address, sizeof(address)) != 0 ||
            listen(listener, 1) != 0 ||
            getsockname(listener, (struct sockaddr *) &address,
                        &address_length) != 0)
    {
        closesocket(listener);
        return -1;
    }

    client = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);

    if (client == INVALID_SOCKET ||
            connect(client, (struct sockaddr *) &address,
                    sizeof(address)) != 0)
    {
        if (client != INVALID_SOCKET) { closesocket(client); }

        closesocket(listener);
        return -1;
    }

    peer = accept(listener, NULL, NULL);
    closesocket(listener);

    if (peer == INVALID_SOCKET)
    {
        closesocket(client);
        return -1;
    }

    sockets[0] = (int) client;
    sockets[1] = (int) peer;
    return 0;
#else
    return socketpair(AF_UNIX, SOCK_STREAM, 0, sockets);
#endif
}

struct exchange
{
    const unsigned char *request;
    size_t request_len;
    const unsigned char *response;
    size_t response_len;
};

struct peer_case
{
    const char *name;
    const struct exchange *exchanges;
    size_t exchange_count;
    int fd;
    int status;
};

static const unsigned char request_x26_ic7100[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x26, 0x00, 0xfd
};
static const unsigned char request_x26_ic7300[] =
{
    0xfe, 0xfe, 0x94, 0xe0, 0x26, 0x00, 0xfd
};
static const unsigned char request_mode[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x04, 0xfd
};
static const unsigned char request_filter[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x1a, 0x03, 0xfd
};
static const unsigned char request_data_mode[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x1a, 0x06, 0xfd
};
static const unsigned char request_x25[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x25, 0x00, 0xfd
};
static const unsigned char request_frequency[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x03, 0xfd
};
static const unsigned char request_keyer_type[] =
{
    0xfe, 0xfe, 0x8e, 0xe0, 0x1a, 0x05, 0x02, 0x54, 0xfd
};

static const unsigned char response_nak_ic7100[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0xfa, 0xfd
};
static const unsigned char response_nak_ic7300[] =
{
    0xfe, 0xfe, 0xe0, 0x94, 0xfa, 0xfd
};
static const unsigned char response_nak_ic785x[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0xfa, 0xfd
};
static const unsigned char response_x26[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x26, 0x00, 0x01, 0x00, 0x01, 0xfd
};
static const unsigned char response_mode[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x04, 0x01, 0x01, 0xfd
};
static const unsigned char response_filter[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x1a, 0x03, 0x14, 0xfd
};
static const unsigned char response_data_mode[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x1a, 0x06, 0x01, 0xfd
};
static const unsigned char response_x25[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x25, 0x00, 0x00, 0x40, 0x07, 0x14,
    0x00, 0xfd
};
static const unsigned char response_frequency[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x03, 0x00, 0x40, 0x07, 0x14, 0x00,
    0xfd
};
/* An earlier command's late NAK, then the filter width */
static const unsigned char response_nak_then_filter[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0xfa, 0xfd,
    0xfe, 0xfe, 0xe0, 0x88, 0x1a, 0x03, 0x14, 0xfd
};
/* An earlier command's late ACK, then the frequency */
static const unsigned char response_ack_then_frequency[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0xfb, 0xfd,
    0xfe, 0xfe, 0xe0, 0x88, 0x03, 0x00, 0x40, 0x07, 0x14, 0x00,
    0xfd
};
static const unsigned char response_malformed[] = { 0x00, 0xfd };
static const unsigned char response_keyer_straight[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0x1a, 0x05, 0x02, 0x54, 0x00, 0xfd
};
static const unsigned char response_keyer_bug[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0x1a, 0x05, 0x02, 0x54, 0x01, 0xfd
};
static const unsigned char response_keyer_paddle[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0x1a, 0x05, 0x02, 0x54, 0x02, 0xfd
};
static const unsigned char response_keyer_invalid[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0x1a, 0x05, 0x02, 0x54, 0x03, 0xfd
};

static const unsigned char request_set_keyer_straight[] =
{
    0xfe, 0xfe, 0x8e, 0xe0, 0x1a, 0x05, 0x02, 0x54, 0x00, 0xfd
};
static const unsigned char request_set_keyer_paddle[] =
{
    0xfe, 0xfe, 0x8e, 0xe0, 0x1a, 0x05, 0x02, 0x54, 0x02, 0xfd
};
static const unsigned char response_ack_ic785x[] =
{
    0xfe, 0xfe, 0xe0, 0x8e, 0xfb, 0xfd
};
#define KEYER_EXCHANGES(name, response) \
    static const struct exchange name[] = \
    { \
        { request_keyer_type, sizeof(request_keyer_type), \
          response, sizeof(response) } \
    }

KEYER_EXCHANGES(keyer_straight_exchanges, response_keyer_straight);
KEYER_EXCHANGES(keyer_bug_exchanges, response_keyer_bug);
KEYER_EXCHANGES(keyer_paddle_exchanges, response_keyer_paddle);
KEYER_EXCHANGES(keyer_invalid_exchanges, response_keyer_invalid);
KEYER_EXCHANGES(keyer_rejected_exchanges, response_nak_ic785x);

/* A keyer type is set as rigctld passes it, the digit of its number as a
 * string, and sent to the rig as that number */
static const struct exchange set_keyer_straight_exchanges[] =
{
    {
        request_set_keyer_straight, sizeof(request_set_keyer_straight),
        response_ack_ic785x, sizeof(response_ack_ic785x)
    }
};
static const struct exchange set_keyer_paddle_exchanges[] =
{
    {
        request_set_keyer_paddle, sizeof(request_set_keyer_paddle),
        response_ack_ic785x, sizeof(response_ack_ic785x)
    }
};

static const struct exchange old_mode_exchanges[] =
{
    {
        request_x26_ic7100, sizeof(request_x26_ic7100),
        response_nak_ic7100, sizeof(response_nak_ic7100)
    },
    {
        request_mode, sizeof(request_mode),
        response_mode, sizeof(response_mode)
    },
    {
        request_filter, sizeof(request_filter),
        response_filter, sizeof(response_filter)
    },
    {
        request_data_mode, sizeof(request_data_mode),
        response_data_mode, sizeof(response_data_mode)
    }
};

static const struct exchange new_mode_exchanges[] =
{
    {
        request_x26_ic7100, sizeof(request_x26_ic7100),
        response_x26, sizeof(response_x26)
    },
    {
        request_filter, sizeof(request_filter),
        response_filter, sizeof(response_filter)
    }
};

/* The mode read twice, a late NAK arriving before the first filter width */
static const struct exchange late_nak_filter_exchanges[] =
{
    {
        request_x26_ic7100, sizeof(request_x26_ic7100),
        response_x26, sizeof(response_x26)
    },
    {
        request_filter, sizeof(request_filter),
        response_nak_then_filter, sizeof(response_nak_then_filter)
    },
    {
        request_filter, sizeof(request_filter),
        response_filter, sizeof(response_filter)
    },
    {
        request_x26_ic7100, sizeof(request_x26_ic7100),
        response_x26, sizeof(response_x26)
    },
    {
        request_filter, sizeof(request_filter),
        response_filter, sizeof(response_filter)
    }
};

static const struct exchange malformed_mode_exchanges[] =
{
    {
        request_x26_ic7100, sizeof(request_x26_ic7100),
        response_malformed, sizeof(response_malformed)
    }
};

static const struct exchange required_mode_exchanges[] =
{
    {
        request_x26_ic7300, sizeof(request_x26_ic7300),
        response_nak_ic7300, sizeof(response_nak_ic7300)
    }
};

static const struct exchange old_frequency_exchanges[] =
{
    {
        request_x25, sizeof(request_x25),
        response_nak_ic7100, sizeof(response_nak_ic7100)
    },
    {
        request_frequency, sizeof(request_frequency),
        response_frequency, sizeof(response_frequency)
    }
};

static const struct exchange late_ack_frequency_exchanges[] =
{
    {
        request_x25, sizeof(request_x25),
        response_nak_ic7100, sizeof(response_nak_ic7100)
    },
    {
        request_frequency, sizeof(request_frequency),
        response_ack_then_frequency, sizeof(response_ack_then_frequency)
    },
    {
        request_frequency, sizeof(request_frequency),
        response_frequency, sizeof(response_frequency)
    }
};

static const struct exchange new_frequency_exchanges[] =
{
    {
        request_x25, sizeof(request_x25),
        response_x25, sizeof(response_x25)
    }
};

static const struct exchange malformed_frequency_exchanges[] =
{
    {
        request_x25, sizeof(request_x25),
        response_malformed, sizeof(response_malformed)
    }
};

static int read_frame(int fd, unsigned char *frame, size_t capacity)
{
    size_t length = 0;

    while (length < capacity)
    {
        int count = read_test_socket(fd, frame + length, 1);

        if (count != 1)
        {
            return -1;
        }

        if (frame[length++] == 0xfd)
        {
            return (int) length;
        }
    }

    return -1;
}

static int write_all(int fd, const unsigned char *buffer, size_t length)
{
    size_t written = 0;

    while (written < length)
    {
        int count = write_test_socket(fd, buffer + written, length - written);

        if (count <= 0)
        {
            return -1;
        }

        written += (size_t) count;
    }

    return 0;
}

static void *run_peer(void *arg)
{
    struct peer_case *test = arg;
    unsigned char request[32];
    size_t i;

    test->status = -1;

    for (i = 0; i < test->exchange_count; i++)
    {
        const struct exchange *exchange = &test->exchanges[i];
        int request_len = read_frame(test->fd, request, sizeof(request));

        if (request_len != (int) exchange->request_len
                || memcmp(request, exchange->request,
                          exchange->request_len) != 0)
        {
            fprintf(stderr, "%s: unexpected request %zu\n", test->name, i + 1);
            return NULL;
        }

        if (write_all(test->fd, exchange->response,
                      exchange->response_len) != 0)
        {
            return NULL;
        }
    }

    test->status = 0;
    return NULL;
}

static RIG *prepare_rig(rig_model_t model, int fd)
{
    RIG *rig = rig_init(model);
    struct icom_priv_data *priv;

    if (rig == NULL)
    {
        return NULL;
    }

    STATE(rig)->comm_state = 1;
    rig_set_current_vfo_state(rig, RIG_VFO_A);
    RIGPORT(rig)->fd = fd;
    RIGPORT(rig)->type.rig = RIG_PORT_NETWORK;
    RIGPORT(rig)->retry = 0;
    RIGPORT(rig)->timeout = 100;
    priv = STATE(rig)->priv;
    priv->serial_USB_echo_off = 1;
    return rig;
}

static void release_rig(RIG *rig, int fd)
{
    STATE(rig)->comm_state = 0;
    RIGPORT(rig)->fd = -1;
    close_test_socket(fd);
    rig_cleanup(rig);
}

/* Reads the mode mode_reads times; a width other than 0 must be read too */
static int run_mode_case(const char *name, rig_model_t model,
                         const struct exchange *exchanges,
                         size_t exchange_count, int mode_reads,
                         int expected_retval, rmode_t expected_mode,
                         pbwidth_t expected_width)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = exchange_count,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    rmode_t mode = RIG_MODE_NONE;
    pbwidth_t width = 0;
    int retval = RIG_OK;
    int failures = 0;
    int i;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(model, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    /* Each read goes to the rig */
    rig_set_cache_timeout_ms(rig, HAMLIB_CACHE_ALL, 0);

    for (i = 0; i < mode_reads; i++)
    {
        retval = rig_get_mode(rig, RIG_VFO_CURR, &mode, &width);

        if (retval != expected_retval
                || (retval == RIG_OK && (mode != expected_mode
                                         || (expected_width != 0 && width != expected_width))))
        {
            fprintf(stderr, "%s: read %d expected %d/%s/%ld, got %d/%s/%ld\n", name,
                    i + 1, expected_retval, rig_strrmode(expected_mode),
                    (long) expected_width, retval, rig_strrmode(mode), (long) width);
            failures++;
        }
    }

    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0)
    {
        fprintf(stderr, "%s: the rig was not sent the commands expected\n", name);
        failures++;
    }

    return failures;
}

static int run_frequency_case(const char *name,
                              const struct exchange *exchanges,
                              size_t exchange_count, int expected_retval)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = exchange_count,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    freq_t frequency = 0;
    int retval;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(RIG_MODEL_IC7100, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    retval = rig_get_freq(rig, RIG_VFO_CURR, &frequency);
    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0 || retval != expected_retval
            || (retval == RIG_OK && frequency != 14074000))
    {
        fprintf(stderr, "%s: expected %d/14074000, got %d/%.0f\n", name,
                expected_retval, retval, frequency);
        return 1;
    }

    return 0;
}

static int run_parm_case(const char *name, const struct exchange *exchanges,
                         int expected_retval, const char *expected_value)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = 1,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    value_t value = { .i = 3 };
    int retval;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(RIG_MODEL_IC785x, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    retval = rig_get_parm(rig, RIG_PARM_KEYERTYPE, &value);
    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0 || retval != expected_retval
            || (retval == RIG_OK && strcmp(value.cs, expected_value) != 0))
    {
        fprintf(stderr, "%s: expected %d/%s, got %d/%s\n", name,
                expected_retval, expected_value != NULL ? expected_value : "<error>",
                retval,
                retval == RIG_OK ? value.cs : "<error>");
        return 1;
    }

    return 0;
}

/* The Xiegu G90 answers setting its attenuator, 11 01, with its state, 11 0c
 * for on, rather than with an ACK */
static const unsigned char request_g90_att[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x11, 0xfd
};
static const unsigned char request_g90_att_on[] =
{
    0xfe, 0xfe, 0x88, 0xe0, 0x11, 0x01, 0xfd
};
static const unsigned char response_g90_att_off[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x11, 0x00, 0xfd
};
static const unsigned char response_g90_att_on[] =
{
    0xfe, 0xfe, 0xe0, 0x88, 0x11, 0x0c, 0xfd
};

static const struct exchange g90_att_on_exchanges[] =
{
    {
        request_g90_att, sizeof(request_g90_att),
        response_g90_att_off, sizeof(response_g90_att_off)
    },
    {
        request_g90_att_on, sizeof(request_g90_att_on),
        response_g90_att_on, sizeof(response_g90_att_on)
    }
};

static int run_g90_att_case(const char *name,
                            const struct exchange *exchanges,
                            size_t exchange_count)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = exchange_count,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    value_t att;
    int retval;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(RIG_MODEL_G90, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    att.i = 12;
    retval = rig_set_level(rig, RIG_VFO_CURR, RIG_LEVEL_ATT, att);
    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0 || retval != RIG_OK)
    {
        fprintf(stderr, "%s: expected 0, got %d\n", name, retval);
        return 1;
    }

    return 0;
}

static int run_set_parm_case(const char *name, const struct exchange *exchanges,
                             size_t exchange_count, const char *keyer_type,
                             int expected_retval)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = exchange_count,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    value_t value;
    int retval;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(RIG_MODEL_IC785x, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    value.cs = keyer_type;
    retval = rig_set_parm(rig, RIG_PARM_KEYERTYPE, value);
    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0 || retval != expected_retval)
    {
        fprintf(stderr, "%s: expected %d, got %d\n", name, expected_retval,
                retval);
        return 1;
    }

    return 0;
}

/*
 * The filter width command, 1A 03, read and set. A rig that refuses a width
 * set refuses that width: the set fails with -RIG_ERJCTED, and later widths
 * are still sent and read. Only a rig that refuses the read lacks the command,
 * and is no longer asked.
 */
#define FRAME(name, ...) \
    static const unsigned char name[] = { 0xfe, 0xfe, __VA_ARGS__, 0xfd }
#define EXCHANGE(request, response) \
    { request, sizeof(request), response, sizeof(response) }

/* The Xiegu X6100 (a4) reads its width and refuses every width set, as
 * OpenX6X00's firmware answers NG to 1A 03 with a value */
FRAME(x6100_read_mode, 0xa4, 0xe0, 0x26, 0x00);
FRAME(x6100_lsb, 0xe0, 0xa4, 0x26, 0x00, 0x00, 0x00, 0x01);
FRAME(x6100_usb, 0xe0, 0xa4, 0x26, 0x00, 0x01, 0x00, 0x01);
FRAME(x6100_set_lsb, 0xa4, 0xe0, 0x26, 0x00, 0x00, 0x00, 0x01);
FRAME(x6100_set_usb, 0xa4, 0xe0, 0x26, 0x00, 0x01, 0x00, 0x01);
FRAME(x6100_read_width, 0xa4, 0xe0, 0x1a, 0x03);
FRAME(x6100_width_2800, 0xe0, 0xa4, 0x1a, 0x03, 0x32);
FRAME(x6100_set_2400, 0xa4, 0xe0, 0x1a, 0x03, 0x28);
FRAME(x6100_set_3000, 0xa4, 0xe0, 0x1a, 0x03, 0x34);
FRAME(x6100_ack, 0xe0, 0xa4, 0xfb);
FRAME(x6100_nak, 0xe0, 0xa4, 0xfa);

/* The IC-7610 (98) */
FRAME(ic7610_read_mode, 0x98, 0xe0, 0x26, 0x00);
FRAME(ic7610_usb, 0xe0, 0x98, 0x26, 0x00, 0x01, 0x00, 0x01);
FRAME(ic7610_fm, 0xe0, 0x98, 0x26, 0x00, 0x05, 0x00, 0x01);
FRAME(ic7610_set_usb, 0x98, 0xe0, 0x26, 0x00, 0x01, 0x00, 0x01);
FRAME(ic7610_read_width, 0x98, 0xe0, 0x1a, 0x03);
FRAME(ic7610_width_2400, 0xe0, 0x98, 0x1a, 0x03, 0x28);
FRAME(ic7610_width_2700, 0xe0, 0x98, 0x1a, 0x03, 0x31);
FRAME(ic7610_set_3000, 0x98, 0xe0, 0x1a, 0x03, 0x34);
FRAME(ic7610_set_2700, 0x98, 0xe0, 0x1a, 0x03, 0x31);
FRAME(ic7610_ack, 0xe0, 0x98, 0xfb);
FRAME(ic7610_nak, 0xe0, 0x98, 0xfa);

/* The IC-718 (5e), whose filters are crystal filters: no 1A 03 at all */
FRAME(ic718_set_usb, 0x5e, 0xe0, 0x06, 0x01, 0x01);
FRAME(ic718_set_lsb, 0x5e, 0xe0, 0x06, 0x00, 0x01);
FRAME(ic718_read_mode, 0x5e, 0xe0, 0x04);
FRAME(ic718_lsb, 0xe0, 0x5e, 0x04, 0x00, 0x01);
FRAME(ic718_read_width, 0x5e, 0xe0, 0x1a, 0x03);
FRAME(ic718_set_2800, 0x5e, 0xe0, 0x1a, 0x03, 0x32);
FRAME(ic718_ack, 0xe0, 0x5e, 0xfb);
FRAME(ic718_nak, 0xe0, 0x5e, 0xfa);

/* The IC-7000 (70), whose caps do not say it has 1A 03 */
FRAME(ic7000_read_mode, 0x70, 0xe0, 0x04);
FRAME(ic7000_fm, 0xe0, 0x70, 0x04, 0x05, 0x01);
FRAME(ic7000_usb, 0xe0, 0x70, 0x04, 0x01, 0x01);
FRAME(ic7000_read_width, 0x70, 0xe0, 0x1a, 0x03);
FRAME(ic7000_width_2400, 0xe0, 0x70, 0x1a, 0x03, 0x28);
FRAME(ic7000_width_2700, 0xe0, 0x70, 0x1a, 0x03, 0x31);
FRAME(ic7000_set_usb, 0x70, 0xe0, 0x06, 0x01);
FRAME(ic7000_set_3000, 0x70, 0xe0, 0x1a, 0x03, 0x34);
FRAME(ic7000_set_2400, 0x70, 0xe0, 0x1a, 0x03, 0x28);
FRAME(ic7000_ack, 0xe0, 0x70, 0xfb);
FRAME(ic7000_nak, 0xe0, 0x70, 0xfa);

/* The IC-7200 (76), whose mode is set on the VFO selected and whose width is
 * 1A 02 */
FRAME(ic7200_select_a, 0x76, 0xe0, 0x07, 0x00);
FRAME(ic7200_split_on, 0x76, 0xe0, 0x0f, 0x01);
FRAME(ic7200_select_b, 0x76, 0xe0, 0x07, 0x01);
FRAME(ic7200_split_off, 0x76, 0xe0, 0x0f, 0x00);
FRAME(ic7200_exchange, 0x76, 0xe0, 0x07, 0xb0);
FRAME(ic7200_read_mode, 0x76, 0xe0, 0x04);
FRAME(ic7200_lsb, 0xe0, 0x76, 0x04, 0x00, 0x01);
FRAME(ic7200_read_width, 0x76, 0xe0, 0x1a, 0x02);
FRAME(ic7200_width_2400, 0xe0, 0x76, 0x1a, 0x02, 0x28);
FRAME(ic7200_read_data_mode, 0x76, 0xe0, 0x1a, 0x04);
FRAME(ic7200_data_off, 0xe0, 0x76, 0x1a, 0x04, 0x00);
FRAME(ic7200_set_usb, 0x76, 0xe0, 0x06, 0x01, 0x01);
FRAME(ic7200_set_3000, 0x76, 0xe0, 0x1a, 0x02, 0x34);
FRAME(ic7200_set_data_off, 0x76, 0xe0, 0x1a, 0x04, 0x00, 0x00);
FRAME(ic7200_read_freq, 0x76, 0xe0, 0x03);
FRAME(ic7200_14074, 0xe0, 0x76, 0x03, 0x00, 0x40, 0x07, 0x14, 0x00);
FRAME(ic7200_ack, 0xe0, 0x76, 0xfb);
FRAME(ic7200_nak, 0xe0, 0x76, 0xfa);

/* The IC-756PRO (5c), without data modes, whose mode is set on the VFO
 * selected, and which has an RTTY filter */
FRAME(ic756pro_select_main, 0x5c, 0xe0, 0x07, 0xd0);
FRAME(ic756pro_exchange, 0x5c, 0xe0, 0x07, 0xb0);
FRAME(ic756pro_set_14074, 0x5c, 0xe0, 0x05, 0x00, 0x40, 0x07, 0x14, 0x00);
FRAME(ic756pro_set_usb, 0x5c, 0xe0, 0x06, 0x01, 0x01);
FRAME(ic756pro_set_rtty, 0x5c, 0xe0, 0x06, 0x04);
FRAME(ic756pro_set_3000, 0x5c, 0xe0, 0x1a, 0x03, 0x34);
FRAME(ic756pro_read_width, 0x5c, 0xe0, 0x1a, 0x03);
FRAME(ic756pro_width_2400, 0xe0, 0x5c, 0x1a, 0x03, 0x28);
FRAME(ic756pro_read_rtty_filter, 0x5c, 0xe0, 0x16, 0x49);
FRAME(ic756pro_rtty_filter_on, 0xe0, 0x5c, 0x16, 0x49, 0x01);
FRAME(ic756pro_read_freq, 0x5c, 0xe0, 0x03);
FRAME(ic756pro_14074, 0xe0, 0x5c, 0x03, 0x00, 0x40, 0x07, 0x14, 0x00);
FRAME(ic756pro_7074, 0xe0, 0x5c, 0x03, 0x00, 0x40, 0x07, 0x07, 0x00);
FRAME(ic756pro_split_on, 0x5c, 0xe0, 0x0f, 0x01);
FRAME(ic756pro_ack, 0xe0, 0x5c, 0xfb);
FRAME(ic756pro_nak, 0xe0, 0x5c, 0xfa);

/* A mode read, a mode set or a split's mode set with a width, and what it must
 * give */
enum width_step_kind { READ_STEP, SET_STEP, SPLIT_STEP, SPLIT_FREQ_STEP };

struct width_step
{
    enum width_step_kind kind;
    rmode_t mode;
    pbwidth_t width;
    int expected_retval;
};

#define READ_WIDTH(width) { READ_STEP, RIG_MODE_NONE, width, RIG_OK }
#define SET_WIDTH(mode, width, retval) { SET_STEP, mode, width, retval }
#define SET_SPLIT_WIDTH(mode, width, retval) { SPLIT_STEP, mode, width, retval }
#define SET_SPLIT_FREQ_WIDTH(mode, width, retval) \
    { SPLIT_FREQ_STEP, mode, width, retval }

/* The X6100 refuses 2400 Hz: the set fails, the next read asks the rig, and
 * the next width, 3000 Hz, is sent too */
static const struct exchange x6100_refused_exchanges[] =
{
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    /* rig_set_mode() reads the current mode, then icom_set_mode() does */
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_set_lsb, x6100_ack),
    EXCHANGE(x6100_set_2400, x6100_nak),
    EXCHANGE(x6100_set_2400, x6100_nak),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_set_lsb, x6100_ack),
    EXCHANGE(x6100_set_3000, x6100_nak),
    EXCHANGE(x6100_set_3000, x6100_nak)
};
static const struct width_step x6100_refused_steps[] =
{
    READ_WIDTH(2800),
    SET_WIDTH(RIG_MODE_NONE, 2400, -RIG_ERJCTED),
    READ_WIDTH(2800),
    SET_WIDTH(RIG_MODE_NONE, 3000, -RIG_ERJCTED)
};

/* A mode set alone, or with the mode's normal width, sends the X6100 no width */
static const struct exchange x6100_mode_alone_exchanges[] =
{
    /* rig_set_mode(), icom_set_mode() and rig2icom_mode() read the mode */
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_lsb),
    EXCHANGE(x6100_set_usb, x6100_ack),
    EXCHANGE(x6100_read_mode, x6100_usb),
    EXCHANGE(x6100_read_width, x6100_width_2800),
    EXCHANGE(x6100_read_mode, x6100_usb),
    EXCHANGE(x6100_set_lsb, x6100_ack)
};
static const struct width_step x6100_mode_alone_steps[] =
{
    SET_WIDTH(RIG_MODE_USB, RIG_PASSBAND_NOCHANGE, RIG_OK),
    SET_WIDTH(RIG_MODE_LSB, RIG_PASSBAND_NORMAL, RIG_OK)
};

/* The IC-7610 refuses 3000 Hz, standing in for a width the rig does not take,
 * and takes 2700 Hz */
static const struct exchange ic7610_refused_exchanges[] =
{
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2400),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2400),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_set_usb, ic7610_ack),
    EXCHANGE(ic7610_set_3000, ic7610_nak),
    EXCHANGE(ic7610_set_3000, ic7610_nak),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2400),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2400),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_set_usb, ic7610_ack),
    EXCHANGE(ic7610_set_2700, ic7610_ack),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2700)
};
static const struct width_step ic7610_refused_steps[] =
{
    SET_WIDTH(RIG_MODE_NONE, 3000, -RIG_ERJCTED),
    SET_WIDTH(RIG_MODE_NONE, 2700, RIG_OK),
    READ_WIDTH(2700)
};

/* The IC-7610's width is not read in FM, where it would refuse the read; a
 * read refused in USB, asked twice, gives the mode's normal width, and the rig is
 * asked again at the next read */
static const struct exchange ic7610_read_refused_exchanges[] =
{
    EXCHANGE(ic7610_read_mode, ic7610_fm),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2700),
    EXCHANGE(ic7610_read_mode, ic7610_fm),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_nak),
    EXCHANGE(ic7610_read_width, ic7610_nak),
    EXCHANGE(ic7610_read_mode, ic7610_usb),
    EXCHANGE(ic7610_read_width, ic7610_width_2700)
};
static const struct width_step ic7610_read_refused_steps[] =
{
    READ_WIDTH(12000),
    READ_WIDTH(2700),
    READ_WIDTH(12000),
    READ_WIDTH(2400),
    READ_WIDTH(2700)
};

/* The IC-718 refuses a width set and the read, each asked twice while it is
 * not known whether the rig has the command: it lacks it, so the set succeeds
 * as a mode set alone, and no width is sent or read again */
static const struct exchange ic718_no_command_exchanges[] =
{
    EXCHANGE(ic718_set_usb, ic718_ack),
    EXCHANGE(ic718_set_2800, ic718_nak),
    EXCHANGE(ic718_set_2800, ic718_nak),
    EXCHANGE(ic718_read_width, ic718_nak),
    EXCHANGE(ic718_read_width, ic718_nak),
    EXCHANGE(ic718_set_lsb, ic718_ack),
    EXCHANGE(ic718_read_mode, ic718_lsb)
};
static const struct width_step ic718_no_command_steps[] =
{
    SET_WIDTH(RIG_MODE_USB, 2800, RIG_OK),
    SET_WIDTH(RIG_MODE_LSB, 2400, RIG_OK),
    READ_WIDTH(0)
};

/* The IC-7000, whose caps do not say it has 1A 03, is not asked its width in
 * FM, where it would refuse the read, so it is not taken to lack the command,
 * and its USB width is read */
static const struct exchange ic7000_in_fm_exchanges[] =
{
    EXCHANGE(ic7000_read_mode, ic7000_fm),
    EXCHANGE(ic7000_read_mode, ic7000_usb),
    EXCHANGE(ic7000_read_width, ic7000_width_2700)
};
static const struct width_step ic7000_in_fm_steps[] =
{
    READ_WIDTH(12000),
    READ_WIDTH(2700)
};

/* The IC-7000 refuses 3000 Hz, standing in for a width it does not take,
 * before it has read a width, asked twice while that is not known: it is
 * asked for the read, which it answers, so the refusal is told, and its next
 * width is sent */
static const struct exchange ic7000_set_refused_unread_exchanges[] =
{
    EXCHANGE(ic7000_set_usb, ic7000_ack),
    EXCHANGE(ic7000_set_3000, ic7000_nak),
    EXCHANGE(ic7000_set_3000, ic7000_nak),
    EXCHANGE(ic7000_read_width, ic7000_width_2400),
    EXCHANGE(ic7000_set_usb, ic7000_ack),
    EXCHANGE(ic7000_set_2400, ic7000_ack)
};
static const struct width_step ic7000_set_refused_unread_steps[] =
{
    SET_WIDTH(RIG_MODE_USB, 3000, -RIG_ERJCTED),
    SET_WIDTH(RIG_MODE_USB, 2400, RIG_OK)
};

/* The IC-7200 refuses the split's width: the VFOs exchanged to set it are
 * exchanged back, and the refusal is told */
static const struct exchange ic7200_split_refused_exchanges[] =
{
    EXCHANGE(ic7200_select_a, ic7200_ack),
    EXCHANGE(ic7200_read_freq, ic7200_14074),
    EXCHANGE(ic7200_split_on, ic7200_ack),
    EXCHANGE(ic7200_select_a, ic7200_ack),
    EXCHANGE(ic7200_read_freq, ic7200_14074),
    EXCHANGE(ic7200_split_off, ic7200_ack),
    EXCHANGE(ic7200_select_b, ic7200_ack),
    EXCHANGE(ic7200_exchange, ic7200_ack),
    EXCHANGE(ic7200_read_mode, ic7200_lsb),
    EXCHANGE(ic7200_read_width, ic7200_width_2400),
    EXCHANGE(ic7200_read_data_mode, ic7200_data_off),
    EXCHANGE(ic7200_set_usb, ic7200_ack),
    EXCHANGE(ic7200_set_3000, ic7200_nak),
    EXCHANGE(ic7200_set_3000, ic7200_nak),
    EXCHANGE(ic7200_set_data_off, ic7200_ack),
    EXCHANGE(ic7200_set_3000, ic7200_nak),
    EXCHANGE(ic7200_set_3000, ic7200_nak),
    EXCHANGE(ic7200_exchange, ic7200_ack),
    EXCHANGE(ic7200_select_a, ic7200_ack),
    EXCHANGE(ic7200_select_a, ic7200_ack),
    EXCHANGE(ic7200_read_freq, ic7200_14074),
    EXCHANGE(ic7200_split_on, ic7200_ack)
};
static const struct width_step ic7200_split_refused_steps[] =
{
    SET_SPLIT_WIDTH(RIG_MODE_USB, 3000, -RIG_ERJCTED)
};

/* The IC-756PRO refuses the width of a split's frequency and mode, set by
 * exchanging its VFOs: asked for the read, asked twice,, which it answers, so
 * the refusal is told, and the VFOs are exchanged back */
static const struct exchange ic756pro_split_freq_refused_exchanges[] =
{
    EXCHANGE(ic756pro_select_main, ic756pro_ack),
    EXCHANGE(ic756pro_read_freq, ic756pro_14074),
    EXCHANGE(ic756pro_split_on, ic756pro_ack),
    EXCHANGE(ic756pro_exchange, ic756pro_ack),
    EXCHANGE(ic756pro_read_freq, ic756pro_7074),
    EXCHANGE(ic756pro_set_14074, ic756pro_ack),
    EXCHANGE(ic756pro_set_usb, ic756pro_ack),
    EXCHANGE(ic756pro_set_3000, ic756pro_nak),
    EXCHANGE(ic756pro_set_3000, ic756pro_nak),
    EXCHANGE(ic756pro_read_width, ic756pro_width_2400),
    EXCHANGE(ic756pro_exchange, ic756pro_ack)
};
static const struct width_step ic756pro_split_freq_refused_steps[] =
{
    SET_SPLIT_FREQ_WIDTH(RIG_MODE_USB, 3000, -RIG_ERJCTED)
};

/* The IC-756PRO set to RTTY with the mode's normal width while its RTTY filter
 * is on: the filter, which has no such width, is left as it is */
static const struct exchange ic756pro_rtty_normal_exchanges[] =
{
    EXCHANGE(ic756pro_select_main, ic756pro_ack),
    EXCHANGE(ic756pro_set_rtty, ic756pro_ack),
    EXCHANGE(ic756pro_read_rtty_filter, ic756pro_rtty_filter_on),
    EXCHANGE(ic756pro_select_main, ic756pro_ack)
};
static const struct width_step ic756pro_rtty_normal_steps[] =
{
    SET_WIDTH(RIG_MODE_RTTY, RIG_PASSBAND_NORMAL, RIG_OK)
};

/* Runs the steps against the exchanges, the VFO given selected; a read's width
 * other than 0 must be read too */
static int run_width_case(const char *name, rig_model_t model, vfo_t vfo,
                          const struct exchange *exchanges,
                          size_t exchange_count,
                          const struct width_step *steps, size_t step_count)
{
    int sockets[2];
    pthread_t thread;
    struct peer_case test =
    {
        .name = name,
        .exchanges = exchanges,
        .exchange_count = exchange_count,
        .fd = -1,
        .status = -1
    };
    RIG *rig;
    int failures = 0;
    size_t i;

    if (open_test_connection(sockets) != 0)
    {
        fprintf(stderr, "%s: test socket setup failed\n", name);
        return 1;
    }

    test.fd = sockets[1];

    if (pthread_create(&thread, NULL, run_peer, &test) != 0)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        return 1;
    }

    rig = prepare_rig(model, sockets[0]);

    if (rig == NULL)
    {
        close_test_socket(sockets[0]);
        close_test_socket(sockets[1]);
        pthread_join(thread, NULL);
        return 1;
    }

    /* The width is read for the rig's selected VFO, and each read goes to the
     * rig */
    rig_set_current_vfo_state(rig, vfo);
    rig_set_cache_timeout_ms(rig, HAMLIB_CACHE_ALL, 0);

    for (i = 0; i < step_count; i++)
    {
        const struct width_step *step = &steps[i];
        rmode_t mode = RIG_MODE_NONE;
        pbwidth_t width = 0;
        int retval;

        switch (step->kind)
        {
        case SET_STEP:
            retval = rig_set_mode(rig, RIG_VFO_CURR, step->mode, step->width);
            break;

        case SPLIT_STEP:
            retval = rig_set_split_mode(rig, RIG_VFO_CURR, step->mode,
                                        step->width);
            break;

        case SPLIT_FREQ_STEP:
            retval = rig_set_split_freq_mode(rig, RIG_VFO_CURR, 14074000,
                                             step->mode, step->width);
            break;

        default:
            retval = rig_get_mode(rig, RIG_VFO_CURR, &mode, &width);
            break;
        }

        if (retval != step->expected_retval
                || (step->kind == READ_STEP && step->width != 0
                    && width != step->width))
        {
            fprintf(stderr, "%s: step %zu (%s %ld) expected %d, got %d, width %ld\n",
                    name, i + 1, step->kind == READ_STEP ? "read" : "set",
                    (long) step->width, step->expected_retval, retval,
                    (long) width);
            failures++;
        }
    }

    release_rig(rig, sockets[0]);
    pthread_join(thread, NULL);
    close_test_socket(sockets[1]);

    if (test.status != 0)
    {
        fprintf(stderr, "%s: the rig was not sent the commands expected\n", name);
        failures++;
    }

    return failures;
}

#define WIDTH_CASE(name, model, vfo, prefix) \
    run_width_case(name, model, vfo, prefix##_exchanges, \
                   ARRAY_SIZE(prefix##_exchanges), prefix##_steps, \
                   ARRAY_SIZE(prefix##_steps))

int main(void)
{
    int status = 0;

#ifdef _WIN32
    WSADATA wsa_data;

    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0)
    {
        fprintf(stderr, "WSAStartup failed\n");
        return 1;
    }

#endif

    rig_register(&ic7100_caps);
    rig_register(&ic7300_caps);
    rig_register(&ic785x_caps);
    rig_register(&g90_caps);
    rig_register(&ic7610_caps);
    rig_register(&ic718_caps);
    rig_register(&ic7000_caps);
    rig_register(&ic7200_caps);
    rig_register(&ic756pro_caps);
    rig_register(&x6100_caps);

    if (run_mode_case("optional 0x26 NAK", RIG_MODEL_IC7100,
                      old_mode_exchanges, ARRAY_SIZE(old_mode_exchanges), 1,
                      RIG_OK, RIG_MODE_PKTUSB, 0) != 0
            || run_mode_case("supported 0x26", RIG_MODEL_IC7100,
                             new_mode_exchanges,
                             ARRAY_SIZE(new_mode_exchanges), 1, RIG_OK,
                             RIG_MODE_USB, 0) != 0
            || run_mode_case("late NAK before the first 0x1a 0x03 reply",
                             RIG_MODEL_IC7100, late_nak_filter_exchanges,
                             ARRAY_SIZE(late_nak_filter_exchanges), 2, RIG_OK,
                             RIG_MODE_USB, 1000) != 0
            || run_mode_case("malformed 0x26 reply", RIG_MODEL_IC7100,
                             malformed_mode_exchanges,
                             ARRAY_SIZE(malformed_mode_exchanges), 1,
                             -RIG_EPROTO, RIG_MODE_NONE, 0) != 0
            || run_mode_case("required 0x26 NAK", RIG_MODEL_IC7300,
                             required_mode_exchanges,
                             ARRAY_SIZE(required_mode_exchanges), 1,
                             -RIG_ERJCTED, RIG_MODE_NONE, 0) != 0)
    {
        status = 1;
    }
    else if (run_frequency_case("optional 0x25 NAK", old_frequency_exchanges,
                                ARRAY_SIZE(old_frequency_exchanges), RIG_OK) != 0
             || run_frequency_case("late ACK before the 0x03 reply",
                                   late_ack_frequency_exchanges,
                                   ARRAY_SIZE(late_ack_frequency_exchanges),
                                   RIG_OK) != 0
             || run_frequency_case("supported 0x25", new_frequency_exchanges,
                                   ARRAY_SIZE(new_frequency_exchanges),
                                   RIG_OK) != 0
             || run_frequency_case("malformed 0x25 reply",
                                   malformed_frequency_exchanges,
                                   ARRAY_SIZE(malformed_frequency_exchanges),
                                   -RIG_EPROTO) != 0)
    {
        status = 1;
    }
    else if (run_parm_case("KEYERTYPE straight", keyer_straight_exchanges,
                           RIG_OK, "0") != 0
             || run_parm_case("KEYERTYPE bug", keyer_bug_exchanges,
                              RIG_OK, "1") != 0
             || run_parm_case("KEYERTYPE paddle", keyer_paddle_exchanges,
                              RIG_OK, "2") != 0
             || run_parm_case("invalid KEYERTYPE", keyer_invalid_exchanges,
                              -RIG_EPROTO, NULL) != 0
             || run_parm_case("rejected KEYERTYPE", keyer_rejected_exchanges,
                              -RIG_ERJCTED, NULL) != 0)
    {
        status = 1;
    }

    if (run_g90_att_case("G90 attenuator answering with its state",
                         g90_att_on_exchanges,
                         ARRAY_SIZE(g90_att_on_exchanges)) != 0)
    {
        status = 1;
    }
    else if (run_set_parm_case("set KEYERTYPE straight",
                               set_keyer_straight_exchanges,
                               ARRAY_SIZE(set_keyer_straight_exchanges), "0",
                               RIG_OK) != 0
             || run_set_parm_case("set KEYERTYPE paddle",
                                  set_keyer_paddle_exchanges,
                                  ARRAY_SIZE(set_keyer_paddle_exchanges), "2",
                                  RIG_OK) != 0
             || run_set_parm_case("set invalid KEYERTYPE", NULL, 0, "3",
                                  -RIG_EINVAL) != 0)
    {
        status = 1;
    }

    /* Each runs, so that every case failing is told */
    status |= WIDTH_CASE("X6100 refusing every width set", RIG_MODEL_X6100,
                         RIG_VFO_A, x6100_refused) != 0;
    status |= WIDTH_CASE("X6100 mode set without a width", RIG_MODEL_X6100,
                         RIG_VFO_A, x6100_mode_alone) != 0;
    status |= WIDTH_CASE("IC-7610 refusing one width", RIG_MODEL_IC7610,
                         RIG_VFO_MAIN, ic7610_refused) != 0;
    status |= WIDTH_CASE("IC-7610 refusing the width read",
                         RIG_MODEL_IC7610, RIG_VFO_MAIN,
                         ic7610_read_refused) != 0;
    status |= WIDTH_CASE("IC-718 without the filter width command",
                         RIG_MODEL_IC718, RIG_VFO_A, ic718_no_command) != 0;
    status |= WIDTH_CASE("IC-7000 in FM",
                         RIG_MODEL_IC7000, RIG_VFO_A,
                         ic7000_in_fm) != 0;
    status |= WIDTH_CASE("IC-7000 refusing a width before reading one",
                         RIG_MODEL_IC7000, RIG_VFO_A,
                         ic7000_set_refused_unread) != 0;
    status |= WIDTH_CASE("IC-756PRO refusing a split's width",
                         RIG_MODEL_IC756PRO, RIG_VFO_A,
                         ic756pro_split_freq_refused) != 0;
    status |= WIDTH_CASE("IC-756PRO in RTTY with its normal width",
                         RIG_MODEL_IC756PRO, RIG_VFO_A, ic756pro_rtty_normal) != 0;
    status |= WIDTH_CASE("IC-7200 refusing a split's width", RIG_MODEL_IC7200,
                         RIG_VFO_A, ic7200_split_refused) != 0;

#ifdef _WIN32
    WSACleanup();
#endif

    return status;
}
