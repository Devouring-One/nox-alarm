#include <QApplication>
#include "preferences.h"
#include <QFile>
#include <QCloseEvent>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QProcess>
#include <QPushButton>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QTabWidget>
#include <QTime>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QDebug>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QTemporaryDir>
#include <QTranslator>
#ifdef Q_OS_WIN
#include <QAudioOutput>
#include <QMediaPlayer>
#else
#include <cstdio>
#endif
#include <algorithm>

extern "C" char *parse_xwis(const char *, size_t);
extern "C" void free_xwis(char *);

#ifndef NOX_VERSION
#define NOX_VERSION "unknown"
#endif

static int compareVersions(const QString &a, const QString &b) {
    const auto parts = [](QString s) {
        if (s.startsWith(QLatin1Char('v'))) s.remove(0, 1);
        QList<int> out;
        for (const auto &p : s.split(QLatin1Char('.'))) {
            bool ok;
            const int n = p.split(QLatin1Char('-')).first().toInt(&ok);
            out.append(ok ? n : 0);
        }
        return out;
    };
    const auto x = parts(a), y = parts(b);
    for (int i = 0; i < std::max(x.size(), y.size()); ++i) {
        const int left = i < x.size() ? x[i] : 0;
        const int right = i < y.size() ? y[i] : 0;
        if (left != right) return left < right ? -1 : 1;
    }
    return 0;
}

static QString appTitle() {
    return QString::fromLatin1(NOX_VERSION) == "unknown"
               ? QStringLiteral("Nox Alarm")
               : QStringLiteral("Nox Alarm ") + NOX_VERSION;
}

static void setLanguage(Language lang) {
    static QTranslator translator;
    language = lang;
    QCoreApplication::removeTranslator(&translator);
    if (lang == English) return;
    if (translator.load(lang == Russian ? ":/i18n/ru" : ":/i18n/ko"))
        QCoreApplication::installTranslator(&translator);
    else
        qWarning() << "Missing translation:" << languageCodes[lang];
}

static QString packageName() {
#ifdef Q_OS_WIN
    return "nox-alarm-windows-x86_64.zip";
#else
    return appImagePath().isEmpty() ? "nox-alarm-linux-x86_64.tar.gz" : "nox-alarm-linux-x86_64.AppImage";
#endif
}

static QString curlProgram() {
#ifdef Q_OS_WIN
    return QCoreApplication::applicationDirPath() + "/curl.exe";
#else
    return "curl";
#endif
}

static QString location(const QString &channel) {
    if (channel.isEmpty()) return QCoreApplication::translate("location", "Not in a game");
    if (channel.startsWith("#Lob_")) return QCoreApplication::translate("location", "Lobby");
    if (channel.startsWith('#') && channel.endsWith("'s_game"))
        return QCoreApplication::translate("location", "In %1's game").arg(channel.mid(1, channel.size() - 8));
    return channel;
}

class Window : public QWidget {
    Q_OBJECT
    QMenu menu;
    QSystemTrayIcon tray;
    QProcess curl;
    QStringList pendingSounds;
#ifdef Q_OS_WIN
    QAudioOutput audio;
    QMediaPlayer player;
#else
    QProcess *playing = nullptr;
#endif
    QTimer timer;
    QTabWidget tabs;
    QTreeWidget players, hosts, games;
    Preferences prefs;
    QPushButton refresh, options, minimize, quit, updates;
    QProcess updater;
    QTemporaryDir updateDir;
    QString pendingTag;
    enum class UpdateStage { None, Check, Archive, Checksum, Extract };
    UpdateStage updateStage = UpdateStage::None;
    QLabel heading, status;
    QAction *openAction, *refreshAction, *quitAction;
    Snapshot current;
    QString snapshotData;
    bool initialized = false;
    QString lastUpdate;
    enum class State { Idle, Loading, Updated, BadFormat, NetworkError, MissingCurl };
    State state = State::Idle;

