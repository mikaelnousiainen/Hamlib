#!/bin/sh
# Checks that rigctld ends on SIGINT, on SIGTERM, and on both sent at once, while a client reads the rig, with status 0,
# and says why on its standard error once: "Terminating application, caught signal N", which programs that run rigctld
# read. Its signal handler only notes the signal, stdio not being safe to use in a handler, and the main loop prints
# the line, once however many signals come. A signal sent to the process lands on any of its threads; on another than
# the main loop's, the loop sees it when its select() wakes, within 5 s, so rigctld is given 10 s to end.

set -u

if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing"
    exit 0
fi

failures=0

# stop <signals> <numbers> <port>: starts rigctld on the dummy rig with a client reading its frequency over and over,
# sends the signals one after another, and checks how rigctld ends; the line may name any of the numbers, an extended
# regular expression
stop() {
    signals=$1 numbers=$2 port=$3
    named=""
    for signal in $signals; do
        named="${named:+$named and }SIG$signal"
    done
    rigctld_log=$(mktemp)
    client_log=$(mktemp)

    ./rigctld -m 1 -t "$port" >/dev/null 2>"$rigctld_log" &
    rigctld_pid=$!

    LC_ALL=C perl -MIO::Socket::INET -e '
        my ($port) = @ARGV;
        $| = 1;
        my $socket;
        for (1 .. 200) {
            last if $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port);
            select(undef, undef, undef, 0.1);
        }
        $socket or die "connect: $!";
        $socket->autoflush(1);
        my $deadline = time + 30;
        my $connected = 0;
        while (time < $deadline) {
            print $socket "f\n" or last;
            my $line = <$socket>;
            defined $line or last;
            print "connected\n" unless $connected++;
            select(undef, undef, undef, 0.01);
        }
        print "closed\n";
    ' "$port" >"$client_log" 2>&1 &
    client_pid=$!
    for _ in $(seq 1 250); do
        grep -q "^connected" "$client_log" && break
        sleep 0.1
    done

    for signal in $signals; do
        kill "-$signal" "$rigctld_pid" 2>/dev/null
    done
    ended=no
    for _ in $(seq 1 100); do
        if ! kill -0 "$rigctld_pid" 2>/dev/null; then
            ended=yes
            break
        fi
        sleep 0.1
    done
    kill -KILL "$rigctld_pid" "$client_pid" 2>/dev/null
    wait "$rigctld_pid" 2>/dev/null
    rigctld_status=$?
    wait "$client_pid" 2>/dev/null

    if grep -q "^connected" "$client_log"; then
        echo "PASS: a client read the rig as $named came"
    else
        echo "FAIL: no client read the rig"
        failures=$((failures + 1))
    fi
    if [ "$ended" = yes ] && [ "$rigctld_status" -eq 0 ]; then
        echo "PASS: rigctld ended within 10 s of $named, with status 0"
    else
        echo "FAIL: rigctld did not end within 10 s of $named with status 0 (ended: $ended, status $rigctld_status)"
        failures=$((failures + 1))
    fi
    lines=$(grep -cE "^Terminating application, caught signal ($numbers)\$" "$rigctld_log")
    if [ "$lines" -eq 1 ]; then
        echo "PASS: rigctld named the signal it caught once, after $named"
    else
        echo "FAIL: rigctld named the signal it caught $lines times, after $named:"
        head -20 "$rigctld_log"
        failures=$((failures + 1))
    fi

    rm -f "$rigctld_log" "$client_log"
}

stop INT 2 24585
stop TERM 15 24586
stop "INT TERM" "2|15" 24587

exit "$failures"
