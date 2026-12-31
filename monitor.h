#pragma once

#include <QMap>
#include <QSettings>
#include <QStringDecoder>
#include <QStringList>
#include <QtEndian>
#include <array>

enum Language { English, Russian, Korean };
inline Language language = English;
inline const QStringList languageCodes{"en", "ru", "ko"};
inline QString ui(const char *en, const char *ru, const char *ko) {
    return QString::fromUtf8(language == Russian ? ru : language == Korean ? ko : en);
}

enum Event { Online, Offline, Joined, Left, Created, Closed, EventCount, Threshold = EventCount, SoundCount };
constexpr const char *keys[] = {"notifications", "offline", "joined", "left", "created", "closed", "threshold"};
inline QString eventLabel(int i) {
    static const QStringList labels[] = {
        {"Player online", "Player offline", "Player joined a game", "Player left a game",
         "Game created", "Game closed", "Player threshold exceeded"},
        {"Игрок появился онлайн", "Игрок вышел из сети",
                                 "Игрок вошёл в игру", "Игрок покинул игру",
                                 "Создана игра", "Игра закрыта", "Превышен порог игроков"},
        {"플레이어 접속", "플레이어 접속 종료", "플레이어 게임 입장", "플레이어 게임 퇴장",
         "게임 생성", "게임 종료", "플레이어 수 기준 초과"}
    };
    return labels[language][i];
}

enum Table { Players, Hosts, Games, TableCount };
constexpr const char *tableKeys[] = {"players", "hosts", "games"};
inline QString tableName(int t) {
    static const QStringList names[] = {{"Players", "Hosts", "Games"}, {"Игроки", "Хосты", "Игры"},
                                        {"플레이어", "호스트", "게임"}};
    return names[language][t];
}
inline const QStringList &headers(int t) {
    static const QStringList columns[][TableCount] = {{
    {"Player", "Location", "Channel", "Rank", "Wins", "Losses", "Points", "Clan", "SKU"},
    {"Host", "Channel", "Rank", "Wins", "Losses", "Points", "Clan", "SKU"},
    {"Channel", "Host", "Description", "XWIS players", "SKU", "XWIS count",
     "Name", "Map", "Mode", "Players", "Player limit", "Access",
     "Min ping (ms)", "Max ping (ms)", "Banned classes", "Port",
     "Quest stage", "Resolution", "Flags", "Spell mask", "Weapon mask",
     "Armor mask", "Tag", "Version"}
    }, {
    {"Игрок", "Где сейчас", "Канал", "Ранг", "Победы", "Поражения", "Очки", "Клан", "SKU"},
    {"Хост", "Канал", "Ранг", "Победы", "Поражения", "Очки", "Клан", "SKU"},
    {"Канал", "Хост", "Описание", "Игроки XWIS", "SKU", "Число XWIS",
     "Название", "Карта", "Режим", "Игроков в игре", "Лимит", "Доступ",
     "Мин. пинг, мс", "Макс. пинг, мс", "Запрещённые классы", "Порт",
     "Этап квеста", "Разрешение", "Флаги", "Заклинания (маска)", "Оружие (маска)",
     "Броня (маска)", "Метка", "Версия"}
    }, {
    {"플레이어", "현재 위치", "채널", "순위", "승리", "패배", "점수", "클랜", "SKU"},
    {"호스트", "채널", "순위", "승리", "패배", "점수", "클랜", "SKU"},
    {"채널", "호스트", "설명", "XWIS 플레이어", "SKU", "XWIS 인원",
     "이름", "맵", "모드", "게임 내 인원", "최대 인원", "입장 조건",
     "최소 핑(ms)", "최대 핑(ms)", "금지 직업", "포트",
     "퀘스트 단계", "해상도", "플래그", "주문 마스크", "무기 마스크",
     "방어구 마스크", "태그", "버전"}
    }};
    return columns[language][t];
}

struct Preferences {
    Language locale = English;
    std::array<bool, EventCount> events{};
    std::array<QString, SoundCount> sounds;
    std::array<int, TableCount> visible{3, 3, 15};
    bool sound = false, hideHosts = false, hideIgnored = false, startInTray = false;
    int interval = 60;
    QStringList ignored;
    QVariantMap thresholds;

    bool ignores(const QString &name) const {
        return ignored.contains(name, Qt::CaseInsensitive);
    }