    void updateStatus() {
        QString reason;
        switch (state) {
        case State::Idle: status.clear(); return;
        case State::Loading:
            status.setText(tr("Fetching XWIS data…"));
            return;
        case State::Updated:
            status.setText(tr("XWIS · Updated at %1 · Every %2 s").arg(lastUpdate).arg(prefs.interval));
            return;
        case State::BadFormat: reason = tr("Unknown XWIS format"); break;
        case State::NetworkError: reason = tr("XWIS unavailable"); break;
        case State::MissingCurl: reason = tr("Could not start curl"); break;
        }
        if (!lastUpdate.isEmpty()) reason += tr(" · Data from ") + lastUpdate;
        status.setText(reason + tr(" · Retrying in %1 s").arg(prefs.interval));
    }

    void translateUi() {
        heading.setText(tr("<h2>Nox Online</h2>"));
        options.setText(tr("Settings"));
        refresh.setText(tr("Refresh"));
        updates.setText(tr("Check for updates"));
        minimize.setText(tr("Minimize to tray"));
        minimize.setToolTip(tr("Minimize to the taskbar if the tray is unavailable"));
        quit.setText(tr("Quit"));
        openAction->setText(tr("Open Nox Alarm"));
        refreshAction->setText(refresh.text());
        quitAction->setText(quit.text());
        players.setHeaderLabels(headers(Players));
        hosts.setHeaderLabels(headers(Hosts));
        games.setHeaderLabels(headers(Games));
        tabs.setTabText(tabs.indexOf(&players), tableName(Players));
        tabs.setTabText(tabs.indexOf(&hosts), tableName(Hosts));
        tabs.setTabText(tabs.indexOf(&games), tableName(Games));
        if (initialized) current = Snapshot(snapshotData);
        updateStatus();
    }

    bool trayAvailable() const {
        return tray.isVisible() && QSystemTrayIcon::isSystemTrayAvailable();
    }

    void restore() {
        showNormal();
        raise();
        activateWindow();
    }

    void closeEvent(QCloseEvent *event) override {
        if (trayAvailable()) {
            event->ignore();
            hide();
        } else {
            event->accept();
            qApp->quit();
        }
    }

