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

namespace Autostart {
inline QString path() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)
        + "/autostart/nox-alarm.desktop";
}

inline QByteArray entry() {
    auto program = QCoreApplication::applicationFilePath();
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
}

class SettingsDialog : public QDialog {
    std::array<QCheckBox *, EventCount> events;
    std::array<QListWidget *, TableCount> fields;
    std::array<QComboBox *, SoundCount> choices;
    QComboBox languages, pollInterval;
    const bool wasEnabled = Autostart::enabled();
    QCheckBox autostart{ui("Start Nox Alarm at login", "Автозапуск", "로그인 시 Nox Alarm 시작")};
    QCheckBox inTray{ui("Start in the tray", "Запускать в трей", "트레이에서 시작")};
    QCheckBox sound{ui("Play sounds for Plasma notifications", "Звук при уведомлении Plasma", "Plasma 알림 소리 재생")};
    QCheckBox hideHosts{ui("Hide the Hosts tab", "Скрывать вкладку «Хосты»", "호스트 탭 숨기기")};
    QCheckBox hideIgnored{ui("Also hide these players in lists", "Также скрывать этих игроков в списках", "목록에서도 이 플레이어 숨기기")};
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
    SettingsDialog(QWidget *parent, const Preferences &prefs, const Snapshot &snapshot,
                   std::function<void(QString)> preview)
        : QDialog(parent) {
        setWindowTitle(ui("Nox Alarm Settings", "Настройки Nox Alarm", "Nox Alarm 설정"));
        resize(740, 490);
        auto *layout = new QVBoxLayout(this);
        auto *tabs = new QTabWidget(this);
        layout->addWidget(tabs);
        auto page = [tabs](const QString &title) {
            auto *widget = new QWidget;
            tabs->addTab(widget, title);
            return new QVBoxLayout(widget);
        };
        auto *general = page(ui("Events and display", "События и вид", "이벤트 및 표시"));
        auto *languageRow = new QHBoxLayout;
        languageRow->addWidget(new QLabel(ui("Language", "Язык", "언어")));
        languages.setObjectName("language");
        languages.addItems({"English", "Русский", "한국어"});
        languages.setCurrentIndex(prefs.locale);
        languageRow->addWidget(&languages);
        languageRow->addStretch();
        general->addLayout(languageRow);
        auto *pollRow = new QHBoxLayout;
        pollRow->addWidget(new QLabel(ui("Check interval", "Интервал проверки", "확인 간격")));
        pollInterval.setObjectName("pollInterval");
        pollInterval.addItem(ui("30 seconds", "30 секунд", "30초"), 30);
        pollInterval.addItem(ui("60 seconds", "60 секунд", "60초"), 60);
        pollInterval.setCurrentIndex(prefs.interval == 30 ? 0 : 1);
        pollRow->addWidget(&pollInterval);
        pollRow->addStretch();
        general->addLayout(pollRow);
        general->addWidget(new QLabel(ui("<b>Plasma notifications</b>", "<b>Уведомления Plasma</b>", "<b>Plasma 알림</b>")));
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

        auto *limits = page(ui("Player counts", "Численность", "플레이어 수"));
        auto *help = new QLabel(ui("Select servers to be notified when the count rises from X or fewer to more than X. "
                                "Hosts are excluded, ignored players are counted. Other events are not filtered.",
                                "Отметьте серверы для уведомлений при переходе от X или меньше "
                                "к более чем X игрокам. Хост не считается, игнорируемые учитываются. "
                                "Выбор не ограничивает другие события.",
                                "인원이 X명 이하에서 X명 초과로 늘어날 때 알림을 받을 서버를 선택하세요. "
                                "호스트는 제외하고 무시한 플레이어는 포함합니다. 다른 이벤트에는 영향을 주지 않습니다."));
        help->setWordWrap(true);
        limits->addWidget(help);
        servers.setRootIsDecorated(false);
        servers.setHeaderLabels({ui("Server", "Сервер", "서버"), ui("Now", "Сейчас", "현재"), ui("Over X", "Больше X", "X명 초과")});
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
                ? QString::number(snapshot.counts.value(key)) : ui("Offline", "Не в сети", "오프라인");
            auto *item = new QTreeWidgetItem(&servers, {channel, count});
            item->setCheckState(0, prefs.thresholds.contains(channel) ? Qt::Checked : Qt::Unchecked);
            auto *spin = new QSpinBox;
            spin->setRange(0, 9999);
            spin->setValue(prefs.thresholds.value(channel, 0).toInt());
            servers.setItemWidget(item, 2, spin);
        }
        if (channels.isEmpty()) limits->addWidget(new QLabel(ui("No games available. Refresh the list.",
            "Пока нет доступных игр. Обновите список.", "게임이 없습니다. 목록을 새로 고치세요.")));

