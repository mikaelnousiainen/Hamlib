#!/bin/sh
# Checks that rigctld opens a rig that is not open at most once in 10 seconds before its clients' commands: its port
# is gone, so every open fails. A client's commands in a row are each answered with the open's error, the rig tried
# once for them all, and a command 10 seconds later tries it again. Each open of a serial port raises its DTR and
# RTS lines, so a client's commands must not open and close the port one after the other.

set -u

port=24571
if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing"
    exit 0
fi

rigctld_log=$(mktemp)
gone=$(mktemp -u)
./rigctld -m 3073 -r "$gone" -s 115200 -t "$port" -vvvv >"$rigctld_log" 2>&1 &
rigctld_pid=$!
for _ in $(seq 1 40); do
    grep -q "listening on port" "$rigctld_log" && break
    sleep 0.5
done

output=$(LC_ALL=C perl -MIO::Socket::INET -e '
    my ($port) = @ARGV;
    my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
    $socket->autoflush(1);
    sub read_frequency {
        print $socket "f\n";
        local $SIG{ALRM} = sub { die "no reply\n" };
        alarm 20;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed\n";
        print "f $reply";
    }
    read_frequency() for 1 .. 5;
    print "waited\n";
    sleep 11;
    read_frequency();
' "$port" 2>&1)

kill "$rigctld_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null

in_a_row=$(printf '%s\n' "$output" | sed '/^waited/,$d' | grep -c "^f RPRT -")
later=$(printf '%s\n' "$output" | sed '1,/^waited/d' | grep -c "^f RPRT -")
reopens=$(grep -c "rig not open...trying to reopen" "$rigctld_log")
rm -f "$rigctld_log"

if [ "$in_a_row" -eq 5 ] && [ "$later" -eq 1 ] && [ "$reopens" -eq 2 ]; then
    echo "PASS: five commands in a row tried the rig once, and a command 10 seconds later tried it again"
    exit 0
fi
echo "FAIL: $in_a_row of 5 commands in a row and $later of 1 later answered with an error; the rig was tried"
echo "$reopens times, want twice"
printf '%s\n' "$output" | grep -v "^$" | head -20
exit 1
