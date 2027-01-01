#pragma once

#include "monitor.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <functional>

inline QString appImagePath() {
#ifdef Q_OS_LINUX
    const auto image = qEnvironmentVariable("APPIMAGE");
    const auto mount = qEnvironmentVariable("APPDIR");
    if (!mount.isEmpty() && QCoreApplication::applicationFilePath().startsWith(mount + '/'))
        return image;
#endif
    return {};
}

namespace Autostart {
#ifdef Q_OS_WIN
inline QString path() {
    return "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
}

inline QString entry() {
    return '"' + QDir::toNativeSeparators(QCoreApplication::applicationFilePath()) + "\" --autostart";
}

inline bool enabled() {
    return QSettings(path(), QSettings::NativeFormat).value("NoxAlarm").toString() == entry();
}

inline bool setEnabled(bool enable) {
    QSettings run(path(), QSettings::NativeFormat);
    if (run.contains("NoxAlarm") && !enabled()) return false;
    if (enable) run.setValue("NoxAlarm", entry());
    else run.remove("NoxAlarm");
    run.sync();
    return run.status() == QSettings::NoError;
}
#else
inline QString path() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + "/autostart/nox-alarm.desktop";
}

inline QByteArray entry() {
    auto program = appImagePath();
    if (program.isEmpty()) program = QCoreApplication::applicationFilePath();
    program.replace("\\", "\\\\").replace("\"", "\\\"").replace("$", "\\$").replace("`", "\\`");
    program.replace("\\", "\\\\").replace("%", "%%").replace("\n", "\\n").replace("\r", "\\r");
    return "[Desktop Entry]\nType=Application\nName=Nox Alarm\nIcon=applications-games\n"
           "Terminal=false\nX-NoxAlarm-Managed=true\nExec=\"" + program.toUtf8() + "\" --autostart\n";
}

inline bool enabled() {
    QFile file(path());
    const QFileInfo info(file);
    return !info.isSymLink() && info.isFile() && file.open(QIODevice::ReadOnly)
        && file.read(8192).contains("\nX-NoxAlarm-Managed=true\n");
}

inline bool setEnabled(bool enable) {
    QFile file(path());
    if (!enable) return enabled() && file.remove();
    if (!QDir().mkpath(QFileInfo(file).absolutePath()) || !file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return false;
    const auto bytes = entry();
    if (file.write(bytes) == bytes.size() && file.flush()) return true;
    file.remove();
    return false;
}
#endif
}

class SettingsDialog : public QDialog {
    Q_OBJECT
    std::array<QCheckBox *, EventCount> events;
    std::array<QListWidget *, TableCount> fields;
    std::array<QComboBox *, SoundCount> choices;
    QComboBox languages, pollInterval;
    const bool wasEnabled = Autostart::enabled();
    QCheckBox autostart;
    QCheckBox inTray;
    QCheckBox sound;
    QCheckBox hideHosts;
    QCheckBox hideIgnored;
    QTreeWidget servers;
    QListWidget ignored;
    QLineEdit name;

    void addName() {
        const auto text = name.text().trimmed();
        if (text.isEmpty()) return;
        if (ignored.findItems(text, Qt::MatchFixedString).isEmpty()) ignored.addItem(text);
        name.clear();
    }

    static void selectFile(QComboBox *choice, const QString &path) {
        if (choice->count() > 2) choice->removeItem(2);
        choice->addItem(QFileInfo(path).fileName(), path);
        choice->setItemData(2, path, Qt::ToolTipRole);
        choice->setCurrentIndex(2);
    }

public:
    static constexpr int RestoreDefaults = 2;

