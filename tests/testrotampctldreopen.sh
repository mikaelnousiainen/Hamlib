#!/bin/sh
# Checks that rotctld and ampctld keep running when their device does not answer as they start, as rigctld does: each
# is started with a NET model whose far daemon is not running yet, so its first open fails. Each must stay running,
# answer the commands a client sets itself up with (\dump_caps, \dump_state) without the device, answer a read with
# the open's error on the same connection, and reach the device with the next read once the far daemon runs.
#
# Then that a device whose open fails after its port has opened is left closed and opened again before the next
# command: a stand-in for the far daemon (in Perl; that part is skipped without it) accepts each connection and drops
# it until it is switched on (SIGUSR1), and then answers as a far daemon of protocol 0. Each read made while it is off
# opens the port again, and the first read after it is switched on reaches it.

set -u

rotctld_port=24551
far_rotctld_port=24552
ampctld_port=24553
far_ampctld_port=24554
rot_stand_in_port=24555
amp_stand_in_port=24556

if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing"
    exit 0
fi

failed=0

# session talks to the daemon at the port given as applications do, over a socket and in the extended response
# protocol, and prints each answer's lines after the command: its arguments after the port are commands to send, each
# answered up to its RPRT line, or a shell command after "!", run before the next one
session() {
    LC_ALL=C perl -MIO::Socket::INET -e '
        my $port = shift @ARGV;
        my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!\n";
        $socket->autoflush(1);
        for my $step (@ARGV) {
            if ($step =~ /^!(.*)/) {
                system($1) == 0 or die "$1 failed\n";
                next;
            }
            print $socket "$step\n";
            local $SIG{ALRM} = sub { die "no reply to $step\n" };
            alarm 20;
            while (1) {
                my $line = <$socket>;
                defined $line or die "connection closed after $step\n";
                print "$step $line";
                last if $line =~ /^RPRT /;
            }
            alarm 0;
        }
    ' "$@" 2>&1
}

# answered tells whether a command's answer holds the line given
answered() {
    printf '%s\n' "$1" | grep -q -- "^$2"
}

# running tells whether the process of the pid given still runs
running() {
    kill -0 "$1" 2>/dev/null
}

# A NET rotator whose far rotctld is not running as rotctld starts
far_log=$(mktemp)
far_pid_file=$(mktemp)
rotctld_log=$(mktemp)
./rotctld -m 2 -r "127.0.0.1:$far_rotctld_port" -T 127.0.0.1 -t "$rotctld_port" -vvvv >"$rotctld_log" 2>&1 &
rotctld_pid=$!
sleep 2
if running "$rotctld_pid"; then
    output=$(session "$rotctld_port" '+\dump_caps' '+\dump_state' '+p' \
        "!./rotctld -m 1 -T 127.0.0.1 -t $far_rotctld_port >$far_log 2>&1 & echo \$! >$far_pid_file; sleep 1" '+p')
else
    output="rotctld exited as it started: $(tail -3 "$rotctld_log")"
fi
kill "$rotctld_pid" $(cat "$far_pid_file") 2>/dev/null
wait "$rotctld_pid" 2>/dev/null
rm -f "$far_log" "$far_pid_file" "$rotctld_log"

if answered "$output" '+\\dump_caps RPRT 0' && answered "$output" '+\\dump_state RPRT 0' \
        && answered "$output" '+p RPRT -6' && answered "$output" '+p Azimuth: 0.00' \
        && answered "$output" '+p RPRT 0'; then
    echo "PASS: rotctld kept running while its rotator did not answer, and reached it once it did"
else
    echo "FAIL: rotctld did not keep running, set a client up without its rotator, answer a read with the open's error"
    echo "(RPRT -6) and then read the position once the rotator answered, all on one connection"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

# A NET amplifier whose far ampctld is not running as ampctld starts
far_log=$(mktemp)
far_pid_file=$(mktemp)
ampctld_log=$(mktemp)
./ampctld -m 2 -r "127.0.0.1:$far_ampctld_port" -T 127.0.0.1 -t "$ampctld_port" -vvvv >"$ampctld_log" 2>&1 &
ampctld_pid=$!
sleep 2
if running "$ampctld_pid"; then
    output=$(session "$ampctld_port" '+\dump_caps' '+\dump_state' '+\get_powerstat' '+_' \
        "!./ampctld -m 1 -T 127.0.0.1 -t $far_ampctld_port >$far_log 2>&1 & echo \$! >$far_pid_file; sleep 1" '+_')
else
    output="ampctld exited as it started: $(tail -3 "$ampctld_log")"
fi
kill "$ampctld_pid" $(cat "$far_pid_file") 2>/dev/null
wait "$ampctld_pid" 2>/dev/null
rm -f "$far_log" "$far_pid_file" "$ampctld_log"

if answered "$output" '+\\dump_caps RPRT 0' && answered "$output" '+\\dump_state RPRT 0' \
        && answered "$output" '+\\get_powerstat RPRT -6' && answered "$output" '+_ RPRT -6' \
        && answered "$output" '+_ Info: Dummy amplifier'; then
    echo "PASS: ampctld kept running while its amplifier did not answer, and reached it once it did"
