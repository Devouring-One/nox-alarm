#pragma once

#include <QCoreApplication>
#include <QMap>
#include <QRegularExpression>
#include <QSettings>
#include <QStringDecoder>
#include <QStringList>
#include <QtEndian>
#include <array>

enum Language { English, Russian, Korean };
inline Language language = English;
inline const QStringList languageCodes{"en", "ru", "ko"};

enum Event { Online, Offline, Joined, Left, Created, Closed, EventCount, Threshold = EventCount, SoundCount };
constexpr const char *keys[] = {"notifications", "offline", "joined", "left", "created", "closed", "threshold"};
inline QString eventLabel(int i) {
    switch (i) {
    case Online: return QCoreApplication::translate("eventLabel", "Player online");
    case Offline: return QCoreApplication::translate("eventLabel", "Player offline");
    case Joined: return QCoreApplication::translate("eventLabel", "Player joined a game");
    case Left: return QCoreApplication::translate("eventLabel", "Player left a game");
    case Created: return QCoreApplication::translate("eventLabel", "Game created");
    case Closed: return QCoreApplication::translate("eventLabel", "Game closed");
    default: return QCoreApplication::translate("eventLabel", "Player threshold exceeded");
    }
}

enum Table { Players, Hosts, Games, TableCount };
constexpr const char *tableKeys[] = {"players", "hosts", "games"};
inline QString tableName(int t) {
    switch (t) {
    case Players: return QCoreApplication::translate("tableName", "Players");
    case Hosts: return QCoreApplication::translate("tableName", "Hosts");
    default: return QCoreApplication::translate("tableName", "Games");
    }
}
inline QStringList headers(int t) {
    if (t == Players)
        return {QCoreApplication::translate("headers", "Player"), QCoreApplication::translate("headers", "Location"),
                QCoreApplication::translate("headers", "Channel"), QCoreApplication::translate("headers", "Rank"),
                QCoreApplication::translate("headers", "Wins"), QCoreApplication::translate("headers", "Losses"),
                QCoreApplication::translate("headers", "Points"), QCoreApplication::translate("headers", "Clan"),
                QCoreApplication::translate("headers", "SKU")};
    if (t == Hosts)
        return {QCoreApplication::translate("headers", "Host"), QCoreApplication::translate("headers", "Channel"),
                QCoreApplication::translate("headers", "Rank"), QCoreApplication::translate("headers", "Wins"),
                QCoreApplication::translate("headers", "Losses"), QCoreApplication::translate("headers", "Points"),
                QCoreApplication::translate("headers", "Clan"), QCoreApplication::translate("headers", "SKU")};
    return {QCoreApplication::translate("headers", "Channel"), QCoreApplication::translate("headers", "Host"),
            QCoreApplication::translate("headers", "Description"), QCoreApplication::translate("headers", "XWIS players"),
            QCoreApplication::translate("headers", "SKU"), QCoreApplication::translate("headers", "XWIS count"),
            QCoreApplication::translate("headers", "Name"), QCoreApplication::translate("headers", "Map"),
            QCoreApplication::translate("headers", "Mode"), QCoreApplication::translate("headers", "Players"),
            QCoreApplication::translate("headers", "Player limit"), QCoreApplication::translate("headers", "Access"),
            QCoreApplication::translate("headers", "Min ping (ms)"), QCoreApplication::translate("headers", "Max ping (ms)"),
            QCoreApplication::translate("headers", "Banned classes"), QCoreApplication::translate("headers", "Port"),
            QCoreApplication::translate("headers", "Quest stage"), QCoreApplication::translate("headers", "Resolution"),
            QCoreApplication::translate("headers", "Flags"), QCoreApplication::translate("headers", "Spell mask"),
            QCoreApplication::translate("headers", "Weapon mask"), QCoreApplication::translate("headers", "Armor mask"),
            QCoreApplication::translate("headers", "Tag"), QCoreApplication::translate("headers", "Version")};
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
        for (const auto &pattern : ignored) {
            if (!pattern.contains('*') && !pattern.contains('?')) {
                if (!pattern.compare(name, Qt::CaseInsensitive)) return true;
            } else {
                const auto regexp = QRegularExpression::wildcardToRegularExpression(pattern);
                if (QRegularExpression(regexp, QRegularExpression::CaseInsensitiveOption)
                        .match(name).hasMatch())
                    return true;
            }
        }
        return false;
    }

    enum class Source { User, Defaults };

    explicit Preferences(Source source = Source::User) {
        QSettings user;
        QSettings defaults(":/defaults.ini", QSettings::IniFormat);
        const auto &s = source == Source::Defaults || user.allKeys().isEmpty() ? defaults : user;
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
            title = QCoreApplication::translate("Game", "Unavailable (G1P3)");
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
            {0x10, "KOTR"}, {0x20, "CTF"}, {0x40, QCoreApplication::translate("Game", "Flagball")},
            {0x80, QCoreApplication::translate("Game", "Chat")}, {0x100, QCoreApplication::translate("Game", "Arena")},
            {0x400, QCoreApplication::translate("Game", "Elimination")},
            {0x1000, QCoreApplication::translate("Game", "Quest")}, {0x800, QCoreApplication::translate("Game", "Co-op")}
        };
        QString mode = QCoreApplication::translate("Game", "Custom");
        for (const auto &[mask, label] : modes) {
            if (flags & mask) {
                mode = label;
                break;
            }
        }
        const QStringList access{QCoreApplication::translate("Game", "Open"), QCoreApplication::translate("Game", "Closed"),
                                 QCoreApplication::translate("Game", "Password")};
        const QStringList classes{QCoreApplication::translate("Game", "Warrior"), QCoreApplication::translate("Game", "Wizard"),
                                  QCoreApplication::translate("Game", "Conjurer"), "0x08"};
        QStringList banned;
        for (int i = 0; i < classes.size(); ++i)
            if (r[0] & (1 << i)) banned << classes[i];
        const QStringList resolutions{"640×480", "800×600", "1024×768"};
        auto ping = [&](int offset) -> QVariant {
            return word(offset) == 0xffff ? QVariant(QCoreApplication::translate("Game", "Unlimited")) : QVariant(int(word(offset)));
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
                   banned.isEmpty() ? QCoreApplication::translate("Game", "None") : banned.join(", "),
                   port ? QVariant(int(port)) : QVariant(QCoreApplication::translate("Game", "18590 (default)")),
                   flags & 0x1000 ? QVariant(int(word(65))) : QVariant(),
                   resolutions.value(r[2] & 0x7f, QCoreApplication::translate("Game", "Unknown")),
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
                messages << channel + QCoreApplication::translate("Snapshot", ": %1 players (over %2)").arg(count).arg(limit.toInt());
        }
        if (messages.size() > beforeThresholds) addSound(Threshold);
        return messages;
    }
};
