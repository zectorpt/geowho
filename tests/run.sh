#!/bin/sh
# End-to-end tests against a local fake API. Needs python3.
set -u
bin=$1; dir=$(dirname "$0"); tmp=$(mktemp -d); fail=0
export XDG_CONFIG_HOME="$tmp/config" XDG_CACHE_HOME="$tmp/cache" HOME="$tmp"
export no_proxy=127.0.0.1 NO_PROXY=127.0.0.1 KEY_FOR_TEST='s3cr&t' TZ=UTC
: >"$tmp/log"
python3 "$dir/mock.py" "$tmp/log" >"$tmp/port" & pid=$!
trap 'kill $pid 2>/dev/null; rm -rf "$tmp"' EXIT
i=0; while [ ! -s "$tmp/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i+1)); done
port=$(cat "$tmp/port")
fields='country = geo.0.cc
city = geo.0.city
isp = net.isp
asn = net.asn
success = ok=true'
cat >"$tmp/c.conf" <<C
[geowho]
provider = good
[provider good]
url = http://127.0.0.1:$port/good/{ip}?key={key}
key = a b&c
$fields
[provider limit]
url = http://127.0.0.1:$port/limit/{ip}
$fields
[provider auth]
url = http://127.0.0.1:$port/auth/{ip}
header = Authorization: Bearer {key}
key_env = KEY_FOR_TEST
$fields
[provider dead]
url = http://127.0.0.1:1/{ip}
$fields
C
g() { "$bin" -c "$tmp/c.conf" "$@"; }
ok() { # description, expected status, expected text, args...
    d=$1; st=$2; want=$3; shift 3
    out=$(g "$@" 2>&1); rc=$?
    case "$out" in *"$want"*) m=1 ;; *) m=0 ;; esac
    if [ $rc -eq "$st" ] && [ $m = 1 ]; then echo "ok   $d"; else
        echo "FAIL $d (status $rc)"; echo "$out"; fail=1; fi
}
loc='PT, Oei[31mras - Test ISP (AS64500)'
ok "lookup, control characters stripped" 0 "8.8.8.8          $loc" --no-cache 8.8.8.8
ok "header key from environment" 0 "$loc" --no-cache -p auth 8.8.8.8
ok "fallback after 429" 0 "$loc" --no-cache -p limit,good 8.8.8.8
ok "all providers down" 1 "?" --no-cache -p dead 8.8.8.8
ok "private address" 0 "private" 10.0.0.1
ok "not an address" 2 "not an IP address" 'x/../y'
ok "unknown provider" 2 "unknown provider" -p nope 8.8.8.8
ok "verbose hides key" 0 "key=***" --no-cache -v 8.8.8.8
: >"$tmp/log"
g -p limit --no-cache 8.8.8.8 8.8.4.4 1.1.1.1 >/dev/null 2>&1
[ "$(wc -l <"$tmp/log")" -eq 1 ] && echo "ok   rate-limited provider asked once" || { echo "FAIL rate limit"; fail=1; }
: >"$tmp/log"
if [ "$(id -u)" -ne 0 ]; then
    g 8.8.8.8 >/dev/null; g 8.8.8.8 >/dev/null
    [ "$(wc -l <"$tmp/log")" -eq 1 ] && echo "ok   cache" || { echo "FAIL cache"; fail=1; }
    mkdir -p "$tmp/config/geowho/providers.d"
    printf '[provider mine]\nurl = https://example.org/{ip}\ncity = c\n' >"$tmp/config/geowho/providers.d/mine.conf"
    ok "providers.d" 0 "mine" -l
fi
if [ "$(uname -m)" = x86_64 ]; then
    python3 "$dir/mkutmp.py" "$tmp/utmp"
    ok "utmp session" 0 "alice     pts/0     2023-11-14 22:13  8.8.8.8          $loc" --no-cache -s -f "$tmp/utmp"
    ok "utmp address behind host name" 0 "carol     pts/2     2023-11-14 22:13  8.8.4.4 " -n -s -f "$tmp/utmp"
    ok "JSON" 0 '"asn": "AS64500"' --no-cache -j -s -f "$tmp/utmp"
    case "$(g -n -s -f "$tmp/utmp")" in *dead*|*reboot*) echo "FAIL utmp filter"; fail=1 ;; *) echo "ok   utmp filter" ;; esac
fi
if "$bin" --version | grep -q 'local databases: yes'; then
    for k in city asn flat; do python3 "$dir/mkmmdb.py" $k "$tmp/$k.mmdb"; done
    head -c 200 "$tmp/city.mmdb" >"$tmp/broken.mmdb"
    # "provider =" undoes any choice made in /etc
    { sed 's/^provider = good/provider =/' "$tmp/c.conf"; printf '[provider files]\ndatabase = %s\ncity = country.names.en\n' "$tmp/city.mmdb"; } >"$tmp/d.conf"
    sed "s|^provider =\$|&\ndatabase = $tmp/city.mmdb, $tmp/asn.mmdb|" "$tmp/d.conf" >"$tmp/e.conf"
    sed 's/^provider =$/provider = good/' "$tmp/e.conf" >"$tmp/w.conf"
    : >"$tmp/log"
    ok "database: city and ASN files" 0 '8.8.8.8          PT, Lisbon, Oei[31mras - Local ISP (AS64500)' -d "$tmp/city.mmdb,$tmp/asn.mmdb" 8.8.8.8
    ok "database: single flat file" 0 'PT - Flat ISP (AS64501)' -d "$tmp/flat.mmdb" 8.8.8.8
    ok "database: IPv6" 0 '2001:4860::1     ES' -d "$tmp/city.mmdb" 2001:4860::1
    ok "database: address not found" 1 'not in the database' -d "$tmp/city.mmdb" 1.1.1.1
    ok "database: missing file" 1 'No such file' -d "$tmp/none.mmdb" 8.8.8.8
    ok "database: damaged file" 1 '?' -d "$tmp/broken.mmdb" 8.8.8.8
    ok "database: chosen when configured" 0 'Local ISP' -c "$tmp/e.conf" 8.8.8.8
    ok "database: custom fields" 0 '8.8.8.8          Portugal' -c "$tmp/d.conf" -p files 8.8.8.8
    ok "database: warns when not used" 0 'warning: the configured database is not used' -c "$tmp/w.conf" -n 8.8.8.8
    [ ! -s "$tmp/log" ] && echo "ok   database: no request left the machine" || { echo "FAIL a request was sent"; cat "$tmp/log"; fail=1; }
    ok "database: web service as fallback" 0 "$loc" --no-cache -c "$tmp/e.conf" -p local,good 1.1.1.1
    ok "database: needed by 'local'" 2 "needs a database" -c "$tmp/d.conf" -p local 8.8.8.8
fi
exit $fail