    void changeEvent(QEvent *event) override {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::WindowStateChange && isMinimized()
            && trayAvailable()) {
            QTimer::singleShot(0, this, [this] { if (isMinimized() && trayAvailable()) hide(); });
        }
    }

    void fetch() {
        if (curl.state() != QProcess::NotRunning) return;
        refresh.setEnabled(false);
        state = State::Loading;
        updateStatus();
        // XWIS can send gzip even without an Accept-Encoding header.
        curl.start(curlProgram(), {"-q", "--compressed", "-fsS", "--max-time", "12",
                            "--max-filesize", "2000000", "http://xwis.net/nox/online"});
    }

    void failed(State reason) {
        refresh.setEnabled(true);
        state = reason;
        updateStatus();
    }

    static QString releaseUrl(const QString &tag) {
        return "https://github.com/Devouring-One/nox-alarm/releases/download/" + tag
             + "/" + packageName();
    }

    void checkUpdates() {
        if (QString::fromLatin1(NOX_VERSION) == "unknown") {
            QMessageBox::information(this, "Nox Alarm", tr("This build carries no version information."));
            return;
        }
        if (updater.state() != QProcess::NotRunning) return;
        updates.setEnabled(false);
        updateStage = UpdateStage::Check;
        updater.start(curlProgram(), {"-q", "-fLSs", "--max-time", "12",
                               "https://api.github.com/repos/Devouring-One/nox-alarm/releases/latest"});
    }

    void downloadUpdate() {
        updateDir = QTemporaryDir();
        if (!updateDir.isValid()) {
            updates.setEnabled(true);
            QMessageBox::warning(this, "Nox Alarm", tr("Could not create a temporary folder."));
            return;
        }
        updateStage = UpdateStage::Archive;
        updater.start(curlProgram(), {"-q", "-fLSs", "--max-time", "300", "-o",
                               updateDir.filePath(packageName()), releaseUrl(pendingTag)});
    }

    bool verifyUpdate() {
        QFile expected(updateDir.filePath("archive.sha256"));
        if (!expected.open(QIODevice::ReadOnly)) return false;
        const auto want = QString::fromUtf8(expected.readAll()).split(' ').first().trimmed();
        QFile archive(updateDir.filePath(packageName()));
        if (!archive.open(QIODevice::ReadOnly)) return false;
        QCryptographicHash hash(QCryptographicHash::Sha256);
        return hash.addData(&archive) && want == QString::fromLatin1(hash.result().toHex());
    }

    bool replaceBinary() {
#ifdef Q_OS_WIN
        QFile script(":/update-windows.ps1");
        if (!script.open(QIODevice::ReadOnly)) return false;
        QProcess helper;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("NOX_PID", QString::number(QCoreApplication::applicationPid()));
        env.insert("NOX_TARGET", QCoreApplication::applicationDirPath());
        env.insert("NOX_STAGE", updateDir.path());
        helper.setProcessEnvironment(env);
        helper.setWorkingDirectory(updateDir.path());
        helper.setProgram(qEnvironmentVariable("SystemRoot") + "/System32/WindowsPowerShell/v1.0/powershell.exe");
        helper.setArguments({"-NoProfile", "-NonInteractive", "-WindowStyle", "Hidden",
                             "-Command", QString::fromUtf8(script.readAll())});
        if (!helper.startDetached()) return false;
        updateDir.setAutoRemove(false);
        return true;
#else
        const auto image = appImagePath();
        const auto target = image.isEmpty() ? QCoreApplication::applicationFilePath() : image;
        const auto fresh = updateDir.filePath(image.isEmpty() ? "nox-alarm-linux-x86_64/nox-alarm" : packageName());
        // Stage on the target filesystem so rename is atomic even when /tmp is a different mount.
        QTemporaryDir stage(target + ".update-XXXXXX");
        if (!stage.isValid()) return false;
        const auto next = stage.filePath("new");
        const auto old = stage.filePath("old");
        if (!QFile::copy(fresh, next) || !QFile::setPermissions(next, QFile::permissions(target))
            || !QFile::copy(target, old)) return false;
        if (std::rename(QFile::encodeName(next), QFile::encodeName(target))) return false;
        if (QProcess::startDetached(target)) return true;
        if (std::rename(QFile::encodeName(old), QFile::encodeName(target))) {
            stage.setAutoRemove(false);
            qWarning() << "Backup retained at" << old;
        }
        return false;
#endif
    }

    void updateFinished(int code, QProcess::ExitStatus exitStatus) {
        const bool ok = !code && exitStatus == QProcess::NormalExit;
        const auto output = updater.readAllStandardOutput();
        const auto failCheck = [this] {
            updates.setEnabled(true);
            QMessageBox::warning(this, "Nox Alarm", tr("Could not check for updates."));
        };
        const auto failDownload = [this] {
            updates.setEnabled(true);
            QMessageBox::warning(this, "Nox Alarm", tr("Could not download the update."));
        };
        switch (updateStage) {
        case UpdateStage::Check: {
            updateStage = UpdateStage::None;
            if (!ok) return failCheck();
            const auto tag = QJsonDocument::fromJson(output).object().value("tag_name").toString();
            if (tag.isEmpty()) return failCheck();
            if (compareVersions(tag, NOX_VERSION) <= 0) {
                updates.setEnabled(true);
                QMessageBox::information(this, "Nox Alarm", tr("Version %1 is the latest.").arg(tag));
                return;
            }
            pendingTag = tag;
            if (QMessageBox::question(this, "Nox Alarm", tr("Version %1 is available (you have %2). Install it now?")
                    .arg(pendingTag, QString::fromLatin1(NOX_VERSION)))
                != QMessageBox::Yes) {
                updates.setEnabled(true);
                return;
            }
            downloadUpdate();
            return;
        }
        case UpdateStage::Archive:
            if (!ok) return failDownload();
            updateStage = UpdateStage::Checksum;
            updater.start(curlProgram(), {"-q", "-fLSs", "--max-time", "30", "-o",
                                   updateDir.filePath("archive.sha256"),
                                   releaseUrl(pendingTag) + ".sha256"});
            return;
        case UpdateStage::Checksum:
            if (!ok) return failDownload();
            if (!verifyUpdate()) {
                updates.setEnabled(true);
                QMessageBox::warning(this, "Nox Alarm", tr("The update archive failed verification."));
                return;
            }
            if (packageName().endsWith(".tar.gz")) {
                updateStage = UpdateStage::Extract;
                updater.start("tar", {"-xzf", updateDir.filePath(packageName()), "-C", updateDir.path()});
                return;
            }
            [[fallthrough]];
        case UpdateStage::Extract:
            updateStage = UpdateStage::None;
            if (ok && replaceBinary()) {
                qApp->quit();
                return;
            }
            updates.setEnabled(true);
            QMessageBox::warning(this, "Nox Alarm", tr("Could not install the update. Check that the binary is writable."));
            return;
        case UpdateStage::None:
            return;
        }
    }

    void playNext() {
#ifdef Q_OS_WIN
        if (pendingSounds.isEmpty() || !player.source().isEmpty()) return;
        auto path = pendingSounds.takeFirst();
        if (path == "system") path = qEnvironmentVariable("SystemRoot") + "/Media/Windows Notify System Generic.wav";
        if (!QFileInfo(path).isFile()) {
            status.setText(tr("Sound unavailable: ") + QFileInfo(path).fileName());
            QTimer::singleShot(0, this, &Window::playNext);
            return;
        }
        player.setSource(QUrl::fromLocalFile(path));
        player.play();
#else
        if (playing || pendingSounds.isEmpty()) return;
        const QString ocean = "/usr/share/sounds/ocean/stereo/message-new-instant.oga";
        const QString fallback = "/usr/share/sounds/freedesktop/stereo/message-new-instant.oga";
        auto path = pendingSounds.takeFirst();
        if (path == "system") {
            path = QFile::exists(ocean) ? ocean : fallback;
            if (!QFile::exists(path)) {
                QApplication::beep();
                QTimer::singleShot(0, this, &Window::playNext);
                return;
            }
        }
        if (!QFileInfo(path).isFile() || !QFileInfo(path).isReadable()) {
            status.setText(tr("Sound unavailable: ") + QFileInfo(path).fileName());
            QTimer::singleShot(0, this, &Window::playNext);
            return;
        }
        playing = new QProcess(this);
        connect(playing, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart) {
                status.setText(tr("Could not start paplay"));
                pendingSounds.clear();
                playing->deleteLater();
                playing = nullptr;
            }
        });
        connect(playing, &QProcess::finished, this, [this, path](int code, auto exit) {
            if (code || exit != QProcess::NormalExit)
                status.setText(tr("Could not play: ") + QFileInfo(path).fileName());
            playing->deleteLater();
            playing = nullptr;
            playNext();
        });
        if (QStandardPaths::findExecutable("paplay").isEmpty() && !QStandardPaths::findExecutable("pw-play").isEmpty())
            playing->start("pw-play", {path});
        else
            playing->start("paplay", {"--property=media.role=event", path});