    SettingsDialog(QWidget *parent, const Preferences &prefs, const Snapshot &snapshot,
                   std::function<void(QString)> preview)
        : QDialog(parent) {
        autostart.setText(tr("Start Nox Alarm at login"));
        inTray.setText(tr("Start in the tray"));
        sound.setText(tr("Play notification sounds"));
        hideHosts.setText(tr("Hide the Hosts tab"));
        hideIgnored.setText(tr("Also hide these players on the Players tab"));
        setWindowTitle(tr("Nox Alarm Settings"));
        resize(740, 490);
        auto *layout = new QVBoxLayout(this);
        auto *tabs = new QTabWidget(this);
        layout->addWidget(tabs);
        auto page = [tabs](const QString &title) {
            auto *widget = new QWidget;
            tabs->addTab(widget, title);
            return new QVBoxLayout(widget);
        };
        auto *general = page(tr("Events and display"));
        auto *languageRow = new QHBoxLayout;
        languageRow->addWidget(new QLabel(tr("Language")));
        languages.setObjectName("language");
        languages.addItems({"English", "Русский", "한국어"});
        languages.setCurrentIndex(prefs.locale);
        languageRow->addWidget(&languages);
        languageRow->addStretch();
        general->addLayout(languageRow);
        auto *pollRow = new QHBoxLayout;
        pollRow->addWidget(new QLabel(tr("Check interval")));
        pollInterval.setObjectName("pollInterval");
        pollInterval.addItem(tr("30 seconds"), 30);
        pollInterval.addItem(tr("60 seconds"), 60);
        pollInterval.setCurrentIndex(prefs.interval == 30 ? 0 : 1);
        pollRow->addWidget(&pollInterval);
        pollRow->addStretch();
        general->addLayout(pollRow);
        general->addWidget(new QLabel(tr("<b>Notifications</b>")));
        for (int i = 0; i < EventCount; ++i) {
            events[i] = new QCheckBox(eventLabel(i));
            events[i]->setChecked(prefs.events[i]);
            general->addWidget(events[i]);
        }
        sound.setChecked(prefs.sound);
        general->addSpacing(10);
        general->addWidget(&sound);
        general->addStretch();
        hideHosts.setChecked(prefs.hideHosts);
        general->addWidget(&hideHosts);
        autostart.setObjectName("autostart");
        inTray.setObjectName("startInTray");
        autostart.setChecked(wasEnabled);
        inTray.setChecked(prefs.startInTray);
        inTray.setEnabled(wasEnabled);
        connect(&autostart, &QCheckBox::toggled, &inTray, &QCheckBox::setEnabled);
        general->addWidget(&autostart);
        auto *trayRow = new QHBoxLayout;
        trayRow->addSpacing(24);
        trayRow->addWidget(&inTray);
        general->addLayout(trayRow);

        auto *limits = page(tr("Player counts"));
        auto *help = new QLabel(tr("Select servers to be notified when the count rises from X or fewer to more than X. "
                                "Hosts are excluded, ignored players are counted. Other events are not filtered."));
        help->setWordWrap(true);
        limits->addWidget(help);
        servers.setRootIsDecorated(false);
        servers.setHeaderLabels({tr("Server"), tr("Now"), tr("Over X")});
        servers.header()->setSectionResizeMode(0, QHeaderView::Stretch);
        servers.header()->setStretchLastSection(false);
        limits->addWidget(&servers);
        QMap<QString, QString> channels;
        for (const auto &[key, game] : snapshot.games.asKeyValueRange())
            channels.insert(key, game.channel);
        for (const auto &channel : prefs.thresholds.keys())
            channels.insert(channel.toCaseFolded(), channel);
        for (const auto &[key, channel] : channels.asKeyValueRange()) {
            const auto count = snapshot.games.contains(key)
                ? QString::number(snapshot.counts.value(key)) : tr("Offline");
            auto *item = new QTreeWidgetItem(&servers, {channel, count});
            item->setCheckState(0, prefs.thresholds.contains(channel) ? Qt::Checked : Qt::Unchecked);
            auto *spin = new QSpinBox;
            spin->setRange(0, 9999);
            spin->setValue(prefs.thresholds.value(channel, 0).toInt());
            servers.setItemWidget(item, 2, spin);
        }
        if (channels.isEmpty()) limits->addWidget(new QLabel(tr("No games available. Refresh the list.")));

        auto *block = page(tr("Ignore"));
        block->addWidget(new QLabel(tr("Mute notifications for these players (case-insensitive; * and ? wildcards allowed):")));
        auto *row = new QHBoxLayout;
        name.setPlaceholderText(tr("Player name"));
        row->addWidget(&name);
        auto *add = new QPushButton(tr("Add"));
        auto *remove = new QPushButton(tr("Remove"));
        row->addWidget(add);
        row->addWidget(remove);
        block->addLayout(row);
        ignored.setObjectName("ignored");
        ignored.addItems(prefs.ignored);
        ignored.setSortingEnabled(true);
        block->addWidget(&ignored);
        hideIgnored.setChecked(prefs.hideIgnored);
        block->addWidget(&hideIgnored);
        connect(add, &QPushButton::clicked, this, &SettingsDialog::addName);
        connect(&name, &QLineEdit::returnPressed, this, &SettingsDialog::addName);
        connect(remove, &QPushButton::clicked, this, [this] {
            delete ignored.takeItem(ignored.currentRow());
        });

        auto *display = page(tr("Columns"));
        display->addWidget(new QLabel(tr("Keep at least one column visible in each table.")));
        auto *grid = new QGridLayout;
        display->addLayout(grid);
        for (int t = 0; t < TableCount; ++t) {
            grid->addWidget(new QLabel(tableName(t)), 0, t);
            auto *list = fields[t] = new QListWidget;
            list->setObjectName(tableKeys[t]);
            grid->addWidget(list, 1, t);
            for (int i = 0; i < headers(t).size(); ++i) {
                auto *item = new QListWidgetItem(headers(t)[i], list);
                item->setCheckState(prefs.visible[t] & (1 << i) ? Qt::Checked : Qt::Unchecked);
            }
            connect(list, &QListWidget::itemChanged, this, [list](QListWidgetItem *changed) {
                for (int i = 0; i < list->count(); ++i)
                    if (list->item(i)->checkState() == Qt::Checked) return;
                changed->setCheckState(Qt::Checked);
            });
        }

        auto *sounds = page(tr("Sounds"));
        auto *hint = new QLabel(tr("The main sound switch is on the first tab. Preview works even when notifications are off."));
        hint->setWordWrap(true);
        sounds->addWidget(hint);
        auto *rows = new QGridLayout;
        sounds->addLayout(rows);
        rows->setColumnStretch(1, 1);
        for (int i = 0; i < SoundCount; ++i) {
            rows->addWidget(new QLabel(eventLabel(i)), i, 0);
            auto *choice = choices[i] = new QComboBox;
            choice->setObjectName(keys[i]);
            choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            choice->setMinimumContentsLength(12);
            choice->addItem(tr("System default"), "system");
            choice->addItem(tr("Silent"), QString(""));
            const auto &value = prefs.sounds[i];
            if (value.isEmpty()) choice->setCurrentIndex(1);
            else if (value != "system") selectFile(choice, value);
            rows->addWidget(choice, i, 1);
            auto *browse = new QPushButton(tr("File…"));
            auto *play = new QPushButton(tr("Preview"));
            play->setObjectName(QString("preview-") + keys[i]);
            rows->addWidget(browse, i, 2);
            rows->addWidget(play, i, 3);
            connect(browse, &QPushButton::clicked, this, [this, choice] {
                const auto path = QFileDialog::getOpenFileName(this, tr("Choose a sound"), {},
                    tr("Audio") + " (*.wav *.ogg *.oga *.flac *.mp3);;" +
                    tr("All files") + " (*)");
                if (!path.isEmpty()) selectFile(choice, path);
            });
            play->setEnabled(!value.isEmpty());
            connect(choice, &QComboBox::currentIndexChanged, play, [choice, play] {
                play->setEnabled(!choice->currentData().toString().isEmpty());
            });
            connect(play, &QPushButton::clicked, this, [choice, preview] {
                preview(choice->currentData().toString());
            });
        }
        sounds->addStretch();
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
        buttons->button(QDialogButtonBox::Save)->setText(tr("Save"));
        buttons->button(QDialogButtonBox::Cancel)->setText(tr("Cancel"));
        auto *reset = buttons->addButton(tr("Restore defaults"), QDialogButtonBox::ResetRole);
        connect(reset, &QPushButton::clicked, this, [this] { done(RestoreDefaults); });
        layout->addWidget(buttons);
        for (auto *button : findChildren<QPushButton *>()) button->setAutoDefault(false);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (autostart.isChecked() != wasEnabled && !Autostart::setEnabled(autostart.isChecked())) {
                QMessageBox::warning(this, "Nox Alarm",
                    tr("Could not change autostart. Check permissions or an existing entry:") +
                    "\n" + Autostart::path());
                return;
            }
            accept();
        });
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    }

    void apply(Preferences &prefs) {
        prefs.locale = static_cast<Language>(languages.currentIndex());
        prefs.interval = pollInterval.currentData().toInt();
        for (int i = 0; i < EventCount; ++i) prefs.events[i] = events[i]->isChecked();
        for (int i = 0; i < SoundCount; ++i) prefs.sounds[i] = choices[i]->currentData().toString();
        for (int t = 0; t < TableCount; ++t) {
            prefs.visible[t] = 0;
            for (int i = 0; i < fields[t]->count(); ++i)
                if (fields[t]->item(i)->checkState() == Qt::Checked) prefs.visible[t] |= 1 << i;
        }
        prefs.sound = sound.isChecked();
        prefs.startInTray = inTray.isChecked();
        prefs.hideHosts = hideHosts.isChecked();
        prefs.hideIgnored = hideIgnored.isChecked();
        prefs.ignored.clear();
        for (int i = 0; i < ignored.count(); ++i) prefs.ignored << ignored.item(i)->text();
        prefs.thresholds.clear();
        for (int i = 0; i < servers.topLevelItemCount(); ++i) {
            auto *item = servers.topLevelItem(i);
            if (item->checkState(0) == Qt::Checked)
                prefs.thresholds.insert(item->text(0), static_cast<QSpinBox *>(servers.itemWidget(item, 2))->value());
        }
    }
};
