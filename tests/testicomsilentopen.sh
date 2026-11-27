#!/bin/sh
# Checks that an Icom switched off as Hamlib opens it is opened all the same, so that it can be switched on: the
# simulated IC-7300 started switched off answers nothing until a run of FE and 18 01. Its power status reads off,
# set_powerstat 1 wakes it and a frequency read answers, through rigctl and through a rigctld over a socket; switched
# on at its own power button, the next power status read finds it on. A rig that was on and stops answering reads as
# a timeout, not as off. With auto_power_on set and nothing answering the wake-up, the open fails.

set -u

ic7300=../simulators/simic7300
ic7610=../simulators/simic7610
port=24561
if [ ! -x "$ic7300" ] || [ ! -x "$ic7610" ] || ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: the simulators are not built or perl is missing"
    exit 0
fi

line_buffered=""
if command -v stdbuf >/dev/null 2>&1; then
    line_buffered="stdbuf -oL"
fi

# start_simulator starts a simulator with its log in the file given and its other arguments after the port, and
# prints its pid and pty
start_simulator() {
    simulator=$1
    log=$2
    shift 2
    $line_buffered "$simulator" unused "$@" >"$log" 2>&1 &
    pid=$!
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        grep -q "^name=" "$log" && break
        sleep 0.3
    done
    echo "$pid $(sed -n 's/^name=//p' "$log" | head -1)"
}

# client talks to a rigctld as applications do, over a socket: each step a command, whose reply it prints after it,
# or kill:SIGNAL:PID or sleep:SECONDS
client() {
    LC_ALL=C perl -MIO::Socket::INET -e '
        my $port = shift @ARGV;
        my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
        $socket->autoflush(1);
        for my $step (@ARGV) {
            if ($step =~ /^kill:(\w+):(\d+)$/) { kill $1, $2; next; }
            if ($step =~ /^sleep:(\d+)$/) { sleep $1; next; }
            print $socket "$step\n";
            local $SIG{ALRM} = sub { die "no reply to $step\n" };
            alarm 30;
            my $reply = <$socket>;
            alarm 0;
            defined $reply or die "connection closed\n";
            chomp $reply;
            print "$step => $reply\n";
        }
    ' "$@" 2>&1
}

failures=0
check() {
    if [ "$2" = "$3" ]; then
        echo "PASS: $1"
    else
        echo "FAIL: $1: got '$2', want '$3'"
        failures=$((failures + 1))
    fi
}

# Through rigctl: opened switched off, read off, switched on, read on, its frequency read
log=$(mktemp)
set -- $(start_simulator "$ic7300" "$log" off)
simulator_pid=$1
pty=$2
output=$(./rigctl -m 3073 -r "$pty" -s 115200 get_powerstat set_powerstat 1 get_powerstat f 2>/dev/null)
status=$?
kill "$simulator_pid" 2>/dev/null
rm -f "$log"
check "rigctl opens a switched-off IC-7300" "$status" "0"
check "rigctl reads it off, switches it on and reads its frequency" "$(printf '%s\n' "$output" | tr '\n' ' ')" \
    "0 1 14074000 "

# Through a rigctld over a socket: started while the rig is switched off, the rig switched on by the client
log=$(mktemp)
rigctld_log=$(mktemp)
set -- $(start_simulator "$ic7300" "$log" off)
simulator_pid=$1
pty=$2
./rigctld -m 3073 -r "$pty" -s 115200 -t "$port" -C cache_timeout=0 >"$rigctld_log" 2>&1 &
rigctld_pid=$!
sleep 6
output=$(client "$port" '\get_powerstat' '\set_powerstat 1' '\get_powerstat' 'f')
kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$log" "$rigctld_log"
check "a rigctld started while the rig is off switches it on for a client" "$(printf '%s\n' "$output" | tr '\n' '|')" \
    '\get_powerstat => 0|\set_powerstat 1 => RPRT 0|\get_powerstat => 1|f => 14074000|'

# Switched on at its own power button: the next power status read finds it on, and its frequency is read
log=$(mktemp)
rigctld_log=$(mktemp)
set -- $(start_simulator "$ic7300" "$log" off)
simulator_pid=$1
pty=$2
./rigctld -m 3073 -r "$pty" -s 115200 -t "$((port + 1))" -C cache_timeout=0 >"$rigctld_log" 2>&1 &
rigctld_pid=$!
sleep 6
output=$(client "$((port + 1))" '\get_powerstat' "kill:USR1:$simulator_pid" '\get_powerstat' 'f')
kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$log" "$rigctld_log"
check "a rig switched on at its button is found on" "$(printf '%s\n' "$output" | tr '\n' '|')" \
    '\get_powerstat => 0|\get_powerstat => 1|f => 14074000|'

# A rig that was on and stops answering, its cable pulled, reads as a timeout
log=$(mktemp)
rigctld_log=$(mktemp)
set -- $(start_simulator "$ic7610" "$log")
simulator_pid=$1
pty=$2
./rigctld -m 3078 -r "$pty" -s 115200 -t "$((port + 2))" -C cache_timeout=0 >"$rigctld_log" 2>&1 &
rigctld_pid=$!
sleep 3
output=$(client "$((port + 2))" '\get_powerstat' "kill:USR2:$simulator_pid" '\get_powerstat')
kill "$rigctld_pid" "$simulator_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$log" "$rigctld_log"
check "a rig that stops answering reads as a timeout" "$(printf '%s\n' "$output" | tr '\n' '|')" \
    '\get_powerstat => 1|\get_powerstat => RPRT -5|'

# With auto_power_on set and nothing answering the wake-up, its cable pulled, the open fails
log=$(mktemp)
set -- $(start_simulator "$ic7610" "$log")
simulator_pid=$1
pty=$2
kill -USR2 "$simulator_pid"
./rigctl -m 3078 -r "$pty" -s 115200 --set-conf=auto_power_on=1,timeout=200 f >/dev/null 2>&1
status=$?
kill "$simulator_pid" 2>/dev/null
rm -f "$log"
check "the open fails when auto_power_on cannot switch the rig on" "$status" "2"

exit "$failures"
