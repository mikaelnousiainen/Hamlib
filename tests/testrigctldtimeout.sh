#!/bin/sh
# Checks that rigctld keeps a client connected when a command times out: the simulated IC-7610 stops
# answering (its cable pulled, SIGUSR2), a read times out and the timeout is returned to the client,
# and after the cable is plugged back the same client connection is served again. When the port then
# disappears and the rig cannot be reopened, every read is answered with an error, still on that
# connection, while a command answered from Hamlib's own state, \chk_vfo, is answered without the rig.
# The cache is off so that every read goes to the rig.
#
# Then that a client sets itself up while the rig does not answer: a rigctld started while the simulated
# IC-7610 does not answer, which opens it all the same, and a rigctld whose NET rigctl rig's own rigctld is
# not running yet, which leaves it not open, each answer \set_vfo_opt 1 at once and keep it; once the rig
# answers and its power status is read, VFO A is set and read in VFO mode, naming the VFO, and the NET
# rigctl rig's rigctld is set to VFO mode as the rig opens, so that it reads the VFO named as such and not
# as the frequency.

set -u

simulator=../simulators/simic7610
port=24541
closed_port=24548
net_port=24549
net_rig_port=24550
if [ ! -x "$simulator" ] || ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: $simulator is not built or perl is missing"
    exit 0
fi

line_buffered=""
if command -v stdbuf >/dev/null 2>&1; then
    line_buffered="stdbuf -oL"
fi

# start_simulator starts the simulated IC-7610 with its log in the file given, and prints its pid and pty
start_simulator() {
    $line_buffered "$simulator" unused >"$1" 2>&1 &
    pid=$!
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        grep -q "^name=" "$1" && break
        sleep 0.3
    done
    echo "$pid $(sed -n 's/^name=//p' "$1" | head -1)"
}

simulator_log=$(mktemp)
rigctld_log=$(mktemp)
set -- $(start_simulator "$simulator_log")
simulator_pid=$1
pty=$2

./rigctld -m 3078 -r "$pty" -s 115200 -t "$port" -C cache_timeout=0 -vvvv >"$rigctld_log" 2>&1 &
rigctld_pid=$!
sleep 2

