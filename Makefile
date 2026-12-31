RUSTC ?= rustc
PKG_CONFIG ?= pkg-config
QT_CFLAGS ?= $(shell $(PKG_CONFIG) --cflags Qt6Widgets)
QT_LIBS ?= $(shell $(PKG_CONFIG) --libs Qt6Widgets)
CXXFLAGS ?= -O2 -Wall -Wextra
VERSION := $(shell git describe --tags --abbrev=0 2>/dev/null || echo unknown)
FLAGS = $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -fPIC $(QT_CFLAGS) -DNOX_VERSION='"$(VERSION)"'
LIBS = $(QT_LIBS) -ldl -lpthread $(LDLIBS)
SOURCES := main.cpp monitor.h preferences.h .build/libxwis.a
PACKAGE := nox-alarm-linux-x86_64

nox-alarm: $(SOURCES)
	$(CXX) $(FLAGS) main.cpp .build/libxwis.a $(LDFLAGS) $(LIBS) -s -o .build/nox-alarm
	mv -f .build/nox-alarm $@

.build:
	mkdir -p $@

.build/libxwis.a: xwis.rs | .build
	$(RUSTC) --edition 2021 -O --crate-type staticlib $< -o $@

.build/parser-test: xwis.rs | .build
	$(RUSTC) --edition 2021 --test $< -o $@

.build/ui-test: $(SOURCES) tests.inc
	$(CXX) $(FLAGS) -UNDEBUG -DNOX_TEST main.cpp .build/libxwis.a $(LDFLAGS) $(LIBS) -o $@

.PHONY: test package
test: nox-alarm .build/parser-test .build/ui-test
	.build/parser-test
	QT_QPA_PLATFORM=offscreen timeout 45s .build/ui-test

package: nox-alarm
	test "$$(uname -m)" = x86_64
	mkdir -p dist
	tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$(or $(SOURCE_DATE_EPOCH),0)" \
		--transform='s,^,$(PACKAGE)/,' -czf dist/$(PACKAGE).tar.gz nox-alarm README.md
	cd dist && sha256sum $(PACKAGE).tar.gz > $(PACKAGE).tar.gz.sha256
