# geowho

Like `who`, but it tells you where people are connecting from.

```
$ geowho
USER      TTY       LOGIN             FROM             LOCATION
alice     pts/0     2026-12-22 09:14  198.51.100.7     PT, Lisbon, Oeiras - Example ISP (AS64500)
bob       pts/1     2026-12-22 10:02  192.168.1.5      private

CONNS  SSH PEER         LOCATION
    2  198.51.100.7     PT, Lisbon, Oeiras - Example ISP (AS64500)
    1  192.168.1.5      private
```

(Illustrative output with documentation addresses.)

- Login sessions from utmp, like `who`, or from systemd-logind on distributions that dropped `/run/utmp`.
- Established SSH connections straight from the kernel, independent of the session list.
- Works offline with a local MaxMind DB (GeoLite2, DB-IP, IPinfo): no address leaves the server.
- Or uses a web service, and you can add any JSON API with a few lines of configuration.
- Ordered fallback between providers, local cache, JSON output.
- Private addresses are never sent anywhere.

## Install

The packages are on the [releases page](https://github.com/zectorpt/geowho/releases),
for x86-64. On other architectures, build from source.

### RHEL, AlmaLinux, Rocky Linux 8, 9 and 10, Fedora

```sh
sudo dnf install https://github.com/zectorpt/geowho/releases/download/v0.2.1/geowho-0.2.1-1.el8.x86_64.rpm
```

The same package works on all of them.

### Ubuntu 24.04 or later, Debian 13 or later

```sh
curl -LO https://github.com/zectorpt/geowho/releases/download/v0.2.1/geowho_0.2.1-1_amd64.deb
sudo apt install ./geowho_0.2.1-1_amd64.deb
```

On older releases, build the package as shown below.

### Build the packages yourself

RPM (on Fedora, skip the first line and `--enablerepo=crb`; on version 8, that
repository is called `powertools`, and on RHEL itself it is CodeReady Linux Builder):

```sh
sudo dnf install epel-release     # RHEL: see https://docs.fedoraproject.org/en-US/epel/
sudo dnf --enablerepo=crb install rpm-build gcc-c++ make tar libcurl-devel systemd-devel json-devel libmaxminddb-devel python3
make rpm                          # result in rpmbuild/RPMS/
```

EPEL and CRB are only needed to build, not to install.

Ubuntu and Debian, on the release where you will install it:

```sh
sudo apt install build-essential debhelper pkgconf libcurl4-openssl-dev nlohmann-json3-dev libmaxminddb-dev libsystemd-dev python3
make deb                          # result in debbuild/
```

### From source

A C++17 compiler (GCC 8 or later), make, pkg-config, libcurl, nlohmann-json and,
optionally, libmaxminddb (local databases) and libsystemd (systems without utmp).

```sh
# Debian/Ubuntu
sudo apt install g++ make pkg-config libcurl4-openssl-dev nlohmann-json3-dev libmaxminddb-dev libsystemd-dev
# Arch
sudo pacman -S base-devel curl nlohmann-json libmaxminddb

make
make check          # needs python3
sudo make install   # PREFIX=/usr/local by default
```

## Keep addresses on your server

Point `geowho` at one or more `.mmdb` files, in `/etc/geowho/geowho.conf` or
`~/.config/geowho/geowho.conf`:

```ini
[geowho]
database = /usr/share/GeoIP/GeoLite2-City.mmdb, /usr/share/GeoIP/GeoLite2-ASN.mmdb
```

That is all: web services are no longer used, unless you also ask for one with
`provider = local, ipwhois`. To try a file without configuring anything, use
`geowho -d FILE.mmdb`.

| Database | Has | Needs |
|---|---|---|
| [GeoLite2](https://dev.maxmind.com/geoip/geolite2-free-geolocation-data) City + ASN | city, ISP | a free account and `geoipupdate` |
| [DB-IP Lite](https://db-ip.com/db/lite.php) City + ASN | city, ISP | attribution |
| [IPinfo Lite](https://ipinfo.io/lite) | country, ISP | a free token, attribution |

Keep the files up to date; `geowho -v` shows their date.

## Add your own API

`~/.config/geowho/providers.d/myapi.conf`, or `/etc/geowho/providers.d/` for everyone:

```ini
[provider myapi]
url     = https://api.example.com/v1/{ip}?token={key}
key_env = MYAPI_TOKEN
country = country_code
city    = location.city
isp     = network.0.name
```

Test it with `geowho -p myapi --no-cache -v 8.8.8.8`, then make it the default in
`~/.config/geowho/geowho.conf`:

```ini
[geowho]
provider = myapi, ipwhois
```

See `man geowho.conf`. Definitions for other services are welcome as pull requests.

## Privacy

Without a local database, looking up an address sends it to the provider you selected
(by default [ipwho.is](https://ipwhois.io), over HTTPS). IP addresses may be personal
data under laws such as the GDPR. Use a local database or `--no-lookup` if that is a
problem. The built-in `ip-api` provider uses unencrypted HTTP and does not
allow commercial use, which is why it is not the default.

IP geolocation is an estimate: do not use it as the only basis for access control.

## Alternatives

- `who | nali`: [nali](https://github.com/zu1k/nali) adds the location to any text that
  contains IP addresses.
- [seclog-linux](https://github.com/arn-c0de/seclog-linux): SSH login notifications, with a
  report of open connections by country.
- [RustNet](https://github.com/domcyrus/rustnet): live monitor of all network connections.

`geowho` is for the question "who is on this server right now, and from where?".

## Contact

Bugs and ideas: [issues](https://github.com/zectorpt/geowho/issues), or
José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>.
Hide the addresses of your users before posting any output.

## License

MIT