# A raw protocol client, as applications talk to rigctld: rigctl's own network backend would mark
# the rig off after the timeout and refuse the next read itself.
output=$(LC_ALL=C perl -MIO::Socket::INET -e '
    my ($port, $simulator) = @ARGV;
    my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
    sub read_frequency {
        print $socket "f\n";
        local $SIG{ALRM} = sub { die "no reply\n" };
        alarm 20;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed\n";
        print "f $reply";
    }
    read_frequency();
    kill "USR2", $simulator;
    read_frequency();
    sleep 12;   # longer than rigctld would take to give up reopening a rig that does not answer
    kill "USR2", $simulator;
    sleep 1;
    read_frequency();
    kill "TERM", $simulator;    # the port disappears: the rig cannot be reopened
    read_frequency() for 1 .. 5;
    print $socket "\\chk_vfo\n";
    alarm 20;
    my $reply = <$socket>;
    alarm 0;
    defined $reply or die "connection closed\n";
    print "chk_vfo $reply";
' "$port" "$simulator_pid" 2>&1)

kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
closed=$(grep -c "Connection closed from" "$rigctld_log")
rm -f "$simulator_log" "$rigctld_log"

frequencies=$(printf '%s\n' "$output" | grep -c "^f 14074000")
errors=$(printf '%s\n' "$output" | grep -c "^f RPRT -")
chk_vfo=$(printf '%s\n' "$output" | grep -c "^chk_vfo 0")
failed=0
if [ "$frequencies" -eq 2 ] && [ "$errors" -eq 6 ] && printf '%s\n' "$output" | grep -q "^f RPRT -5" && [ "$closed" -le 1 ] \
        && [ "$chk_vfo" -eq 1 ]; then
    echo "PASS: the client stayed connected through a timeout and was served again"
else
    echo "FAIL: $frequencies of 2 reads answered and $errors of 6 errors returned (the timeout, then one per read"
    echo "after the port disappeared), the client connection closed $closed times, want at most once; \\chk_vfo answered"
    echo "without the rig $chk_vfo times, want once"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

# set_up_and_tune sets a client up in VFO mode while the rig is not open, or open while it answered nothing,
# makes the rig answer with the command given, reads its power status, then sets VFO A's frequency to the one
# given and reads it, each command naming its VFO
set_up_and_tune() {
    LC_ALL=C perl -MIO::Socket::INET -e '
        my ($port, $answer, $frequency) = @ARGV;
        my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
        $socket->autoflush(1);
        sub reply {
            local $SIG{ALRM} = sub { die "no reply\n" };
            alarm 20;
            my $reply = <$socket>;
            alarm 0;
            defined $reply or die "connection closed\n";
            return $reply;
        }
        print $socket "\\set_vfo_opt 1\n";
        print "set_vfo_opt ", reply();
        system($answer) == 0 or die "the rig could not be made to answer\n";
        sleep 1;
        # A rig opened while it answered nothing reads as off until its power status is read again
        print $socket "\\get_powerstat\n";
        print "get_powerstat ", reply();
        print $socket "F VFOA $frequency\n";
        print "F ", reply();
        print $socket "f VFOA\n";
        print "f ", reply();
    ' "$1" "$2" "$3" 2>&1
}

# tuned tells whether a client's set-up and tuning were answered as wanted: VFO mode at once, VFO A set and
# read back at the frequency given
tuned() {
    printf '%s\n' "$1" | grep -q "^set_vfo_opt RPRT 0" && printf '%s\n' "$1" | grep -q "^F RPRT 0" \
        && printf '%s\n' "$1" | grep -q "^f $2"
}

# A rig that does not answer as rigctld starts: its cable pulled before rigctld opens it
simulator_log=$(mktemp)
rigctld_log=$(mktemp)
set -- $(start_simulator "$simulator_log")
simulator_pid=$1
pty=$2
kill -USR2 "$simulator_pid"
./rigctld -m 3078 -r "$pty" -s 115200 -t "$closed_port" -C cache_timeout=0 -vvvv >"$rigctld_log" 2>&1 &
rigctld_pid=$!
# A rig that answers nothing is opened all the same, which takes a few timeouts before rigctld listens
for _ in $(seq 1 60); do
    grep -q "listening on port" "$rigctld_log" && break
    sleep 0.5
done
output=$(set_up_and_tune "$closed_port" "kill -USR2 $simulator_pid" 14075000)
kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$simulator_log" "$rigctld_log"

if tuned "$output" 14075000; then
    echo "PASS: a client set itself up while the rig did not answer, and tuned it in VFO mode once it did"
else
    echo "FAIL: \\set_vfo_opt 1 not answered RPRT 0 while the rig did not answer, or VFO A not set and read after"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

# A NET rigctl rig whose rigctld is not running as this rigctld starts: VFO mode is passed on as it opens,
# so that its rigctld does not read the VFO named as the frequency
net_rig_log=$(mktemp)
net_rig_pid_file=$(mktemp)
rigctld_log=$(mktemp)
./rigctld -m 2 -r "127.0.0.1:$net_rig_port" -t "$net_port" -vvvv >"$rigctld_log" 2>&1 &
rigctld_pid=$!
sleep 2
output=$(set_up_and_tune "$net_port" \
    "./rigctld -m 1 -t $net_rig_port >$net_rig_log 2>&1 & echo \$! >$net_rig_pid_file; sleep 2" 14250000)
kill "$rigctld_pid" $(cat "$net_rig_pid_file") 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$net_rig_log" "$net_rig_pid_file" "$rigctld_log"

if tuned "$output" 14250000; then
    echo "PASS: a NET rigctl rig's rigctld was set to VFO mode as the rig opened"
else
    echo "FAIL: \\set_vfo_opt 1 not answered RPRT 0 while the NET rigctl rig's rigctld was not running, or VFO A not"
    echo "set and read after it started"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

exit "$failed"
