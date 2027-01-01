RUSTC ?= rustc
PKG_CONFIG ?= pkg-config
QT_CFLAGS ?= $(shell $(PKG_CONFIG) --cflags Qt6Widgets)
QT_LIBS ?= $(shell $(PKG_CONFIG) --libs Qt6Widgets)
CXXFLAGS ?= -O2 -Wall -Wextra
VERSION := $(shell git describe --tags --abbrev=0 2>/dev/null || echo unknown)
FLAGS = $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -fPIC -I.build $(QT_CFLAGS) -DNOX_VERSION='"$(VERSION)"'
LIBS = $(QT_LIBS) -ldl -lpthread $(LDLIBS)
SOURCES := main.cpp monitor.h preferences.h .build/libxwis.a .build/qrc_i18n.cpp \
           .build/main.moc .build/generated_preferences.inc
PACKAGE := nox-alarm-linux-x86_64
TRANSLATIONS := translations/noxalarm_ru.ts translations/noxalarm_ko.ts
# Prefer system tools; fall back to the Debian/Ubuntu Qt6 locations when
# /usr/bin alternatives point at a missing Qt5 installation.
LUPDATE := $(shell lupdate -version >/dev/null 2>&1 && echo lupdate || echo /usr/lib/qt6/bin/lupdate)
LRELEASE := $(shell lrelease -version >/dev/null 2>&1 && echo lrelease || echo /usr/lib/qt6/bin/lrelease)
RCC := $(shell rcc -version >/dev/null 2>&1 && echo rcc || echo /usr/lib/qt6/libexec/rcc)
MOC := $(shell moc -version >/dev/null 2>&1 && echo moc || echo /usr/lib/qt6/libexec/moc)

nox-alarm: $(SOURCES)
	$(CXX) $(FLAGS) main.cpp .build/qrc_i18n.cpp .build/libxwis.a $(LDFLAGS) $(LIBS) -s -o .build/nox-alarm
	mv -f .build/nox-alarm $@

.build:
	mkdir -p $@

.build/libxwis.a: xwis.rs | .build
	$(RUSTC) --edition 2021 -O --crate-type staticlib $< -o $@

.build/qrc_i18n.cpp: $(TRANSLATIONS) translations/i18n.qrc defaults.ini | .build
	$(LRELEASE) $(TRANSLATIONS)
	$(RCC) translations/i18n.qrc -o $@

.build/main.moc: main.cpp | .build
	$(MOC) main.cpp -o $@

.build/generated_preferences.inc: preferences.h | .build
	$(MOC) preferences.h -o $@

.build/parser-test: xwis.rs | .build
	$(RUSTC) --edition 2021 --test $< -o $@

.build/ui-test: $(SOURCES) tests.inc
	$(CXX) $(FLAGS) -UNDEBUG -DNOX_TEST main.cpp .build/qrc_i18n.cpp .build/libxwis.a $(LDFLAGS) $(LIBS) -o $@

.PHONY: test package i18n
i18n:
	$(LUPDATE) main.cpp monitor.h preferences.h -ts $(TRANSLATIONS)
test: nox-alarm .build/parser-test .build/ui-test
	.build/parser-test
	QT_QPA_PLATFORM=offscreen timeout 45s .build/ui-test

package: nox-alarm
	test "$$(uname -m)" = x86_64
	mkdir -p dist
	tar --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$(or $(SOURCE_DATE_EPOCH),0)" \
		--transform='s,^,$(PACKAGE)/,' -czf dist/$(PACKAGE).tar.gz nox-alarm README.md
	cd dist && sha256sum $(PACKAGE).tar.gz > $(PACKAGE).tar.gz.sha256