    Preferences() {
        QSettings s;
        const auto code = s.value("language", "en").toString();
        if (code == "ru") locale = Russian;
        if (code == "ko") locale = Korean;
        for (int i = 0; i < EventCount; ++i) events[i] = s.value(keys[i], false).toBool();
        for (int i = 0; i < SoundCount; ++i)
            sounds[i] = s.value(QString("sounds/") + keys[i], "system").toString();
        for (int i = 0; i < TableCount; ++i) {
            const int mask = s.value(QString("columns/") + tableKeys[i]).toInt();
            if (mask & ((1 << headers(i).size()) - 1)) visible[i] = mask;
        }
        sound = s.value("sound", false).toBool();
        startInTray = s.value("startInTray", false).toBool();
        hideHosts = s.value("hideHosts", false).toBool();
        hideIgnored = s.value("hideIgnored", false).toBool();
        interval = s.value("interval", 60).toInt();
        if (interval != 30 && interval != 60) interval = 60;
        ignored = s.value("ignored").toStringList();
        thresholds = s.value("thresholds").toMap();
    }

    bool save() const {
        QSettings s;
        s.setValue("language", languageCodes[locale]);
        for (int i = 0; i < EventCount; ++i) s.setValue(keys[i], events[i]);
        for (int i = 0; i < SoundCount; ++i) s.setValue(QString("sounds/") + keys[i], sounds[i]);
        for (int i = 0; i < TableCount; ++i) s.setValue(QString("columns/") + tableKeys[i], visible[i]);
        s.setValue("sound", sound);
        s.setValue("startInTray", startInTray);
        s.setValue("hideHosts", hideHosts);
        s.setValue("hideIgnored", hideIgnored);
        s.setValue("interval", interval);
        s.setValue("ignored", ignored);
        s.setValue("thresholds", thresholds);
        s.sync();
        return s.status() == QSettings::NoError;
    }
};

struct Player {
    QString name, channel;
    bool host;
    QStringList stats;

    QString game() const {
        return host || channel.startsWith("#Lob_") ? QString() : channel;
    }
};

struct Game {
    QString channel, owner, title, sku;
    QVariantList details;

    explicit Game(const QStringList &fields)
        : channel(fields[1]), owner(fields[2]), title(fields[3]), sku(fields.value(4)) {
        if (fields.size() <= 5) return;
        const auto record = QByteArray::fromHex(fields[5].toLatin1());
        if (record.size() != 69 || fields.size() != 8) {
            title = ui("Unavailable (G1P3)", "Недоступно (G1P3)", "정보 없음 (G1P3)");
            return;
        }
        const auto *r = reinterpret_cast<const uchar *>(record.constData());
        auto word = [r](int offset) { return qFromLittleEndian<quint16>(r + offset); };
        auto text = [&record](int offset, int width) {
            const auto raw = record.mid(offset, width).split('\0').first();
            if (raw.isValidUtf8()) return QString::fromUtf8(raw);
            QStringDecoder decoder("Windows-1251");
            return decoder.isValid() ? QString(decoder.decode(raw)) : QString::fromLatin1(raw);
        };
        const auto name = text(20, 15);
        const auto map = text(11, 9);
        const auto flags = word(63);
        const std::pair<int, QString> modes[] = {
            {0x10, "KOTR"}, {0x20, "CTF"}, {0x40, ui("Flagball", "Flagball", "플래그볼")},
            {0x80, ui("Chat", "Чат", "채팅")}, {0x100, ui("Arena", "Арена", "아레나")},
            {0x400, ui("Elimination", "На выбывание", "섬멸전")},
            {0x1000, ui("Quest", "Квест", "퀘스트")}, {0x800, ui("Co-op", "Кооператив", "협동")}
        };
        QString mode = ui("Custom", "Другой", "사용자 지정");
        for (const auto &[mask, label] : modes) {
            if (flags & mask) {
                mode = label;
                break;
            }
        }
        const QStringList access{ui("Open", "Открыто", "공개"), ui("Closed", "Закрыто", "입장 불가"),
                                 ui("Password", "Пароль", "비밀번호")};
        const QStringList classes{ui("Warrior", "Воин", "전사"), ui("Wizard", "Маг", "마법사"),
                                  ui("Conjurer", "Заклинатель", "소환술사"), "0x08"};
        QStringList banned;
        for (int i = 0; i < classes.size(); ++i)
            if (r[0] & (1 << i)) banned << classes[i];
        const QStringList resolutions{"640×480", "800×600", "1024×768"};
        auto ping = [&](int offset) -> QVariant {
            return word(offset) == 0xffff ? QVariant(ui("Unlimited", "Без ограничения", "제한 없음")) : QVariant(int(word(offset)));
        };
        auto mask = [r](int offset) {
            return QString("%1").arg(qFromLittleEndian<quint32>(r + offset), 8, 16, QChar('0')).toUpper();
        };
        const auto port = word(9);
        const auto accessLabel = access.value(r[0] >> 4);
        QStringList summary{name, map, mode, QString("%1/%2").arg(r[3]).arg(r[4]), accessLabel};
        summary.removeAll("");
        title = summary.join(" · ");
        details = {name, map, mode, int(r[3]), int(r[4]), accessLabel, ping(5), ping(7),
                   banned.isEmpty() ? ui("None", "Нет", "없음") : banned.join(", "),
                   port ? QVariant(int(port)) : QVariant(ui("18590 (default)", "18590 (стандартный)", "18590 (기본값)")),
                   flags & 0x1000 ? QVariant(int(word(65))) : QVariant(),
                   resolutions.value(r[2] & 0x7f, ui("Unknown", "Неизвестно", "알 수 없음")),
                   "0x" + QString::number(flags, 16).toUpper(),
                   QString::fromLatin1(record.mid(35, 20).toHex().toUpper()), mask(55), mask(59),
                   fields[6] + "1P3", "0x" + fields[7]};
    }
};

