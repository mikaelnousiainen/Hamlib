#!/bin/sh
# Checks that rigctld answers its client and ends on SIGINT once its rig's serial port has hung up, as a port does
# when the rig's USB serial bridge leaves the bus. A terminal that has hung up stays readable and each read of it
# returns no data: rigctld's read of the simulated FT-897D's answer waited for data for ever, holding the daemon's
# lock, so the client was never answered, and rigctld, which waits for its clients as it stops, never ended.

set -u

simulator=../simulators/simft897
port=24584
if [ ! -x "$simulator" ] || ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: $simulator is not built or perl is missing"
    exit 0
fi

line_buffered=""
if command -v stdbuf >/dev/null 2>&1; then
    line_buffered="stdbuf -oL"
fi

simulator_log=$(mktemp)
$line_buffered "$simulator" unused >"$simulator_log" 2>&1 &
simulator_pid=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do
    grep -q "^name=" "$simulator_log" && break
    sleep 0.3
done
pty=$(sed -n 's/^name=//p' "$simulator_log" | head -1)
./rigctld -m 1043 -r "$pty" -t "$port" -C cache_timeout=0 >/dev/null 2>&1 &
rigctld_pid=$!

# One line for each read, before the port hung up and after: its reply, or what became of it. The client then stays
# connected, as a program controlling the rig does, until the test ends it.
client_log=$(mktemp)
LC_ALL=C perl -MIO::Socket::INET -e '
    my ($port, $simulator) = @ARGV;
    $| = 1;
    my $socket;
    for (1 .. 200) {
        last if $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port);
        select(undef, undef, undef, 0.1);
    }
    $socket or die "connect: $!";
    $socket->autoflush(1);
    sub read_frequency {
        my ($name) = @_;
        print $socket "f\n";
        my $reply = eval {
            local $SIG{ALRM} = sub { die "no reply\n" };
            alarm 10;
            my $line = <$socket>;
            alarm 0;
            defined $line or die "connection closed\n";
            chomp $line;
            "$line\n";
        };
        print "$name ", defined $reply ? $reply : "none: $@";
    }
    read_frequency("open");
    kill "TERM", $simulator;
    sleep 1;
    read_frequency("hung-up");
    print "connected\n";
    sleep 60;
' "$port" "$simulator_pid" >"$client_log" 2>&1 &
client_pid=$!
for _ in $(seq 1 350); do
    grep -q "^connected" "$client_log" && break
    sleep 0.1
done

kill -INT "$rigctld_pid" 2>/dev/null
ended=no
for _ in $(seq 1 50); do
    if ! kill -0 "$rigctld_pid" 2>/dev/null; then
        ended=yes
        break
    fi
    sleep 0.1
done
kill -KILL "$rigctld_pid" "$simulator_pid" "$client_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rigctld_status=$?
wait "$client_pid" 2>/dev/null
output=$(cat "$client_log")
rm -f "$simulator_log" "$client_log"

failures=0
check() {
    if printf '%s\n' "$output" | grep -q "$2"; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        failures=$((failures + 1))
    fi
}

check "the rig answered on its port" "^open 14074000$"
check "a read once the port hung up was answered with an I/O error" "^hung-up RPRT -6$"
if [ "$ended" = yes ] && [ "$rigctld_status" -eq 0 ]; then
    echo "PASS: rigctld ended within 5 s of SIGINT, with status 0"
else
    echo "FAIL: rigctld did not end within 5 s of SIGINT with status 0 (ended: $ended, status $rigctld_status)"
    failures=$((failures + 1))
fi
if [ "$failures" -ne 0 ]; then
    printf '%s\n' "$output" | grep -v "^$" | head -20
fi

exit "$failures"
