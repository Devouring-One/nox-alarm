# Nox Alarm for KDE Plasma

Monitors XWIS Nox servers and notifies you about players joining/leaving the
network, games being created/closed, and player-count thresholds being crossed.

## Run

```sh
~/src/nox-alarm/nox-alarm
```

Requires Qt 6 Widgets, `curl`, `notify-send` (notifications) and `paplay`
(sound). No compiler needed to run.

## How it works

- Polls `http://xwis.net/nox/online` every 30 or 60 seconds (selectable in
  settings). The source is plain HTTP,
  so data authenticity is not guaranteed. The Rust parser reads literals only
  (no JavaScript execution).
- Shows Nox records (SKU 16 and 37). The host is matched by name against the
  channel owner `#Name's_game`.
- The app opens the Games tab; **Minimize to tray** hides it to the tray when
  a system tray is available.
- Events are configurable per type in settings; the first successful snapshot
  never triggers notifications.
- **Check for updates** compares the embedded version against the latest
  GitHub release and, on request, downloads and installs it in place (the
  archive is verified with SHA-256 before the binary is replaced).

## Settings

Stored in `$XDG_CONFIG_HOME/NoxAlarm/Nox Alarm.conf`
(default `~/.config/NoxAlarm/Nox Alarm.conf`).

- **Events and display** — autostart at login (with optional start-in-tray),
  toggles for join/leave, game enter/leave and game create/close events,
  hide the hosts tab, polling interval (30/60 s), sound for all notifications. Interface language
  (English / Русский / 한국어) changes immediately.
- **Counts** — per-server thresholds: alert when the XWIS channel player count
  (excluding the host) crosses from ≤ X to > X. Ignored players count toward
  the total.
- **Ignore** — per-player filtering of events and notifications; case-
  insensitive. Also hides names in lists.
- **Columns** — visible fields, sorting and per-tab drag-and-drop column order
  for players, hosts and games tables.
- **Sounds** — per-event sound selection (system, silent, or a file); short
  WAV or Ogg Vorbis recommended. Only the path is stored.

## Rebuilding

`make` uses local Qt and Rust headers from `.build/usr`. To recreate that
directory on Ubuntu 26.04 with `g++`, `make` and `libllvm21`:

```sh
mkdir -p .build
(
  cd .build || exit 1
  apt download rustc-1.93 libstd-rust-1.93-dev libstd-rust-1.93 qt6-base-dev &&
  for f in *.deb; do dpkg-deb -x "$f" . || exit 1; done
)
make
make test
```

Verify decoding against a live snapshot:

```sh
curl -q --compressed -fsS --max-time 12 http://xwis.net/nox/online | .build/ui-test --snapshot
```

The UI test briefly opens a window with temporary settings and stubs
`notify-send`/`paplay` inside the test process. Use `.build/ui-test
--live-audio` to check one real notification and sound.

## Translations

UI strings use Qt Linguist. Translations live in `translations/*.ts` and
are compiled into the binary. After changing UI strings run:

```sh
make i18n        # refresh .ts files from sources (needs qt6-l10n-tools)
```

then fill in the new entries with Qt Linguist (`linguist translations/noxalarm_ru.ts`).