#endif
    }

    void enqueue(const QStringList &sounds) {
        pendingSounds.append(sounds);
        playNext();
    }

    void stopSounds() {
        pendingSounds.clear();
#ifdef Q_OS_WIN
        player.stop();
        player.setSource({});
#else
        if (!playing) return;
        playing->disconnect(this);
        playing->kill();
        playing->waitForFinished();
        playing->deleteLater();
        playing = nullptr;
#endif
    }

    void notify(const QStringList &messages, const QStringList &sounds) {
#ifdef Q_OS_WIN
        tray.showMessage("Nox Alarm", messages.join('\n'), QSystemTrayIcon::Information);
        if (prefs.sound) enqueue(sounds);
#else
        if (QStandardPaths::findExecutable("notify-send").isEmpty() && trayAvailable()) {
            tray.showMessage("Nox Alarm", messages.join('\n'), QSystemTrayIcon::Information);
            if (prefs.sound) enqueue(sounds);
            return;
        }
        auto *process = new QProcess(this);
        connect(process, &QProcess::errorOccurred, this, [this, process](auto error) {
            if (error == QProcess::FailedToStart) {
                status.setText(tr("Could not start notify-send"));
                process->deleteLater();
            }
        });
        connect(process, &QProcess::finished, this, [this, process, sounds](int code, auto exit) {
            if (code || exit != QProcess::NormalExit)
                status.setText(tr("Could not send notification"));
            else if (prefs.sound) enqueue(sounds);
            process->deleteLater();
        });
        process->start("notify-send", {"-a", "Nox Alarm", "-i", "applications-games",
                                     "-h", "boolean:suppress-sound:true", "--", "Nox Alarm",
                                     messages.join('\n').toHtmlEscaped()});
#endif
    }

    bool updateSnapshot(const QByteArray &page) {
        char *raw = parse_xwis(page.constData(), page.size());
        if (!raw) {
            failed(State::BadFormat);
            return false;
        }
        snapshotData = QString::fromUtf8(raw);
        free_xwis(raw);
        Snapshot next(snapshotData);
        if (initialized) {
            QStringList sounds;
            const auto messages = next.changes(current, prefs, &sounds);
            if (!messages.isEmpty()) notify(messages, sounds);
        }
        current = std::move(next);
        initialized = true;
        render();
        lastUpdate = QTime::currentTime().toString("HH:mm:ss");
        state = State::Updated;
        updateStatus();
        return true;
    }

    void setupColumnOrder(QTreeWidget &table, Table id) {
        auto *header = table.header();
        header->setSectionsMovable(true);
        header->setFirstSectionMovable(true);
        const auto key = QString("columnOrder/") + tableKeys[id];
        const auto order = QSettings().value(key).toStringList();
        int target = 0;
        for (const auto &entry : order) {
            bool ok;
            const int logical = entry.toInt(&ok);
            if (!ok || logical < 0 || logical >= header->count()) continue;
            const int from = header->visualIndex(logical);
            if (from < target) continue;
            header->moveSection(from, target++);
        }
        // Persist only visual order, not Qt's visibility, widths or sort indicator.
        connect(header, &QHeaderView::sectionMoved, this, [this, header, key] {
            QStringList order;
            for (int i = 0; i < header->count(); ++i)
                order << QString::number(header->logicalIndex(i));
            QSettings settings;
            settings.setValue(key, order);
            settings.sync();
            if (settings.status() != QSettings::NoError)
                status.setText(tr("Could not save column order"));
        });
    }

    void applyColumns() {
        QTreeWidget *tables[] = {&players, &hosts, &games};
        for (int t = 0; t < TableCount; ++t) {
            auto *table = tables[t];
            int first = -1;
            for (int i = 0; i < table->columnCount(); ++i) {
                const bool visible = prefs.visible[t] & (1 << i);
                table->setColumnHidden(i, !visible);
                if (visible && first < 0) first = i;
            }
            if (table->isColumnHidden(table->sortColumn()))
                table->sortByColumn(first, Qt::AscendingOrder);
        }
    }

    void render() {
        tabs.setTabVisible(tabs.indexOf(&hosts), !prefs.hideHosts);
        for (auto *table : {&players, &hosts, &games}) {
            table->setSortingEnabled(false);
            table->clear();
        }
        QHash<QString, QStringList> guests;
        for (const auto &user : current.users) {
            QStringList cells{user.name};
            if (!user.host) {
                guests[user.channel.toCaseFolded()].append(user.name);
                if (prefs.hideIgnored && prefs.ignores(user.name)) continue;
                cells << location(user.channel);
            }
            cells << user.channel;
            auto *item = new QTreeWidgetItem(user.host ? &hosts : &players, cells);
            for (int i = 0; i < user.stats.size(); ++i) {
                bool ok;
                const auto n = user.stats[i].toLongLong(&ok);
                if (ok && i != 4) item->setData(cells.size() + i, Qt::DisplayRole, n);
                else item->setText(cells.size() + i, user.stats[i]);
            }
        }
        for (const auto &[key, game] : current.games.asKeyValueRange()) {
            auto *item = new QTreeWidgetItem(&games, {game.channel, game.owner, game.title,
                                                     guests.value(key).join(", "), game.sku});
            item->setData(5, Qt::DisplayRole, current.counts.value(key));
            for (int i = 0; i < game.details.size(); ++i)
                item->setData(6 + i, Qt::DisplayRole, game.details[i]);
            for (int i = 2; i < games.columnCount(); ++i)
                item->setToolTip(i, "<qt>" + item->text(i).toHtmlEscaped() + "</qt>");
        }
        for (auto *table : {&players, &hosts, &games}) table->setSortingEnabled(true);
        const auto playerLabel = tableName(Players) + " · " + QString::number(players.topLevelItemCount());
        const auto gameLabel = tableName(Games) + " · " + QString::number(games.topLevelItemCount());
        tabs.setTabText(tabs.indexOf(&players), playerLabel);
        tabs.setTabText(tabs.indexOf(&hosts), tableName(Hosts) + " · " + QString::number(hosts.topLevelItemCount()));
        tabs.setTabText(tabs.indexOf(&games), gameLabel);
        tray.setToolTip(appTitle() + "\n" + playerLabel + "\n" + gameLabel);
    }

    void applySettings() {
        if (language != prefs.locale) { setLanguage(prefs.locale); translateUi(); }
        if (timer.isActive() && timer.interval() != prefs.interval * 1000) timer.start(prefs.interval * 1000);
        if (!prefs.save()) status.setText(tr("Could not save settings"));
        applyColumns();
        render();
    }

    void settings() {
        auto draft = prefs;
        for (;;) {
            SettingsDialog dialog(this, draft, current, [this](const QString &path) { enqueue({path}); });
            const int result = dialog.exec();
            if (result == SettingsDialog::RestoreDefaults) {
                draft = Preferences(Preferences::Source::Defaults);
                continue;
            }
            if (result != QDialog::Accepted) return;
            const bool hadSound = prefs.sound;
            dialog.apply(prefs);
            if (hadSound && !prefs.sound) stopSounds();
            applySettings();
            return;
        }
    }

