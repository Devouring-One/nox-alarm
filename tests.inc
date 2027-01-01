#include <QTemporaryDir>
#include <QFile>
#include <QKeyEvent>
#include <cassert>

static void testEvents() {
    Preferences p;
    p.events.fill(true);
    const Snapshot lobby("P\tAlice\t#Lob_37_0\nP\tBob\t\n");
    const Snapshot match("G\t#One\t\t\nP\tAlice\t#One\nP\tGuest\t#One\n");
    const Snapshot moved("G\t#Two\t\t\nP\tALICE\t#Two\nP\tGuest\t#Lob_16_0\n");
    assert(match.changes(lobby, p) == QStringList({
        "Игрок появился онлайн: Guest", "Игрок вышел из сети: Bob",
        "Игрок вошёл в игру: Alice → #One, Guest → #One", "Создана игра: #One"}));
    assert(moved.changes(match, p) == QStringList({
        "Игрок вошёл в игру: ALICE → #Two", "Игрок покинул игру: Alice ← #One, Guest ← #One",
        "Создана игра: #Two", "Игра закрыта: #One"}));
    p.ignored = {"aLiCe", "guest"};
    assert(match.changes(lobby, p) == QStringList({"Игрок вышел из сети: Bob", "Создана игра: #One"}));
    assert(p.ignores("ALICE") && p.ignores("Guest") && !p.ignores("Probe"));
    p.ignored = {"probe*", "guest?"};
    assert(p.ignores("Probe") && p.ignores("PROBE_123") && p.ignores("guest1"));
    assert(!p.ignores("guest") && !p.ignores("robprobe"));
    p.ignored = {"aLiCe", "guest"};
    p.events.fill(false);
    p.thresholds = {{"#one", 1}, {"#Two", 0}};
    const Snapshot one("G\t#One\t\t\nH\tOwner\t#One\nP\tAlice\t#One\n");
    const Snapshot three("P\tAlice\t#One\nP\tGuest\t#One\nP\tBob\t#One\n");
    assert(one.changes(lobby, p).isEmpty());
    assert(match.changes(one, p) == QStringList({"#one: игроков 2 (больше 1)"}));
    assert(three.changes(match, p).isEmpty());
    assert(match.changes(three, p).isEmpty());
    assert(one.changes(match, p).isEmpty());
    assert(three.changes(one, p).size() == 1);
    assert(moved.changes(match, p) == QStringList({"#Two: игроков 1 (больше 0)"}));
    p.events[Closed] = true;
    assert(lobby.changes(match, p) == QStringList({"Игра закрыта: #One"}));

    p.events.fill(true);
    p.ignored.clear();
    p.sound = true;
    p.sounds[Online] = "/online.wav";
    p.sounds[Joined] = "";
    p.sounds[Threshold] = "/threshold.ogg";
    const Snapshot both("G\t#One\t\t\nG\t#Two\t\t\nP\tA\t#One\nP\tB\t#One\nP\tC\t#Two\n");
    QStringList sounds;
    assert(both.changes(Snapshot(), p, &sounds).size() == 5);
    assert(sounds == QStringList({"/online.wav", "system", "/threshold.ogg"}));
    sounds.clear();
    p.sound = false;
    assert(!both.changes(Snapshot(), p, &sounds).isEmpty() && sounds.isEmpty());
}

static void testListings() {
    const auto topic = QByteArray::fromHex(
        "473150339a030180fe838080e2ffffffffa3c5c4a891a6df98c581808080a2c598d9aa8484dbb7e2c4e58380808080"
        "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff80c180808080");
    const auto page = "p16(new Array('#D\\'s_game','" + topic +
                      "',37,'#Text','Plain text',16,0),new Array(0,'Guest',0,0,0,0,'#D\\'s_game',37,0),1)";
    char *raw = parse_xwis(page.constData(), page.size());
    assert(raw);
    Snapshot snapshot(QString::fromUtf8(raw));
    free_xwis(raw);
    const auto game = snapshot.games.constFind("#d's_game");
    assert(game != snapshot.games.cend());
    assert(game->title == "DELVE lobby · DEL_L1 · Чат · 0/16 · Открыто");
    assert(game->details.size() + 6 == headers(Games).size());
    assert(game->details[9].toInt() == 18600 && game->details[6].toString() == "Без ограничения");
    assert(snapshot.counts.value("#d's_game") == 1 && game->details[3].toInt() == 0);
    const auto plain = snapshot.games.constFind("#text");
    assert(plain != snapshot.games.cend() && plain->details.isEmpty() && plain->title == "Plain text");

    QByteArray record(69, '\0');
    record[0] = 0x25;
    record[1] = char(0xff);
    record[2] = 2;
    record[3] = 4;
    record[4] = 8;
    record[5] = 20;
    record[7] = 120;
    record[64] = 0x10;
    record[65] = 7;
    Game quest({"G", "#Quest", "", "", "37", record.toHex(), "g", "01039A"});
    assert(quest.details[2] == "Квест" && quest.details[5] == "Пароль");
    assert(quest.details[6] == 20 && quest.details[7] == 120);
    assert(quest.details[8] == "Воин, Заклинатель" && quest.details[10] == 7);
    assert(quest.details[11] == "1024×768" && quest.details[16] == "g1P3");
}

