#!/bin/sh
# Checks that Hamlib's NET amplifier client opens against ampctld: ampctl -m 2 opens through ampctld running the
# dummy amplifier, reads its information and closes. The client reads ampctld's answer to \dump_state by its protocol
# version: protocol 0, ampctld's, is the version alone, and a later one ends with the "done" line rigctld and rotctld
# end theirs with, which a stand-in for ampctld gives here (in Perl; that part is skipped without it).

set -u

port=24546
stand_in_port=24547
failed=0

./ampctld -m 1 -T 127.0.0.1 -t "$port" >/dev/null 2>&1 &
ampctld_pid=$!
sleep 1

output=$(./ampctl -m 2 -r "127.0.0.1:$port" _ 2>&1)
status=$?
kill "$ampctld_pid" 2>/dev/null
wait "$ampctld_pid" 2>/dev/null

if [ "$status" -eq 0 ] && [ "$output" = "Dummy amplifier" ]; then
    echo "PASS: ampctl -m 2 opens through ampctld and reads the dummy amplifier's information"
else
    echo "FAIL: ampctl -m 2 through ampctld exited with $status, want 0, and gave:"
    printf '%s\n' "$output"
    failed=1
fi

if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing for the protocol 1 stand-in"
    exit "$failed"
fi

# A stand-in for an ampctld of protocol 1: its \dump_state answer is the version, the model and "done"
LC_ALL=C perl -MIO::Socket::INET -e '
    my ($port) = @ARGV;
    my $server = IO::Socket::INET->new(LocalAddr => "127.0.0.1", LocalPort => $port, Listen => 1, ReuseAddr => 1)
        or die "listen: $!\n";
    local $SIG{ALRM} = sub { exit 1 };
    alarm 20;
    my $client = $server->accept() or die "accept: $!\n";
    $client->autoflush(1);
    while (my $line = <$client>) {
        if ($line =~ /^\\dump_state/) { print $client "1\n1\ndone\n"; }
        elsif ($line =~ /^_/) { print $client "Stand-in amplifier\n"; }
        elsif ($line =~ /^q/) { last; }
    }
' "$stand_in_port" &
stand_in_pid=$!
sleep 1

output=$(./ampctl -m 2 -r "127.0.0.1:$stand_in_port" _ 2>&1)
status=$?
kill "$stand_in_pid" 2>/dev/null
wait "$stand_in_pid" 2>/dev/null

if [ "$status" -eq 0 ] && [ "$output" = "Stand-in amplifier" ]; then
    echo "PASS: ampctl -m 2 reads a protocol 1 answer up to its done line"
else
    echo "FAIL: ampctl -m 2 against the protocol 1 stand-in exited with $status, want 0, and gave:"
    printf '%s\n' "$output"
    failed=1
fi

exit "$failed"