else
    echo "FAIL: ampctld did not keep running, set a client up without its amplifier, answer a read with the open's"
    echo "error (RPRT -6) and then read the amplifier's information once it answered, all on one connection"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

# stand_in runs a far daemon that accepts each connection and drops it until it is switched on with SIGUSR1, then
# answers \dump_state with the protocol 0 lines given and a read with the line given; it writes a line to the file
# given for each connection, an open of its port. It runs as the caller's background job itself, so that its pid is
# the stand-in's
stand_in() {
    exec env LC_ALL=C perl -MIO::Socket::INET -e '
        my ($port, $opens, $state, $read, $answer) = @ARGV;
        $state =~ s/\\n/\n/g;
        my $on = 0;
        $SIG{USR1} = sub { $on = 1 };
        my $server = IO::Socket::INET->new(LocalAddr => "127.0.0.1", LocalPort => $port, Listen => 5, ReuseAddr => 1)
            or die "listen: $!\n";
        while (1) {
            my $client = $server->accept() or next;
            open(my $log, ">>", $opens) or die "$opens: $!\n";
            print $log "open\n";
            close($log);
            if (!$on) {
                close($client);
                next;
            }
            $client->autoflush(1);
            while (my $line = <$client>) {
                if ($line =~ /^\\dump_state/) { print $client $state; }
                elsif ($line =~ /^\Q$read\E$/) { print $client "$answer\n"; }
                elsif ($line =~ /^q/) { last; }
            }
            close($client);
        }
    ' "$@"
}

# reopened tells whether a session read through a stand-in that was off, and then on: the reads made while it was off
# answered with an error, the one after it was switched on with the line given, and the stand-in's port opened by the
# daemon as it started and before each read made while off
reopened() {
    errors=$(printf '%s\n' "$1" | grep -c -- "^$2 RPRT -[0-9]")
    [ "$errors" -eq 2 ] && answered "$1" "$2 $3" && [ "$4" -eq 3 ]
}

# A NET rotator whose far daemon drops each connection as rotctld starts
opens=$(mktemp)
stand_in "$rot_stand_in_port" "$opens" '0\n2\n' 'p' "180.000000
10.000000" &
stand_in_pid=$!
sleep 1
rotctld_log=$(mktemp)
./rotctld -m 2 -r "127.0.0.1:$rot_stand_in_port" -T 127.0.0.1 -t "$rotctld_port" -vvvv >"$rotctld_log" 2>&1 &
rotctld_pid=$!
sleep 2
if running "$rotctld_pid"; then
    output=$(session "$rotctld_port" '+p' '+p' "!kill -USR1 $stand_in_pid" '+p')
else
    output="rotctld exited as it started: $(tail -3 "$rotctld_log")"
fi
kill "$rotctld_pid" 2>/dev/null
wait "$rotctld_pid" 2>/dev/null
kill "$stand_in_pid" 2>/dev/null
wait "$stand_in_pid" 2>/dev/null
opened=$(grep -c "^open" "$opens")
rm -f "$opens" "$rotctld_log"

if reopened "$output" '+p' 'Azimuth: 180.00' "$((opened - 1))"; then
    echo "PASS: rotctld opened its rotator again before each read while its open failed, and reached it once it answered"
else
    echo "FAIL: rotctld did not answer both reads while its rotator dropped the connection with an error, opening it again"
    echo "before each, and then read its position: $opened opens, want 4, the last for the read that reached it"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

# A NET amplifier whose far daemon drops each connection as ampctld starts
opens=$(mktemp)
stand_in "$amp_stand_in_port" "$opens" '0\n' '_' "Stand-in amplifier" &
stand_in_pid=$!
sleep 1
ampctld_log=$(mktemp)
./ampctld -m 2 -r "127.0.0.1:$amp_stand_in_port" -T 127.0.0.1 -t "$ampctld_port" -vvvv >"$ampctld_log" 2>&1 &
ampctld_pid=$!
sleep 2
if running "$ampctld_pid"; then
    output=$(session "$ampctld_port" '+_' '+_' "!kill -USR1 $stand_in_pid" '+_')
else
    output="ampctld exited as it started: $(tail -3 "$ampctld_log")"
fi
kill "$ampctld_pid" 2>/dev/null
wait "$ampctld_pid" 2>/dev/null
kill "$stand_in_pid" 2>/dev/null
wait "$stand_in_pid" 2>/dev/null
opened=$(grep -c "^open" "$opens")
rm -f "$opens" "$ampctld_log"

if reopened "$output" '+_' 'Info: Stand-in amplifier' "$((opened - 1))"; then
    echo "PASS: ampctld opened its amplifier again before each read while its open failed, and reached it once it answered"
else
    echo "FAIL: ampctld did not answer both reads while its amplifier dropped the connection with an error, opening it"
    echo "again before each, and then read its information: $opened opens, want 4, the last for the read that reached it"
    printf '%s\n' "$output" | grep -v "^$" | head -20
    failed=1
fi

exit "$failed"