int runTests(Window &w, const QString &configPath) {
    if (qApp->arguments().contains("--live-audio")) {
        w.prefs.sound = true;
        w.prefs.events.fill(false);
        w.prefs.events[Online] = true;
        w.updateSnapshot("p16(new Array(0),new Array(0),1)");
        w.updateSnapshot("p16(new Array(0),new Array(0,'Тест звука',0,0,0,0,0,37,0),2)");
        auto *notification = w.findChild<QProcess *>();
        if (!notification) return 1;
        auto check = [](QProcess *p) {
            const bool done = p->waitForFinished(8000);
            qInfo() << p->program() << p->arguments() << done << p->exitCode() << p->readAllStandardError();
            return done && p->exitCode() == 0;
        };
        if (!check(notification) || !w.playing) {
            qInfo() << w.status.text();
            return 1;
        }
        return check(w.playing) ? 0 : 1;
    }
    if (qApp->arguments().contains("--snapshot")) {
        QFile input;
        if (!input.open(stdin, QIODevice::ReadOnly) || !w.updateSnapshot(input.readAll())) return 1;
        for (int i = 0; i < w.games.topLevelItemCount(); ++i) {
            auto *item = w.games.topLevelItem(i);
            qInfo().noquote() << item->text(0) << item->text(2) << "Порт:" << item->text(15)
                              << "XWIS:" << item->text(5) << item->text(22) << item->text(23);
        }
        return 0;
    }
    auto switchLanguage = [&w](Language target) {
        SettingsDialog dialog(&w, w.prefs, w.current, [](QString) {});
        auto *selector = dialog.findChild<QComboBox *>("language");
        assert(selector && selector->currentIndex() == w.prefs.locale);
        selector->setCurrentIndex(target);
        dialog.apply(w.prefs);
        w.applySettings();
        assert(Preferences().locale == target);
    };
    assert(w.prefs.locale == English && w.options.text() == "Settings");
    assert(w.minimize.text() == "Minimize to tray" && w.tabs.tabText(0) == "Games");
    assert(Autostart::path() == configPath + "/autostart/nox-alarm.desktop");
    assert(w.prefs.startInTray && w.prefs.interval == 30 && w.prefs.sound);
    assert(w.prefs.hideIgnored && !w.tabs.isTabVisible(2));
    assert(w.prefs.events[Online] && w.prefs.events[Joined]
           && std::count(w.prefs.events.begin(), w.prefs.events.end(), true) == 2);
    assert(w.prefs.ignores("Probe42") && w.prefs.ignores("noxbotman") && w.prefs.ignores("zoaedk"));
    QTimer::singleShot(0, [] {
        auto *prompt = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
        assert(prompt);
        prompt->button(QMessageBox::No)->click();
    });
    w.initializePreferences(false);
    assert(!QFile::exists(Autostart::path()) && !QSettings().allKeys().isEmpty());
    // Use a custom online-only profile for the notification and sound tests below.
    w.prefs.events[Joined] = false;
    w.prefs.sound = w.prefs.hideIgnored = w.prefs.hideHosts = false;
    w.prefs.ignored.clear();
    w.prefs.interval = 60;
    w.applySettings();
    w.initializePreferences(false);
    const Preferences customProfile;
    assert(!customProfile.sound && !customProfile.events[Joined] && customProfile.ignored.isEmpty());
    assert(customProfile.interval == 60);
    QTimer::singleShot(0, [] {
        auto *dialog = QApplication::activeModalWidget();
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        for (auto *button : buttons->buttons())
            if (buttons->buttonRole(button) == QDialogButtonBox::ResetRole) button->click();
        QTimer::singleShot(0, [] {
            auto *preview = QApplication::activeModalWidget();
            assert(preview->findChild<QComboBox *>("pollInterval")->currentData() == 30);
            assert(preview->findChild<QListWidget *>("ignored")->count() == 3);
            preview->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Cancel)->click();
        });
    });
    w.settings();
    assert(w.prefs.interval == 60 && Preferences().ignored.isEmpty());
    auto setLogin = [&w](bool enable) {
        SettingsDialog dialog(&w, w.prefs, w.current, [](QString) {});
        auto *login = dialog.findChild<QCheckBox *>("autostart");
        auto *tray = dialog.findChild<QCheckBox *>("startInTray");
        assert(login->isChecked() != enable && tray->isEnabled() == login->isChecked());
        login->click();
        assert(tray->isEnabled() == enable);
        if (enable) tray->setChecked(true);
        dialog.findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
        assert(dialog.result() == QDialog::Accepted);
        dialog.apply(w.prefs);
        w.applySettings();
        assert(Autostart::enabled() == enable);
    };
    setLogin(true);
    assert(Preferences().startInTray);
    QFile desktop(Autostart::path());
    assert(desktop.open(QIODevice::ReadOnly));
    assert(desktop.readAll().contains("Exec=\"" + qApp->applicationFilePath().toUtf8() + "\" --autostart\n"));
    desktop.close();
    if (!QStandardPaths::findExecutable("desktop-file-validate").isEmpty())
        assert(QProcess::execute("desktop-file-validate", {Autostart::path()}) == 0);
    w.showAtStartup(true);
    assert(w.isVisible() == !w.trayAvailable());
    w.showAtStartup(false);
    assert(w.isVisible());
    w.hide();
    w.tray.hide();
    w.showAtStartup(true);
    assert(w.isVisible());
    w.hide();
    w.tray.show();
    setLogin(false);
    assert(!desktop.exists());
    assert(desktop.open(QIODevice::WriteOnly | QIODevice::NewOnly));
    desktop.write("[Desktop Entry]\nName=Other\n");
    desktop.close();
    assert(!Autostart::setEnabled(true) && !Autostart::setEnabled(false));
    assert(desktop.open(QIODevice::ReadOnly) && desktop.readAll() == "[Desktop Entry]\nName=Other\n");
    desktop.close();
    assert(desktop.remove());
    qInfo() << "XDG autostart, manual launch, tray fallback and foreign entry protection OK";
    assert(w.games.headerItem()->text(6) == "Name");
    assert(w.updateSnapshot("p16(new Array('#A','Лобби',37,0),new Array(0,'Игры',0,0,0,0,'#Lob_37_0',37,0),1)"));
    assert(w.players.topLevelItem(0)->text(1) == "Lobby");
    assert(w.current.changes(Snapshot(), w.prefs) == QStringList({"Player online: Игры"}));
    switchLanguage(Korean);
    assert(w.options.text() == "설정" && w.minimize.text() == "트레이로 최소화");
    assert(w.games.headerItem()->text(6) == "이름" && w.games.topLevelItem(0)->text(2) == "Лобби");
    assert(w.players.topLevelItem(0)->text(1) == "로비" && w.openAction->text() == "Nox Alarm 열기");
    assert(w.current.changes(Snapshot(), w.prefs) == QStringList({"플레이어 접속: Игры"}));
    assert(!w.updateSnapshot("bad") && w.status.text().contains("알 수 없는 XWIS 형식"));
    switchLanguage(Russian);
    assert(w.status.text().contains("Неизвестный формат XWIS"));
    assert(w.minimize.text() == "Свернуть в трей" && w.options.text() == "Настройки");
    assert(!w.findChild<QProcess *>());
    assert(w.updates.text() == "Проверить обновления");
    w.initialized = false;
    testListings();
    testEvents();
    assert(compareVersions("v1.2.3", "v1.2.2") > 0);
    assert(compareVersions("1.10.0", "1.9.0") > 0);
    assert(compareVersions("v1.0", "1.0.0") == 0);
    assert(compareVersions("v2", "v1.9.9") > 0);
    assert(compareVersions("v1.0.1-rc1", "v1.0.1") == 0);
    assert(compareVersions("v0.9", "v1.0") < 0);
    assert(compareVersions("unknown", "v0.0.1") < 0);
    assert(w.tabs.widget(0) == &w.games && w.tabs.currentWidget() == &w.games);
    assert(w.tabs.widget(1) == &w.players && w.tabs.widget(2) == &w.hosts);
    QTemporaryDir dir;
    assert(dir.isValid());
    assert(QFile::link("/usr/bin/true", dir.filePath("notify-send")));
    assert(QFile::link("/usr/bin/true", dir.filePath("paplay")));
    const auto path = qgetenv("PATH");
    qputenv("PATH", dir.path().toUtf8());
    QFile curlStub(dir.filePath("curl"));
    assert(curlStub.open(QIODevice::WriteOnly));
    curlStub.write("#!/bin/sh\n"
                   "case \" $* \" in\n"
                   "  *' --compressed '*) echo 'p16(new Array(0),new Array(0),1)' ;;\n"
                   "  *) printf '\\037\\213' ;;\n"
                   "esac\n");
    curlStub.close();
    assert(curlStub.setPermissions(QFile::ReadOwner | QFile::ExeOwner));
    w.fetch();
    assert(w.curl.waitForFinished() && w.state == Window::State::Updated);
    w.initialized = false;
    assert(w.prefs.events[Online] && !w.prefs.sound);
    const QByteArray first = "p16(new Array(0),new Array(0,'A',0,0,0,0,'#Lob_37_0',37,0),1)";
    const QByteArray next = "p16(new Array('#B\\'s_game','G1P3\xff',37,0),new Array("
                            "10,'a',4,1,8,'ABC',0,37,0,'B',0,0,0,0,'#B\\'s_game',37,"
                            "2,'Guest',12,2,-1,0,'#B\\'s_game',37,0),2)";
    assert(w.updateSnapshot(first));
    assert(w.players.topLevelItem(0)->text(1) == "Лобби");
    assert(!w.findChild<QProcess *>());
    assert(!w.updateSnapshot("bad data"));
    assert(w.players.topLevelItemCount() == 1);
    assert(w.updateSnapshot(next));
    assert(w.hosts.topLevelItemCount() == 1 && w.players.topLevelItemCount() == 2);
    assert(w.games.topLevelItem(0)->text(3) == "Guest");
    assert(w.games.topLevelItem(0)->text(2) == "Недоступно (G1P3)");
    assert(w.games.topLevelItem(0)->text(6).isEmpty() && w.games.topLevelItem(0)->text(15).isEmpty());
    assert(w.games.topLevelItem(0)->text(4) == "37" && w.games.isColumnHidden(4));
    assert(w.hosts.topLevelItem(0)->text(7) == "37" && w.hosts.isColumnHidden(7));
    const auto outside = w.players.findItems("a", Qt::MatchExactly);
    const auto guests = w.players.findItems("Guest", Qt::MatchExactly);
    assert(outside.size() == 1 && guests.size() == 1);
    assert(w.players.isColumnHidden(2) && outside.first()->text(7) == "ABC");
    assert(outside.first()->text(1) == "Вне игры");
    assert(guests.first()->text(1) == "В игре у B");
    auto *notification = w.findChild<QProcess *>();
    assert(notification && notification->arguments().last() == "Игрок появился онлайн: Guest");
    assert(notification->waitForFinished() && notification->exitCode() == 0);
    assert(w.updateSnapshot(next));
    assert(w.findChildren<QProcess *>().size() == 1);
    w.prefs.events[Online] = false;
    assert(w.updateSnapshot(first) && w.updateSnapshot(next));
    assert(w.findChildren<QProcess *>().size() == 1);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    assert(!w.findChild<QProcess *>());

    auto preview = [&w](const QString &file) { w.enqueue({file}); };
    SettingsDialog dialog(&w, w.prefs, w.current, preview);
    auto *servers = dialog.findChild<QTreeWidget *>();
    assert(servers && servers->topLevelItemCount() == 1);
    servers->topLevelItem(0)->setCheckState(0, Qt::Checked);
    QLineEdit *name = nullptr;
    for (auto *field : dialog.findChildren<QLineEdit *>())
        if (field->placeholderText() == "Имя игрока") name = field;
    assert(name);
    name->setText(" gUest ");
    name->returnPressed();
    name->setText("GUEST");
    name->returnPressed();
    for (auto *box : dialog.findChildren<QCheckBox *>()) box->setChecked(true);
    for (auto *combo : dialog.findChildren<QComboBox *>())
        if (combo->objectName() == "pollInterval") combo->setCurrentIndex(0);
    dialog.apply(w.prefs);
    w.applySettings();
    const Preferences saved;
    assert(saved.interval == 30);
    assert(saved.events == w.prefs.events && saved.sound && saved.hideIgnored && saved.hideHosts);
    assert(saved.ignored == QStringList({"gUest"}));
    assert(saved.thresholds == QVariantMap({{"#B's_game", 0}}));
    assert(!w.tabs.isTabVisible(2) && w.tabs.isTabVisible(1) && w.players.topLevelItemCount() == 1);
    assert(w.tabs.currentWidget() == &w.games && w.tabs.tabText(0) == "Игры · 1");
    assert(w.tabs.tabText(1) == "Игроки · 1" && w.tray.toolTip().contains("Игроки · 1\nИгры · 1"));
    assert(w.games.topLevelItem(0)->text(3) == "Guest");
    w.prefs.ignored << "b*";
    w.render();
    assert(w.games.topLevelItem(0)->text(1) == "B");
    assert(w.hosts.topLevelItemCount() == 1 && w.hosts.topLevelItem(0)->text(0) == "B");
    w.prefs.ignored.removeLast();
    assert(w.games.topLevelItem(0)->text(5) == "1");
    assert(w.updateSnapshot(next) && !w.findChild<QProcess *>());
    assert(!w.updateSnapshot("broken") && w.updateSnapshot(next) && !w.findChild<QProcess *>());
    w.prefs.events.fill(false);
    assert(w.updateSnapshot(first) && !w.findChild<QProcess *>());
    SettingsDialog offline(&w, w.prefs, w.current, preview);
    assert(offline.findChild<QTreeWidget *>()->topLevelItemCount() == 1);
    assert(w.updateSnapshot(next));
    auto *alert = w.findChild<QProcess *>();
    assert(alert && alert->arguments().last() == "#B's_game: игроков 1 (больше 0)");
    assert(alert->waitForFinished() && alert->exitCode() == 0);
    auto *audio = w.findChildren<QProcess *>().last();
    assert(audio->program() == "paplay" && QFile::exists(audio->arguments().last()));
    assert(audio->waitForFinished() && audio->exitCode() == 0);
    auto *list = dialog.findChild<QListWidget *>("ignored");
    list->setCurrentRow(0);
    for (auto *button : dialog.findChildren<QPushButton *>())
        if (button->text() == "Удалить") button->click();
    dialog.apply(w.prefs);
    w.applySettings();
    assert(Preferences().ignored.isEmpty() && w.players.topLevelItemCount() == 2);
    SettingsDialog thresholds(&w, w.prefs, Snapshot("G\t#Other\t\t\nG\t#B's_game\tB\t\n"), preview);
    auto *fields = thresholds.findChild<QListWidget *>("players");
    fields->item(3)->setCheckState(Qt::Checked);
    fields->item(0)->setCheckState(Qt::Unchecked);
    fields->item(1)->setCheckState(Qt::Unchecked);
    fields->item(3)->setCheckState(Qt::Unchecked);
    assert(fields->item(3)->checkState() == Qt::Checked);
    thresholds.findChild<QListWidget *>("games")->item(4)->setCheckState(Qt::Checked);
    thresholds.findChild<QListWidget *>("games")->item(15)->setCheckState(Qt::Checked);
    auto *online = thresholds.findChild<QComboBox *>("notifications");
    const QString custom = "/usr/share/sounds/freedesktop/stereo/message.oga";
    online->addItem("message.oga", custom);
    online->setCurrentIndex(2);
    thresholds.findChild<QComboBox *>("joined")->setCurrentIndex(1);
    assert(!thresholds.findChild<QPushButton *>("preview-joined")->isEnabled());
    thresholds.findChild<QPushButton *>("preview-notifications")->click();
    auto *firstSound = w.playing;
    assert(firstSound && firstSound->arguments().last() == custom);
    w.enqueue({"system", custom});
    assert(w.playing == firstSound && w.pendingSounds.size() == 2);
    assert(firstSound->waitForFinished());
    assert(w.playing && w.playing->arguments().last().endsWith("message-new-instant.oga"));
    assert(w.playing->waitForFinished());
    assert(w.playing && w.playing->arguments().last() == custom);
    assert(w.playing->waitForFinished() && !w.playing);
    qputenv("PATH", path);
    auto *table = thresholds.findChild<QTreeWidget *>();
    assert(table->topLevelItemCount() == 2);
    for (int i = 0; i < 2; ++i) {
        auto *item = table->topLevelItem(i);
        item->setCheckState(0, Qt::Checked);
        qobject_cast<QSpinBox *>(table->itemWidget(item, 2))->setValue(i + 2);
    }
    thresholds.apply(w.prefs);
    w.applySettings();
    assert(w.players.sortColumn() == 3 && w.players.isColumnHidden(0));
    assert(w.players.topLevelItem(0)->text(0) == "Guest");
    assert(w.players.topLevelItem(1)->text(3) == "10");
    assert(!w.games.isColumnHidden(4) && !w.games.isColumnHidden(15) && w.hosts.isColumnHidden(7));
    w.players.sortByColumn(3, Qt::DescendingOrder);
    for (auto *view : {&w.players, &w.hosts, &w.games}) {
        assert(view->header()->sectionsMovable() && view->header()->isFirstSectionMovable());
    }
    w.players.header()->moveSection(3, 0);
    w.hosts.header()->moveSection(0, 1);
    w.games.header()->moveSection(15, 0);
    w.prefs.visible[Games] &= ~(1 << 15);
    w.applySettings();
    assert(w.games.isColumnHidden(15));
    assert(w.updateSnapshot(next));
    w.prefs.visible[Games] |= 1 << 15;
    w.applySettings();
    assert(!w.games.isColumnHidden(15) && w.games.header()->logicalIndex(0) == 15);
    assert(w.players.topLevelItem(0)->text(0) == "a");
    switchLanguage(Korean);
    assert(w.games.header()->logicalIndex(0) == 15 && w.games.headerItem()->text(15) == "포트");
    assert(w.players.header()->logicalIndex(0) == 3 && w.hosts.header()->logicalIndex(0) == 1);
    assert(w.players.header()->sortIndicatorOrder() == Qt::DescendingOrder);
    assert(w.players.sortColumn() == 3 && w.players.isColumnHidden(0) && w.players.topLevelItem(0)->text(0) == "a");
    assert(w.games.topLevelItem(0)->text(2) == "정보 없음 (G1P3)");
    assert(QProcess::execute(qApp->applicationFilePath(), {"--read-settings", configPath}) == 0);
    qInfo() << "Events, thresholds, filters, persistence, notification and sound arguments OK";

    w.tabs.setCurrentWidget(&w.players);
    w.show();
    QApplication::processEvents();
    auto toggleIgnore = [&w] {
        const auto pos = w.players.visualItemRect(w.players.topLevelItem(0)).center();
        QTimer::singleShot(0, [] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            assert(menu);
            menu->setActiveAction(menu->actions().first());
            QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QApplication::sendEvent(menu, &enter);
        });
        w.players.customContextMenuRequested(pos);
    };
    w.prefs.hideIgnored = false;
    toggleIgnore();
    assert(w.prefs.ignored == QStringList({"a"}));
    toggleIgnore();
    assert(w.prefs.ignored.isEmpty());
    w.tray.hide();
    w.minimize.click();
    assert(w.isVisible() && w.isMinimized());
    QApplication::processEvents();
    assert(w.isVisible());
    w.restore();
    w.tray.show();
    QApplication::processEvents();
    qInfo() << "English, Russian, Korean and taskbar fallback OK";
    if (QSystemTrayIcon::isSystemTrayAvailable()) {
        w.minimize.click();
        assert(!w.isVisible());
        w.openAction->trigger();
        assert(w.isVisible() && !w.isMinimized());
        w.close();
        assert(!w.isVisible());
        w.menu.actions().first()->trigger();
        assert(w.isVisible());
        w.showMinimized();
        QApplication::processEvents();
        assert(!w.isVisible());
        w.tray.activated(QSystemTrayIcon::Trigger);
        assert(w.isVisible() && !w.isMinimized());
        qInfo() << "Tray close, minimize and restore OK";
    }
    QTimer::singleShot(100, w.menu.actions().last(), &QAction::trigger);
    QTimer::singleShot(2000, [] { QCoreApplication::exit(1); });
    return qApp->exec();
}
