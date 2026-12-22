# geowho - SPDX-License-Identifier: MIT
# https://github.com/zectorpt/geowho
VERSION    = 0.2.1
PREFIX    ?= /usr/local
BINDIR    ?= $(PREFIX)/bin
MANDIR    ?= $(PREFIX)/share/man
SYSCONFDIR ?= /etc
CXX       ?= g++
CXXFLAGS  ?= -O2 -g
PKG_CONFIG ?= pkg-config
# Optional features: auto, yes or no
SYSTEMD   ?= auto
MMDB      ?= auto

ifeq ($(SYSTEMD),auto)
SYSTEMD := $(shell $(PKG_CONFIG) --exists libsystemd && echo yes || echo no)
endif
ifeq ($(MMDB),auto)
MMDB := $(shell $(PKG_CONFIG) --exists libmaxminddb && echo yes || echo no)
endif

DEFS = -DGEOWHO_VERSION='"$(VERSION)"' -DSYSCONFDIR='"$(SYSCONFDIR)"'
CFL := $(shell $(PKG_CONFIG) --cflags libcurl)
LIBS := $(shell $(PKG_CONFIG) --libs libcurl)
ifeq ($(SYSTEMD),yes)
DEFS += -DHAVE_SYSTEMD -DLIBSYSTEMD_VERSION=$(shell $(PKG_CONFIG) --modversion libsystemd | sed 's/[^0-9].*//')
CFL  += $(shell $(PKG_CONFIG) --cflags libsystemd)
LIBS += $(shell $(PKG_CONFIG) --libs libsystemd)
endif

ifeq ($(MMDB),yes)
DEFS += -DHAVE_MMDB
CFL  += $(shell $(PKG_CONFIG) --cflags libmaxminddb)
LIBS += $(shell $(PKG_CONFIG) --libs libmaxminddb)
endif
# Before GCC 9 (RHEL 8), std::filesystem is in a library of its own.
ifeq ($(shell $(CXX) -dumpversion | cut -d. -f1),8)
LIBS += -lstdc++fs
endif

ALL_CXXFLAGS = -std=c++17 -Wall -Wextra $(CFL) $(CXXFLAGS)
CORE = src/net.o src/sessions.o src/config.o src/mmdb.o src/lookup.o

all: geowho

geowho: src/main.o $(CORE)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LIBS)

tests/unit: tests/unit.o $(CORE)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) -o $@ $^ $(LIBS)

%.o: %.cpp $(wildcard src/*.hpp) Makefile
	$(CXX) $(CPPFLAGS) $(DEFS) $(ALL_CXXFLAGS) -c -o $@ $<

check: geowho tests/unit
	./tests/unit
	sh tests/run.sh ./geowho

install: geowho
	install -d $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)/man1 $(DESTDIR)$(MANDIR)/man5 \
		$(DESTDIR)$(SYSCONFDIR)/geowho/providers.d
	install -m 755 geowho $(DESTDIR)$(BINDIR)/geowho
	install -m 644 man/geowho.1 $(DESTDIR)$(MANDIR)/man1/geowho.1
	install -m 644 man/geowho.conf.5 $(DESTDIR)$(MANDIR)/man5/geowho.conf.5
	test -e $(DESTDIR)$(SYSCONFDIR)/geowho/geowho.conf || \
		install -m 644 conf/geowho.conf $(DESTDIR)$(SYSCONFDIR)/geowho/geowho.conf

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/geowho $(DESTDIR)$(MANDIR)/man1/geowho.1 \
		$(DESTDIR)$(MANDIR)/man5/geowho.conf.5

clean:
	rm -f geowho tests/unit src/*.o tests/*.o

# Release tarball, and RPM packages under rpmbuild/.
DIST = .github .gitignore CHANGELOG.md LICENSE Makefile README.md conf debian man packaging src tests
dist: clean
	tar --owner=0 --group=0 --sort=name --exclude=__pycache__ \
		--transform 's,^,geowho-$(VERSION)/,' -czf geowho-$(VERSION).tar.gz $(DIST)

RPMBUILD ?= rpmbuild
rpm: dist
	$(RPMBUILD) -ba --define '_topdir $(CURDIR)/rpmbuild' --define '_sourcedir $(CURDIR)' \
		packaging/geowho.spec

# Debian/Ubuntu package for the release this runs on, under debbuild/.
deb: dist
	rm -rf debbuild
	mkdir debbuild
	cp geowho-$(VERSION).tar.gz debbuild/geowho_$(VERSION).orig.tar.gz
	tar -C debbuild -xzf geowho-$(VERSION).tar.gz
	cd debbuild/geowho-$(VERSION) && dpkg-buildpackage -us -uc

.PHONY: all check install uninstall clean dist rpm deb
