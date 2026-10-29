#!/bin/sh
# Checks that rigctld answers \chk_vfo with the asking client's own VFO mode while another client's command waits for
# the daemon: one client in VFO mode and one not each ask while the other's next command waits behind a third's \pause.

set -u

port=24545
if ! command -v perl >/dev/null 2>&1; then
    echo "SKIP: perl is missing"
    exit 0
fi

rigctld_log=$(mktemp)
./rigctld -m 1 -t "$port" >"$rigctld_log" 2>&1 &
rigctld_pid=$!

# Raw protocol clients, as applications talk to rigctld: rigctl's own network backend asks \chk_vfo only as it opens
output=$(LC_ALL=C perl -MIO::Socket::INET -MTime::HiRes=sleep -e '
    my ($port) = @ARGV;
    sub connect_to_rigctld {
        for (1 .. 50) {
            my $socket = IO::Socket::INET->new(PeerAddr => "127.0.0.1", PeerPort => $port);
            if ($socket) { $socket->autoflush(1); return $socket; }
            sleep 0.1;
        }
        die "connect: $!\n";
    }
    sub reply {
        my ($socket) = @_;
        local $SIG{ALRM} = sub { die "no reply\n" };
        alarm 10;
        my $reply = <$socket>;
        alarm 0;
        defined $reply or die "connection closed\n";
        $reply =~ s/\s+$//;
        return $reply;
    }
    my $vfo_mode = connect_to_rigctld();
    my $holder = connect_to_rigctld();
    my $plain = connect_to_rigctld();
    print $vfo_mode "\\set_vfo_opt 1\n";
    print "set_vfo_opt ", reply($vfo_mode), "\n";
    print $plain "\\chk_vfo\n";
    print "plain alone ", reply($plain), "\n";
    print $vfo_mode "\\chk_vfo\n";
    print "vfo_mode alone ", reply($vfo_mode), "\n";

    # The plain client asks first, then the VFO mode client sends a command; both wait behind the pause
    print $holder "\\pause 1\n";
    sleep 0.3;
    print $plain "\\chk_vfo\n";
    sleep 0.3;
    print $vfo_mode "f VFOA\n";
    print "plain waiting ", reply($plain), "\n";
    reply($vfo_mode);
    reply($holder);

    # And the other way round
    print $holder "\\pause 1\n";
    sleep 0.3;
    print $vfo_mode "\\chk_vfo\n";
    sleep 0.3;
    print $plain "f\n";
    print "vfo_mode waiting ", reply($vfo_mode), "\n";
    reply($plain);
    reply($holder);
' "$port" 2>&1)

kill "$rigctld_pid" 2>/dev/null
wait "$rigctld_pid" 2>/dev/null
rm -f "$rigctld_log"

expected="set_vfo_opt RPRT 0
plain alone 0
vfo_mode alone 1
plain waiting 0
vfo_mode waiting 1"
if [ "$output" = "$expected" ]; then
    printf '%s\n' "PASS: each client's \\chk_vfo answered its own VFO mode while the other's command waited"
    exit 0
fi
printf '%s\n' "FAIL: \\chk_vfo answered another client's VFO mode; want, then got:"
printf '%s\n--\n%s\n' "$expected" "$output"
exit 1
