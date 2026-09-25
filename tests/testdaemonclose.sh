#!/bin/sh
# Checks that the daemons serve clients that connect and close at the same time without losing any
# connection or stopping: each closes a client's socket once, and never a descriptor another thread
# has been given since.

set -u

failed=0

check() {
    name=$1
    port=$2
    command=$3

    # The client limit raised, as test/test_daemon_clients.c raises it: sessions still tearing
    # down count against it, and under this churn rigctld reaches its default of 32 and closes
    # the connections over it, which is not the loss this test looks for
    ./$name -m 1 -t "$port" -N 1024 >/dev/null 2>&1 &
    daemon=$!

    for _ in 1 2 3 4 5 6 7 8 9 10; do
        ./testdaemonreconnect "$port" "" >/dev/null 2>&1 && break
        sleep 0.3
    done

    if ./testdaemonreconnect "$port" "$command"; then
        echo "PASS: $name keeps every connection"
    else
        echo "FAIL: $name lost connections"
        failed=1
    fi

    if kill -0 "$daemon" 2>/dev/null; then
        echo "PASS: $name is still running"
        kill -9 "$daemon" 2>/dev/null
    else
        echo "FAIL: $name stopped"
        failed=1
    fi
    wait "$daemon" 2>/dev/null
}

check rigctld 24531 'f
'
check rotctld 24532 'p
'
check ampctld 24533 'f
'

exit "$failed"