public:
    Window() {
#ifdef Q_OS_WIN
        player.setAudioOutput(&audio);
        connect(&player, &QMediaPlayer::mediaStatusChanged, this, [this](auto media) {
            if (media != QMediaPlayer::EndOfMedia && media != QMediaPlayer::InvalidMedia) return;
            if (media == QMediaPlayer::InvalidMedia)
                status.setText(tr("Could not play: ") + player.source().fileName());
            player.setSource({});
            QTimer::singleShot(0, this, &Window::playNext);
        });
#endif
        setWindowTitle(appTitle());
        resize(720, 460);
        setWindowIcon(QIcon::fromTheme("applications-games", style()->standardIcon(QStyle::SP_ComputerIcon)));
        auto *layout = new QVBoxLayout(this);
        layout->setContentsMargins(16, 16, 16, 16);
        layout->setSpacing(12);
        auto *bar = new QHBoxLayout;
        bar->addWidget(&heading);
        bar->addStretch();
        bar->addWidget(&options);
        connect(&options, &QPushButton::clicked, this, &Window::settings);
        bar->addWidget(&updates);
        connect(&updates, &QPushButton::clicked, this, &Window::checkUpdates);
        connect(&updater, &QProcess::finished, this,
                [this](int code, auto exit) { updateFinished(code, exit); });
        connect(&updater, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart) updateFinished(-1, QProcess::CrashExit);
        });
        bar->addWidget(&refresh);
        layout->addLayout(bar);
        layout->addWidget(&tabs);
        tabs.addTab(&games, "");
        tabs.addTab(&players, "");
        tabs.addTab(&hosts, "");
        openAction = menu.addAction(QString(), this, &Window::restore);
        refreshAction = menu.addAction(QString(), this, &Window::fetch);
        menu.addSeparator();
        quitAction = menu.addAction(QString(), qApp, &QApplication::quit);
        setLanguage(prefs.locale);
        translateUi();
        for (auto *table : {&players, &hosts, &games}) {
            table->setRootIsDecorated(false);
            table->setAlternatingRowColors(true);
            table->setSortingEnabled(true);
            table->sortByColumn(0, Qt::AscendingOrder);
            table->setColumnWidth(0, 210);
        }
        games.setColumnWidth(2, 335);
        setupColumnOrder(players, Players);
        setupColumnOrder(hosts, Hosts);
        setupColumnOrder(games, Games);
        applyColumns();
        auto *bottom = new QHBoxLayout;
        status.setTextFormat(Qt::PlainText);
        bottom->addWidget(&status, 1);
        bottom->addWidget(&minimize);
        bottom->addWidget(&quit);
        layout->addLayout(bottom);
        connect(&quit, &QPushButton::clicked, qApp, &QApplication::quit);
        connect(&minimize, &QPushButton::clicked, this, [this] {
            if (trayAvailable()) hide();
            else showMinimized();
        });
        tabs.setTabVisible(tabs.indexOf(&hosts), !prefs.hideHosts);
        for (auto *table : {&players, &hosts}) {
            table->setContextMenuPolicy(Qt::CustomContextMenu);
            connect(table, &QTreeWidget::customContextMenuRequested, this, [this, table](QPoint pos) {
                auto *item = table->itemAt(pos);
                if (!item) return;
                const auto name = item->text(0);
                const bool blocked = prefs.ignores(name);
                QMenu actions(table);
                actions.addAction(blocked ? tr("Stop ignoring")
                                          : tr("Ignore player"));
                if (!actions.exec(table->viewport()->mapToGlobal(pos))) return;
                if (blocked)
                    prefs.ignored.removeIf([&](const QString &s) { return !s.compare(name, Qt::CaseInsensitive); });
                else
                    prefs.ignored << name;
                applySettings();
            });
        }
        tray.setIcon(windowIcon());
        tray.setToolTip(appTitle());
        tray.setContextMenu(&menu);
        connect(&tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
            if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
                restore();
        });
        tray.show();
        connect(&refresh, &QPushButton::clicked, this, &Window::fetch);
        connect(&timer, &QTimer::timeout, this, &Window::fetch);
        connect(&curl, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart) failed(State::MissingCurl);
        });
        connect(&curl, &QProcess::finished, this, [this](int code, auto exit) {
            refresh.setEnabled(true);
            const auto page = curl.readAllStandardOutput();
            if (code || exit != QProcess::NormalExit) {
                qWarning() << curl.readAllStandardError();
                failed(State::NetworkError);
            } else {
                updateSnapshot(page);
            }
        });
    }

    ~Window() override {
        stopSounds();
        if (curl.state() != QProcess::NotRunning) {
            curl.disconnect(this);
            curl.kill();
            curl.waitForFinished();
        }
        if (updater.state() != QProcess::NotRunning) {
            updater.disconnect(this);
            updater.kill();
            updater.waitForFinished();
        }
    }

    void showAtStartup(bool autostart) {
        if (!autostart || !prefs.startInTray || !trayAvailable()) show();
    }

    void initializePreferences(bool autostart) {
        if (!QSettings().allKeys().isEmpty()) return;
        if (!prefs.save()) {
            QMessageBox::warning(this, "Nox Alarm", tr("Could not save settings"));
            return;
        }
        if (autostart || Autostart::enabled()) return;
        if (QMessageBox::question(this, "Nox Alarm", tr("Start Nox Alarm automatically at login?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes
            && !Autostart::setEnabled(true)) {
            QMessageBox::warning(this, "Nox Alarm",
                SettingsDialog::tr("Could not change autostart. Check permissions or an existing entry:") +
                "\n" + Autostart::path());
        }
    }

    void start() {
        const bool autostart = QCoreApplication::arguments().contains("--autostart");
        showAtStartup(autostart);
        initializePreferences(autostart);
        timer.start(prefs.interval * 1000);
        fetch();
    }

#ifdef NOX_TEST
    friend int runTests(Window &, const QString &);
#endif
};

#ifdef NOX_TEST
#include "tests.inc"
#endif

int main(int argc, char **argv) {
#ifdef NOX_TEST
    QTemporaryDir config;
    if (!config.isValid() || !qputenv("XDG_CONFIG_HOME", config.path().toUtf8())) return 1;
#endif
    QApplication app(argc, argv);
    app.setOrganizationName("NoxAlarm");
    app.setApplicationName("Nox Alarm");
#ifdef Q_OS_WIN
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, app.applicationDirPath());
#endif
    if (app.arguments().contains("--smoke-test")) {
#ifdef Q_OS_WIN
        if (QProcess::execute(curlProgram(), {"-q", "--compressed", "--version"}) != 0) return 1;
#endif
        if (qEnvironmentVariableIsSet("APPIMAGE") && appImagePath().isEmpty()) return 1;
        Window probe;
        probe.show();
        app.processEvents();
        setLanguage(Korean);
        if (Window::tr("Settings") != "설정") return 1;
        setLanguage(Russian);
        return Window::tr("Settings") == "Настройки" && probe.windowTitle() == appTitle() ? 0 : 1;
    }
    app.setQuitOnLastWindowClosed(false);
#ifdef NOX_TEST
    QSettings::setDefaultFormat(QSettings::IniFormat);
    if (argc == 3 && QString(argv[1]) == "--read-settings") {
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, argv[2]);
        const Preferences saved;
        assert(saved.locale == Korean);
        assert(saved.thresholds == QVariantMap({{"#B's_game", 2}, {"#Other", 3}}));
        assert(saved.hideHosts && saved.hideIgnored && saved.sound && saved.events[Joined]);
        assert(saved.visible[Players] == 8 && saved.visible[Hosts] == 3 && saved.visible[Games] == (31 | (1 << 15)));
        assert(saved.sounds[Online] == "/usr/share/sounds/freedesktop/stereo/message.oga");
        assert(saved.sounds[Joined].isEmpty() && saved.sounds[Threshold] == "system");
        Window restored;
        auto *tabs = restored.findChild<QTabWidget *>();
        auto *games = qobject_cast<QTreeWidget *>(tabs->widget(0));
        auto *players = qobject_cast<QTreeWidget *>(tabs->widget(1));
        auto *hosts = qobject_cast<QTreeWidget *>(tabs->widget(2));
        assert(games->header()->logicalIndex(0) == 15 && !games->isColumnHidden(15));
        assert(players->header()->logicalIndex(0) == 3 && players->isColumnHidden(0));
        assert(hosts->header()->logicalIndex(0) == 1 && !tabs->isTabVisible(2));
        return 0;
    }
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
#endif
    Window window;
#ifdef NOX_TEST
    return runTests(window, config.path());
#else
    window.start();
    return app.exec();
#endif
}

#include "main.moc"
#ifndef NOX_CMAKE
#include ".build/generated_preferences.inc"
#endif