struct Snapshot {
    QMap<QString, Player> users;
    QMap<QString, Game> games;
    QMap<QString, int> counts;

    explicit Snapshot(const QString &data = {}) {
        for (const auto &row : data.split('\n', Qt::SkipEmptyParts)) {
            const auto fields = row.split('\t');
            const auto key = fields[1].toCaseFolded();
            if (fields[0] == "G")
                games.insert(key, Game(fields));
            else
                users.insert(key, {fields[1], fields[2], fields[0] == "H", fields.mid(3)});
        }
        for (const auto &user : users)
            if (!user.game().isEmpty()) ++counts[user.channel.toCaseFolded()];
    }

    QStringList changes(const Snapshot &old, const Preferences &prefs, QStringList *sounds = nullptr) const {
        std::array<QStringList, EventCount> groups;
        for (const auto &[key, user] : users.asKeyValueRange()) {
            if (user.host || prefs.ignores(user.name)) continue;
            const auto before = old.users.constFind(key);
            if (before == old.users.cend()) groups[Online] << user.name;
            if (!user.game().isEmpty() && (before == old.users.cend()
                || user.game().compare(before->game(), Qt::CaseInsensitive) != 0))
                groups[Joined] << user.name + " → " + user.channel;
        }
        for (const auto &[key, user] : old.users.asKeyValueRange()) {
            if (user.host || prefs.ignores(user.name)) continue;
            const auto after = users.constFind(key);
            if (after == users.cend()) groups[Offline] << user.name;
            if (!user.game().isEmpty() && (after == users.cend()
                || user.game().compare(after->game(), Qt::CaseInsensitive) != 0))
                groups[Left] << user.name + " ← " + user.channel;
        }
        for (const auto &[key, game] : games.asKeyValueRange())
            if (!old.games.contains(key) && !prefs.ignores(game.owner))
                groups[Created] << game.channel;
        for (const auto &[key, game] : old.games.asKeyValueRange())
            if (!games.contains(key) && !prefs.ignores(game.owner))
                groups[Closed] << game.channel;

        QStringList messages;
        auto addSound = [&](int i) {
            if (sounds && prefs.sound && !prefs.sounds[i].isEmpty()) sounds->append(prefs.sounds[i]);
        };
        for (int i = 0; i < EventCount; ++i) {
            if (prefs.events[i] && !groups[i].isEmpty()) {
                messages << eventLabel(i) + ": " + groups[i].join(", ");
                addSound(i);
            }
        }
        const auto beforeThresholds = messages.size();
        for (const auto &[channel, limit] : prefs.thresholds.asKeyValueRange()) {
            const auto key = channel.toCaseFolded();
            const int count = counts.value(key);
            if (old.counts.value(key) <= limit.toInt() && count > limit.toInt())
                messages << channel + ui(": %1 players (over %2)", ": игроков %1 (больше %2)",
                                          ": 플레이어 %1명 (기준 %2명 초과)").arg(count).arg(limit.toInt());
        }
        if (messages.size() > beforeThresholds) addSound(Threshold);
        return messages;
    }
};
