# Changelog

## 0.2.1 - 2026-12-22

- Project page and contact in `--help`, the man pages and the source files.
- `make deb` builds the Debian/Ubuntu package.

## 0.2.0 - 2026-12-22

- Local MaxMind DB files (`database`, `--database`): GeoLite2, GeoIP2, DB-IP, IPinfo. When
  configured, no address is sent to any web service unless you ask for one.
- Field paths can list alternatives, as in `city.names.en | city`.
- `key_file` and `database` must be absolute or start with `~/`.

## 0.1.1 - 2026-12-22

- Read sessions from utmp where the system has one, like who(1). With
  systemd-logind, releases before systemd 254 (RHEL 8 and 9, Debian 12) showed no
  login time.
- Without utmp, show the terminal of SSH sessions.
- Fix the build with GCC 8 (RHEL 8).
- RPM packaging for RHEL 8, 9 and 10, their derivatives, and Fedora.

## 0.1.0 - 2026-12-22

- First version.
