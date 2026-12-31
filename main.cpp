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

extern "C" char *parse_xwis(const char *, size_t);
extern "C" void free_xwis(char *);

static QString location(const QString &channel) {
    if (channel.isEmpty()) return ui("Not in a game", "Вне игры", "게임 밖");
    if (channel.startsWith("#Lob_")) return ui("Lobby", "Лобби", "로비");
    if (channel.startsWith('#') && channel.endsWith("'s_game"))
        return ui("In %1's game", "В игре у %1", "%1의 게임에 참여 중").arg(channel.mid(1, channel.size() - 8));
    return channel;
}

class Window : public QWidget {
    QMenu menu;
    QSystemTrayIcon tray;
    QProcess curl;
    QStringList pendingSounds;
    QProcess *playing = nullptr;
    QTimer timer;
    QTabWidget tabs;
    QTreeWidget players, hosts, games;
    Preferences prefs;
    QPushButton refresh, options, minimize, quit;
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
            status.setText(ui("Fetching XWIS data…", "Получение данных XWIS…", "XWIS 데이터 가져오는 중…"));
            return;
        case State::Updated:
            status.setText(ui("XWIS · Updated at %1 · Every %2 s", "XWIS · Обновлено в %1 · Интервал %2 с",
                              "XWIS · %1 업데이트 · %2초 간격").arg(lastUpdate).arg(prefs.interval));
            return;
        case State::BadFormat: reason = ui("Unknown XWIS format", "Неизвестный формат XWIS", "알 수 없는 XWIS 형식"); break;
        case State::NetworkError: reason = ui("XWIS unavailable", "XWIS недоступен", "XWIS에 연결할 수 없습니다"); break;
        case State::MissingCurl: reason = ui("Could not start curl", "Не удалось запустить curl", "curl 실행 실패"); break;
        }
        if (!lastUpdate.isEmpty()) reason += ui(" · Data from ", " · Данные на ", " · 마지막 업데이트 ") + lastUpdate;
        status.setText(reason + ui(" · Retrying in %1 s", " · Повтор через %1 с", " · %1초 후 다시 시도").arg(prefs.interval));
    }

    void translateUi() {
        language = prefs.locale;
        heading.setText(ui("<h2>Nox Online</h2>", "<h2>Nox в сети</h2>", "<h2>Nox 온라인</h2>"));
        options.setText(ui("Settings", "Настройки", "설정"));
        refresh.setText(ui("Refresh", "Обновить", "새로 고침"));
        minimize.setText(ui("Minimize to tray", "Свернуть в трей", "트레이로 최소화"));
        minimize.setToolTip(ui("Minimize to the taskbar if the tray is unavailable",
            "Если трей недоступен, свернуть на панель задач", "트레이를 사용할 수 없으면 작업 표시줄로 최소화합니다"));
        quit.setText(ui("Quit", "Выйти", "종료"));
        openAction->setText(ui("Open Nox Alarm", "Открыть Nox Alarm", "Nox Alarm 열기"));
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
        curl.start("curl", {"-q", "--compressed", "-fsS", "--max-time", "12",
                            "--max-filesize", "2000000", "http://xwis.net/nox/online"});
    }

    void failed(State reason) {
        refresh.setEnabled(true);
        state = reason;
        updateStatus();
    }

    void playNext() {
        if (playing || pendingSounds.isEmpty()) return;
        const QString ocean = "/usr/share/sounds/ocean/stereo/message-new-instant.oga";
        const QString fallback = "/usr/share/sounds/freedesktop/stereo/message-new-instant.oga";
        auto path = pendingSounds.takeFirst();
        if (path == "system") path = QFile::exists(ocean) ? ocean : fallback;
        if (!QFileInfo(path).isFile() || !QFileInfo(path).isReadable()) {
            status.setText(ui("Sound unavailable: ", "Звук недоступен: ", "소리 파일을 사용할 수 없습니다: ") + QFileInfo(path).fileName());
            QTimer::singleShot(0, this, &Window::playNext);
            return;
        }
        playing = new QProcess(this);
        connect(playing, &QProcess::errorOccurred, this, [this](auto error) {
            if (error == QProcess::FailedToStart) {
                status.setText(ui("Could not start paplay", "Не удалось запустить paplay", "paplay 실행 실패"));
                pendingSounds.clear();
                playing->deleteLater();
                playing = nullptr;
            }
        });
        connect(playing, &QProcess::finished, this, [this, path](int code, auto exit) {
            if (code || exit != QProcess::NormalExit)
                status.setText(ui("Could not play: ", "Не удалось воспроизвести: ", "재생 실패: ") + QFileInfo(path).fileName());
            playing->deleteLater();
            playing = nullptr;
            playNext();
        });
        playing->start("paplay", {"--property=media.role=event", path});
    }

    void enqueue(const QStringList &sounds) {
        pendingSounds.append(sounds);
        playNext();
    }

    void stopSounds() {
        pendingSounds.clear();
        if (!playing) return;
        playing->disconnect(this);
        playing->kill();
        playing->waitForFinished();
        playing->deleteLater();
        playing = nullptr;
    }

    void notify(const QStringList &messages, const QStringList &sounds) {
        auto *process = new QProcess(this);
        connect(process, &QProcess::errorOccurred, this, [this, process](auto error) {
            if (error == QProcess::FailedToStart) {
                status.setText(ui("Could not start notify-send", "Не удалось запустить notify-send", "notify-send 실행 실패"));
                process->deleteLater();
            }
        });
        connect(process, &QProcess::finished, this, [this, process, sounds](int code, auto exit) {
            if (code || exit != QProcess::NormalExit)
                status.setText(ui("Could not send Plasma notification", "Не удалось отправить уведомление Plasma", "Plasma 알림 전송 실패"));
            else if (prefs.sound) enqueue(sounds);
            process->deleteLater();
        });
        process->start("notify-send", {"-a", "Nox Alarm", "-i", "applications-games",
                                     "-h", "boolean:suppress-sound:true", "--", "Nox Alarm",
                                     messages.join('\n').toHtmlEscaped()});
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
                status.setText(ui("Could not save column order", "Не удалось сохранить порядок столбцов",
                                  "열 순서 저장 실패"));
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
            if (prefs.hideIgnored && prefs.ignores(user.name)) continue;
            QStringList cells{user.name};
            if (!user.host) {
                cells << location(user.channel);
                guests[user.channel.toCaseFolded()].append(user.name);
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
            const auto owner = prefs.hideIgnored && prefs.ignores(game.owner) ? QString() : game.owner;
            auto *item = new QTreeWidgetItem(&games, {game.channel, owner, game.title,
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
        tray.setToolTip("Nox Alarm\n" + playerLabel + "\n" + gameLabel);
    }

    void applySettings() {
        if (language != prefs.locale) translateUi();
        if (timer.isActive() && timer.interval() != prefs.interval * 1000) timer.start(prefs.interval * 1000);
        if (!prefs.save()) status.setText(ui("Could not save settings", "Не удалось сохранить настройки", "설정 저장 실패"));
        applyColumns();
        render();
    }

    void settings() {
        SettingsDialog dialog(this, prefs, current, [this](const QString &path) { enqueue({path}); });
        if (dialog.exec() == QDialog::Accepted) {
            const bool hadSound = prefs.sound;
            dialog.apply(prefs);
            if (hadSound && !prefs.sound) stopSounds();
            applySettings();
        }
    }

public:
    Window() {
        setWindowTitle("Nox Alarm");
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
                actions.addAction(blocked ? ui("Stop ignoring", "Убрать из игнора", "무시 해제")
                                          : ui("Ignore player", "Добавить в игнор", "플레이어 무시"));
                if (!actions.exec(table->viewport()->mapToGlobal(pos))) return;
                if (blocked)
                    prefs.ignored.removeIf([&](const QString &s) { return !s.compare(name, Qt::CaseInsensitive); });
                else
                    prefs.ignored << name;
                applySettings();
            });
        }
        tray.setIcon(windowIcon());
        tray.setToolTip("Nox Alarm");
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
    }

    void showAtStartup(bool autostart) {
        if (!autostart || !prefs.startInTray || !trayAvailable()) show();
    }

    void start() {
        showAtStartup(QCoreApplication::arguments().contains("--autostart"));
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
    QSettings().setValue("notifications", true);
#endif
    Window window;
#ifdef NOX_TEST
    return runTests(window, config.path());
#else
    window.start();
    return app.exec();
#endif
}
