/*
 * Connects many clients at once to a Hamlib daemon, each opening and closing connections repeatedly,
 * every other one reading a value first, and counts the connections that failed: a reset, an empty or
 * missing reply. Run by testdaemonclose.sh against rigctld, rotctld and ampctld.
 *
 * Usage: testdaemonreconnect PORT COMMAND
 *        testdaemonreconnect PORT ""   checks once that the daemon accepts connections
 */

#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include <arpa/inet.h>

#define CLIENTS 8
#define ROUNDS 100

static int port;
static const char *command;
static int failures;
static pthread_mutex_t failures_mutex = PTHREAD_MUTEX_INITIALIZER;

static void count_failure(const char *what)
{
    pthread_mutex_lock(&failures_mutex);

    if (failures < 5)
    {
        fprintf(stderr, "failed: %s\n", what);
    }

    failures++;
    pthread_mutex_unlock(&failures_mutex);
}

static int connect_to_daemon(void)
{
    struct sockaddr_in address;
    struct timeval timeout = { 3, 0 };
    int sock = socket(AF_INET, SOCK_STREAM, 0);

    if (sock < 0)
    {
        return -1;
    }

    setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout));
    setsockopt(sock, SOL_SOCKET, SO_SNDTIMEO, &timeout, sizeof(timeout));

    memset(&address, 0, sizeof(address));
    address.sin_family = AF_INET;
    address.sin_port = htons(port);
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

    if (connect(sock, (struct sockaddr *)&address, sizeof(address)) < 0)
    {
        close(sock);
        return -1;
    }

    return sock;
}

static void *client(void *arg)
{
    char reply[256];
    int round;

    (void)arg;

    for (round = 0; round < ROUNDS; round++)
    {
        int sock = connect_to_daemon();

        if (sock < 0)
        {
            count_failure(strerror(errno));
            continue;
        }

        // Every other connection is opened and closed at once, as a port check does
        if (round % 2 == 1)
        {
            if (write(sock, command, strlen(command)) < 0)
            {
                count_failure(strerror(errno));
            }
            else
            {
                ssize_t length = read(sock, reply, sizeof(reply));

                if (length < 0)
                {
                    count_failure(strerror(errno));
                }
                else if (length == 0)
                {
                    count_failure("empty reply");
                }
            }
        }

        close(sock);
    }

    return NULL;
}

int main(int argc, char *argv[])
{
    pthread_t threads[CLIENTS];
    int i;

    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s PORT COMMAND\n", argv[0]);
        return 2;
    }

    port = atoi(argv[1]);
    command = argv[2];

    if (command[0] == '\0')
    {
        int sock = connect_to_daemon();

        if (sock < 0)
        {
            return 1;
        }

        close(sock);
        return 0;
    }

    for (i = 0; i < CLIENTS; i++)
    {
        pthread_create(&threads[i], NULL, client, NULL);
    }

    for (i = 0; i < CLIENTS; i++)
    {
        pthread_join(threads[i], NULL);
    }

    printf("%d of %d connections failed\n", failures, CLIENTS * ROUNDS);

    return failures == 0 ? 0 : 1;
}
