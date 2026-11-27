#!/bin/sh
# Checks port_shared and dcd_port_shared: a rig's serial ports are Hamlib's alone by default (TIOCEXCL), so that no
# other program opens them, and with port_shared=1 another program may open the rig's own port too, as one that switches
# its RTS or DTR line to key CW while Hamlib talks to the rig through it, and with dcd_port_shared=1 a DCD port of its
# own. rigctld opens the simulated IC-7300's terminal, and a second simulator's terminal as a DCD port of its own, and
# the test opens each again; each setting shares its own port alone. A PTT port of its own (ptt_port_shared) is tested
# by testsharedptt: rig_open() sets its RTS and DTR, which a pseudo-terminal does not have.

set -u

simulator=../simulators/simic7300
port=24581
if [ ! -x "$simulator" ] || ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: $simulator is not built or perl is missing"
    exit 0
fi
if [ "$(id -u)" -eq 0 ]; then
    echo "SKIP: run as root, whose opens a port's exclusive use does not refuse"
    exit 0
fi

line_buffered=""
if command -v stdbuf >/dev/null 2>&1; then
    line_buffered="stdbuf -oL"
fi

# opened_beside tells whether the rig's terminal and the DCD's can be opened while a rigctld given the parameters
# after it holds them, its frequency read first so that the rig is open, and prints the frequency rigctld read and
# port_shared and dcd_port_shared as rigctld has them. The DCD is read from the CTS line of a second simulator's
# terminal, which rigctld only reads the lines of.
opened_beside() {
    log=$(mktemp)
    dcd_log=$(mktemp)
    rigctld_log=$(mktemp)
    $line_buffered "$simulator" unused >"$log" 2>&1 &
    simulator_pid=$!
    $line_buffered "$simulator" unused >"$dcd_log" 2>&1 &
    dcd_simulator_pid=$!
    for _ in 1 2 3 4 5 6 7 8 9 10; do
        grep -q "^name=" "$log" && grep -q "^name=" "$dcd_log" && break
        sleep 0.3
    done
    pty=$(sed -n 's/^name=//p' "$log" | head -1)
    dcd_pty=$(sed -n 's/^name=//p' "$dcd_log" | head -1)
    ./rigctld -m 3073 -r "$pty" -s 115200 -t "$port" --dcd-file="$dcd_pty" --dcd-type=CTS "$@" \
        >"$rigctld_log" 2>&1 &
    rigctld_pid=$!
    sleep 3
    LC_ALL=C perl -MIO::Socket::INET -e '
        my ($port, $pty, $dcd_pty) = @ARGV;
        my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
        $socket->autoflush(1);
        sub ask {
            print $socket "$_[0]\n";
            local $SIG{ALRM} = sub { die "no reply\n" };
            alarm 20;
            my $reply = <$socket>;
            alarm 0;
            defined $reply or die "connection closed\n";
            chomp $reply;
            return $reply;
        }
        my $frequency = ask("f");
        my $shared = ask("\\get_conf port_shared");
        my $dcd_shared = ask("\\get_conf dcd_port_shared");
        my $opened = open(my $beside, "+<", $pty) ? "opened" : "refused";
        my $dcd_opened = open(my $dcd_beside, "+<", $dcd_pty) ? "opened" : "refused";
        print "$frequency $shared $dcd_shared $opened $dcd_opened\n";
    ' "$port" "$pty" "$dcd_pty" 2>&1
    kill "$rigctld_pid" "$simulator_pid" "$dcd_simulator_pid" 2>/dev/null
    wait "$rigctld_pid" 2>/dev/null
    rm -f "$log" "$dcd_log" "$rigctld_log"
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

check "the rig's port and the DCD's are Hamlib's alone by default" "$(opened_beside)" \
    "14074000 port_shared=0 dcd_port_shared=0 refused refused"
check "with port_shared=1 another program opens the rig's port too, the DCD's still Hamlib's alone" \
    "$(opened_beside --set-conf=port_shared=1)" \
    "14074000 port_shared=1 dcd_port_shared=0 opened refused"
check "with dcd_port_shared=1 another program opens the DCD's port too, the rig's still Hamlib's alone" \
    "$(opened_beside --set-conf=dcd_port_shared=1)" \
    "14074000 port_shared=0 dcd_port_shared=1 refused opened"
check "with ptt_port_shared=1 alone the rig's port and the DCD's stay Hamlib's alone" \
    "$(opened_beside --set-conf=ptt_port_shared=1)" \
    "14074000 port_shared=0 dcd_port_shared=0 refused refused"

exit "$failures"
