# Nox Alarm

Monitors XWIS Nox servers and notifies you about players joining/leaving the
network, games being created/closed, and player-count thresholds being crossed.

## Run

Download the x86-64 package for your system from [Releases](https://github.com/Devouring-One/nox-alarm/releases).

- **Windows 10/11** (1809 or newer): extract the entire ZIP into a writable folder
  and run `nox-alarm.exe`. Keep the bundled `curl.exe`, DLLs and plugin folders
  alongside it. Installing updates requires Windows PowerShell, which may not
  be available under Wine.
- **Linux AppImage**: `chmod +x nox-alarm-linux-x86_64.AppImage` and run it.
  Qt is bundled. If FUSE is unavailable, use `--appimage-extract-and-run`.
- **Linux tar.gz**: extract and run `./nox-alarm` with system Qt 6 Widgets.

On Linux, install `curl`, `notify-send` (libnotify) and `paplay` or `pw-play`
for sound. Without a tray (e.g. stock GNOME), minimizing uses the taskbar and
closing the window exits. Autostart uses XDG desktop entries.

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
  download is verified with SHA-256 before replacement). Keep the app in a
  writable location. Windows updates the portable folder; Linux keeps the
  current package format.

## Settings

Windows stores preferences in `NoxAlarm/Nox Alarm.ini` next to the executable.
Linux uses `$XDG_CONFIG_HOME/NoxAlarm/Nox Alarm.conf`
(default `~/.config/NoxAlarm/Nox Alarm.conf`).

New profiles use the embedded [defaults.ini](defaults.ini). The first launch
asks before enabling login startup. Login launches start in the tray when
available; manual launches open the window. **Restore defaults** previews the
factory settings until you click **Save**. It leaves login registration alone.

- **Events and display** — autostart at login (with optional start-in-tray),
  toggles for join/leave, game enter/leave and game create/close events,
  hide the hosts tab, polling interval (30/60 s), sound for all notifications. Interface language
  (English / Русский / 한국어) changes immediately.
- **Counts** — per-server thresholds: alert when the XWIS channel player count
  (excluding the host) crosses from ≤ X to > X. Ignored players count toward
  the total.
- **Ignore** — per-player filtering of events and notifications; case-
  insensitive. Optionally hides names on the Players tab only. Games and Hosts
  still show all names.
- **Columns** — visible fields, sorting and per-tab drag-and-drop column order
  for players, hosts and games tables.
- **Sounds** — per-event sound selection (system, silent, or a file); short
  WAV or Ogg Vorbis recommended. Only the path is stored.

## Rebuilding

Portable builds use CMake 3.21+, Rust and Qt 6.8 with Widgets and `lrelease`.
On Windows use MSVC x64, the MSVC Rust toolchain and Qt Multimedia.

```sh
cmake -S . -B .build/cmake -DCMAKE_BUILD_TYPE=Release
cmake --build .build/cmake --config Release
```

For the Linux archive and tests (Ubuntu 24.04 with Rust installed):

```sh
sudo apt install g++ make pkg-config qt6-base-dev qt6-qpa-plugins qt6-l10n-tools sound-theme-freedesktop
make test
make package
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
