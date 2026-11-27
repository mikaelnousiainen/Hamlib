#!/bin/sh
# Checks that rigctld opens a rig once when it answers only after rigctld's own opens have failed: an
# emulated IC-7610 over TCP, with async data enabled, is not there while rigctld starts and while a
# client's first command opens it again, then answers. (A rig there that answers nothing is opened all
# the same, as one switched off is.) The client's next command opens the rig, and
# rigctld must take it as open from then on: never ask to open it again, which closes it, and run one
# async data handler for it, not one beside each reopen.

set -u

rig_port=24543
port=24544
if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing"
    exit 0
fi

rig_log=$(mktemp)
rigctld_log=$(mktemp)

# The emulated rig: answers the CI-V commands an IC-7610 backend sends while opening and reading the
# frequency, once SIGUSR2 has told it to; until then it reads them and answers nothing
LC_ALL=C perl -MIO::Socket::INET -MIO::Select -e '
    my ($port) = @ARGV;
    $| = 1;
    my $answering = 0;
    $SIG{USR2} = sub { $answering = 1 };
    print "started\n";
    # A rig that answers nothing is opened all the same: until it answers, it is not even there
    select(undef, undef, undef, 0.1) until $answering;
    my $server = IO::Socket::INET->new(LocalAddr => "127.0.0.1", LocalPort => $port, Listen => 5,
                                       ReuseAddr => 1) or die "listen: $!";
    print "listening\n";
    my $select = IO::Select->new($server);
    my %pending;
    my $freq = pack("C5", 0x00, 0x40, 0x07, 0x14, 0x00);
    sub reply { my ($socket, $payload) = @_; syswrite($socket, "\xfe\xfe\xe0\x98" . $payload . "\xfd") }
    while (1) {
        for my $socket ($select->can_read(0.1)) {
            if ($socket == $server) {
                my $client = $server->accept or next;
                $select->add($client);
                $pending{$client} = "";
                print "connection\n";
                next;
            }
            my $n = sysread($socket, my $data, 256);
            if (!$n) {
                $select->remove($socket);
                delete $pending{$socket};
                close $socket;
                next;
            }
            $pending{$socket} .= $data;
            while ($pending{$socket} =~ s/^.*?(\xfe\xfe\x98\xe0([^\xfd]*)\xfd)//s) {
                my $command = $2;
                next unless $answering;
                my ($cmd, $sub) = unpack("C C", $command . "\0");
                if ($cmd == 0x03) { reply($socket, "\x03" . $freq) }
                elsif ($cmd == 0x25) { reply($socket, pack("C C", $cmd, $sub) . $freq) }
                elsif ($cmd == 0x07) { reply($socket, pack("C C C", $cmd, $sub, 0)) }
                elsif ($cmd == 0x14) { reply($socket, pack("C C C C", $cmd, $sub, 0, 0)) }
                else { reply($socket, "\xfb") }
            }
        }
    }
' "$rig_port" >"$rig_log" 2>&1 &
rig_pid=$!
for _ in 1 2 3 4 5 6 7 8 9 10; do
    grep -q "^started" "$rig_log" && break
    sleep 0.3
done

./rigctld -m 3078 -r "127.0.0.1:$rig_port" -t "$port" -C async=1 -C cache_timeout=0 -vvvvv \
    >"$rigctld_log" 2>&1 &
rigctld_pid=$!

output=$(LC_ALL=C perl -MIO::Socket::INET -e '
    my ($port, $rig, $log) = @ARGV;
    sub wait_for_log {
        my ($pattern) = @_;
        for (1 .. 300) {
            open(my $file, "<", $log) or die "log: $!";
            local $/;
            my $text = <$file>;
            close $file;
            return if $text =~ $pattern;
            select(undef, undef, undef, 0.1);
        }
        die "rigctld never logged $pattern\n";
    }
    wait_for_log(qr/listening on port/);
    my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port) or die "connect: $!";
    print $socket "f\n";
    {
        local $SIG{ALRM} = sub { die "no reply while the rig was silent\n" };
        alarm 60;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed while the rig was silent\n";
        print "silent $reply";
    }
    wait_for_log(qr/rig not open\.\.\.trying to reopen/);
    kill "USR2", $rig;
    sleep 11;   # until the rig listens, and rigctld opens it again: not within 10 seconds of its last open
    for (1 .. 4) {
        print $socket "f\n";
        local $SIG{ALRM} = sub { die "no reply\n" };
        alarm 20;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed\n";
        print "f $reply";
    }
' "$port" "$rig_pid" "$rigctld_log" 2>&1)

kill "$rigctld_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
kill "$rig_pid" 2>/dev/null
wait "$rig_pid" 2>/dev/null

frequencies=$(printf '%s\n' "$output" | grep -c "^f 14074000")
open_again=$(grep -c "rig_open returning2(-1)" "$rigctld_log")
started=$(grep -c "Starting async data handler thread" "$rigctld_log")
stopped=$(grep -c "Stopping async data handler thread" "$rigctld_log")
rm -f "$rig_log" "$rigctld_log"

if [ "$frequencies" -eq 4 ] && [ "$open_again" -eq 0 ] && [ "$started" -eq 1 ]; then
    echo "PASS: the rig was opened once, with one async data handler, and every read answered"
    exit 0
fi
echo "FAIL: $frequencies of 4 reads answered; rigctld asked $open_again times to open the rig while it was"
echo "open, want none; $started async data handlers started and $stopped stopped, want one started"
printf '%s\n' "$output" | grep -v "^$" | head -20
exit 1
