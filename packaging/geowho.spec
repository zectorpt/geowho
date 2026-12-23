Name:           geowho
Version:        0.2.1
Release:        2%{?dist}
Summary:        Show who is logged on and where they are connecting from

# geowho is MIT. The header-only json library compiled into it is MIT AND CC0-1.0.
License:        MIT AND CC0-1.0
URL:            https://github.com/zectorpt/geowho
Source0:        %{url}/releases/download/v%{version}/%{name}-%{version}.tar.gz

BuildRequires:  gcc-c++
BuildRequires:  make
# nlohmann/json, header only: provided by json-devel, not needed at run time.
BuildRequires:  json-static
BuildRequires:  pkgconfig(libcurl)
BuildRequires:  pkgconfig(libmaxminddb)
BuildRequires:  pkgconfig(libsystemd)
# Tests
BuildRequires:  python3

%description
geowho lists login sessions, like who(1), and established SSH connections,
adding the approximate location, ISP and autonomous system of each remote
address.

Locations come from a local MaxMind DB file, without sending anything out, or
from a web service. Any service that answers in JSON can be added through a
configuration file.

%prep
%autosetup

%build
%{?set_build_flags}
%make_build SYSTEMD=yes MMDB=yes

%install
%make_install SYSTEMD=yes MMDB=yes PREFIX=%{_prefix} SYSCONFDIR=%{_sysconfdir}

%check
%{?set_build_flags}
make check SYSTEMD=yes MMDB=yes

%files
%license LICENSE
%doc README.md CHANGELOG.md
%{_bindir}/geowho
%{_mandir}/man1/geowho.1*
%{_mandir}/man5/geowho.conf.5*
%dir %{_sysconfdir}/geowho
%dir %{_sysconfdir}/geowho/providers.d
%config(noreplace) %{_sysconfdir}/geowho/geowho.conf

%changelog
* Wed Dec 23 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com> - 0.2.1-2
- License tag covers the header-only json library

* Tue Dec 22 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com> - 0.2.1-1
- First package
