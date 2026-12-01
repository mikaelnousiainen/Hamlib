#!/bin/sh
# Checks that rigctld keeps a shared serial port (port_shared=1) open through i/o errors while its device is there,
# and opens it again once the device is gone. Another program holds a shared port open too, so rigctld's close resets
# nothing, and every open raises the port's DTR and RTS lines, which may key the rig. The test opens the simulated
# IC-7300's terminal beside rigctld and stops its output, as a USB serial bridge held waiting for XON stops sending:
# rigctld's writes fail with a full queue (EAGAIN), and the port must stay open, so that the rig answers on it once
# the output starts again. Then the simulator ends, which hangs its terminal up and removes it, as an unplugged USB
# device's: the writes fail with EIO, and rigctld closes the port and opens it again.

set -u

simulator=../simulators/simic7300
port=24583
if [ ! -x "$simulator" ] || ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: $simulator is not built or perl is missing"
    exit 0
fi

line_buffered=""
if command -v stdbuf >/dev/null 2>&1; then
    line_buffered="stdbuf -oL"
fi

simulator_log=$(mktemp)
rigctld_log=$(mktemp)
$line_buffered "$simulator" unused >"$simulator_log" 2>&1 &
simulator_pid=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do
    grep -q "^name=" "$simulator_log" && break
    sleep 0.3
done
pty=$(sed -n 's/^name=//p' "$simulator_log" | head -1)
./rigctld -m 3073 -r "$pty" -s 115200 -t "$port" -C cache_timeout=0 --set-conf=port_shared=1 -vvvv \
    >"$rigctld_log" 2>&1 &
rigctld_pid=$!
for _ in $(seq 1 40); do
    grep -q "listening on port" "$rigctld_log" && break
    sleep 0.5
done

# One line for each step: its name, the replies to its frequency reads, and how many times rigctld has closed the rig
# to open it again so far
output=$(LC_ALL=C perl -MIO::Socket::INET -MPOSIX -e '
    my ($port, $pty, $simulator, $log) = @ARGV;
    my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
    $socket->autoflush(1);
    sub read_frequency {
        print $socket "f\n";
        local $SIG{ALRM} = sub { die "no reply\n" };
        alarm 30;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed\n";
        chomp $reply;
        return $reply;
    }
    sub reopens {
        open(my $lines, "<", $log) or die "$log: $!";
        return scalar grep { /handle_socket: rig_close retcode/ } <$lines>;
    }
    sub step {
        my ($name, $reads) = @_;
        my @replies = map { read_frequency() } 1 .. $reads;
        print "$name @replies reopened ", reopens(), "\n";
    }
    step("open", 1);
    open(my $beside, "+<", $pty) or die "$pty: $!";
    POSIX::tcflow(fileno($beside), POSIX::TCOOFF()) or die "tcflow: $!";
    step("held", 6);
    POSIX::tcflow(fileno($beside), POSIX::TCOON()) or die "tcflow: $!";
    step("released", 1);
    kill "TERM", $simulator;
    sleep 1;
    step("gone", 4);
' "$port" "$pty" "$simulator_pid" "$rigctld_log" 2>&1)

kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
full_queue=$(grep -c "Resource temporarily unavailable" "$rigctld_log")
rm -f "$simulator_log" "$rigctld_log"

failures=0
check() {
    if printf '%s\n' "$output" | grep -q "$2"; then
        echo "PASS: $1"
    else
        echo "FAIL: $1"
        failures=$((failures + 1))
    fi
}

check "the rig answered on the shared port" "^open 14074000 reopened 0$"
check "six writes to the held port failed, and rigctld kept it open" \
    "^held RPRT -6 RPRT -6 RPRT -6 RPRT -6 RPRT -6 RPRT -6 reopened 0$"
check "the rig answered on the same port once its output started again" "^released 14074000 reopened 0$"
check "rigctld opened the port again once its device was gone" "^gone \(RPRT -[0-9]* \)\{4\}reopened [1-9]"
if [ "$full_queue" -eq 0 ]; then
    echo "FAIL: no write failed with a full queue (EAGAIN), so the held port was not tested"
    failures=$((failures + 1))
fi
if [ "$failures" -ne 0 ]; then
    printf '%s\n' "$output" | grep -v "^$" | head -20
fi

exit "$failures"