        auto *block = page(ui("Ignore", "Игнор", "무시 목록"));
        block->addWidget(new QLabel(ui("Mute notifications for these players (case-insensitive):",
            "Не уведомлять об этих игроках (регистр не важен):", "다음 플레이어의 알림 끄기 (대소문자 구분 없음):")));
        auto *row = new QHBoxLayout;
        name.setPlaceholderText(ui("Player name", "Имя игрока", "플레이어 이름"));
        row->addWidget(&name);
        auto *add = new QPushButton(ui("Add", "Добавить", "추가"));
        auto *remove = new QPushButton(ui("Remove", "Удалить", "삭제"));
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

        auto *display = page(ui("Columns", "Столбцы", "열"));
        display->addWidget(new QLabel(ui("Keep at least one column visible in each table.",
            "Оставьте хотя бы один столбец в каждой таблице.", "각 표에서 열을 하나 이상 선택하세요.")));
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

        auto *sounds = page(ui("Sounds", "Звуки", "소리"));
        auto *hint = new QLabel(ui("The main sound switch is on the first tab. Preview works even when notifications are off. "
                                "For both, unmute Notification Sounds in Plasma audio settings.",
                                "Общий переключатель звука — на вкладке «События и вид». "
                                "Прослушивание работает и при выключенных уведомлениях. "
                                "Для обоих режимов включите «Звуки уведомлений» в настройках звука Plasma.",
                                "첫 번째 탭에서 알림 소리를 켤 수 있습니다. 알림이 꺼져 있어도 미리 듣기가 가능합니다. "
                                "두 경우 모두 Plasma 오디오 설정에서 알림 소리의 음소거를 해제하세요."));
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
            choice->addItem(ui("System default", "Системный", "시스템 기본값"), "system");
            choice->addItem(ui("Silent", "Без звука", "무음"), QString(""));
            const auto &value = prefs.sounds[i];
            if (value.isEmpty()) choice->setCurrentIndex(1);
            else if (value != "system") selectFile(choice, value);
            rows->addWidget(choice, i, 1);
            auto *browse = new QPushButton(ui("File…", "Файл…", "파일…"));
            auto *play = new QPushButton(ui("Preview", "Прослушать", "미리 듣기"));
            play->setObjectName(QString("preview-") + keys[i]);
            rows->addWidget(browse, i, 2);
            rows->addWidget(play, i, 3);
            connect(browse, &QPushButton::clicked, this, [this, choice] {
                const auto path = QFileDialog::getOpenFileName(this, ui("Choose a sound", "Выберите звук", "소리 선택"), {},
                    ui("Audio", "Аудио", "오디오") + " (*.wav *.ogg *.oga *.flac *.mp3);;" +
                    ui("All files", "Все файлы", "모든 파일") + " (*)");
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
        buttons->button(QDialogButtonBox::Save)->setText(ui("Save", "Сохранить", "저장"));
        buttons->button(QDialogButtonBox::Cancel)->setText(ui("Cancel", "Отмена", "취소"));
        layout->addWidget(buttons);
        for (auto *button : findChildren<QPushButton *>()) button->setAutoDefault(false);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (autostart.isChecked() != wasEnabled && !Autostart::setEnabled(autostart.isChecked())) {
                QMessageBox::warning(this, "Nox Alarm",
                    ui("Could not change autostart. Check permissions or an existing entry:",
                       "Не удалось изменить автозапуск. Проверьте права или существующую запись:",
                       "자동 시작 설정을 변경할 수 없습니다. 권한이나 기존 항목을 확인하세요:") +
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
