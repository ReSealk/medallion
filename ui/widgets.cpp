#include "widgets.hpp"
#include <QSvgRenderer>
#include <QtDBus>
#ifdef HAS_KDE
#include <KGlobalAccel>
#endif

QIcon icon(const QString &name, const QString &color) {
    static const QHash<QString, QString> paths = {
        {"camera",
         "M4 6h4l2-3h4l2 3h4q2 0 2 2v10q0 2-2 2H4q-2 0-2-2V8q0-2 2-2ZM16 13a4 4 0 1 1-8 0 4 4 0 1 1 8 0"},
        {"settings", "M10 3h4l.6 2.3 2 .9 2.1-1.1 2.5 3.4-1.7 1.9.1 2.9 1.8 1.9-2.3 3.6-2.5-.9-2.1 1.1-.5 "
                     "2h-4l-.6-2-2.1-1.1-2.3.9-2.3-3.6 1.7-1.9v-2.9L2.8 8.5l2.4-3.4 2.2 1.1 2-.9ZM15.2 "
                     "12a3.2 3.2 0 1 1-6.4 0 3.2 3.2 0 1 1 6.4 0"},
        {"folder", "M3 19V5q0-1 1-1h5l2 3h9q1 0 1 1v11q0 1-1 1H4q-1 0-1-1ZM3 10h18"},
        {"plus", "M12 5v14M5 12h14"},
        {"close", "M6 6l12 12M6 18 18 6"},
        {"open", "M4 14v5q0 1 1 1h14q1 0 1-1v-5M12 15V3m-5 5 5-5 5 5"},
        {"clip", "M4 6h16q1 0 1 1v12q0 1-1 1H4q-1 0-1-1V7q0-1 1-1ZM3 10h18M6 6l2 4m4-4 2 4m4-4 2 4M3 6l17-3"},
        {"record", "M20.5 12a8.5 8.5 0 1 1-17 0 8.5 8.5 0 1 1 17 0M15 12a3 3 0 1 1-6 0 3 3 0 1 1 6 0"},
        {"buffer", "M4 11a8 8 0 1 1 2.5 7M3 6v6h6M12 7v5l3 2"},
        {"stop", "M6 5h12q1 0 1 1v12q0 1-1 1H6q-1 0-1-1V6q0-1 1-1Z"},
        {"save", "M4 15v4q0 1 1 1h14q1 0 1-1v-4M12 3v12m-5-5 5 5 5-5"},
        {"copy", "M9 8h11v13H9zM15 5V3H4v13h2"},
        {"play", "M7 4.5 19 12 7 19.5Z"},
        {"pause", "M8 5h2v14H8zM14 5h2v14h-2z"},
        {"left", "M6 5v14M18 5l-10 7 10 7Z"},
        {"right", "M18 5v14M6 5l10 7-10 7Z"},
        {"in", "M11 4H6v16h5M9 12h11m-4-4 4 4-4 4"},
        {"out", "M13 4h5v16h-5M15 12H4m4-4-4 4 4 4"},
        {"reset", "M4 10a8 8 0 1 1 1 7M3 4v7h7"},
        {"volume", "M3 9h4l5-4v14l-5-4H3ZM16 9q3 3 0 6M19 5q6 7 0 14"},
        {"mute", "M3 9h4l5-4v14l-5-4H3ZM16 10l5 5m0-5-5 5"},
        {"star", "m12 3 2.8 5.8 6.3.9-4.6 4.5 1.1 6.2-5.6-3-5.6 3 1.1-6.2-4.6-4.5 6.3-.9Z"},
        {"trash", "M3 6h18M9 6V3h6v3M6 6l1 15h10l1-15M10 10v7m4-7v7"},
        {"monitor", "M3 4h18v13H3zM8 21h8m-4-4v4"},
        {"more", "M5 11a1 1 0 1 1 0 2 1 1 0 1 1 0-2M12 11a1 1 0 1 1 0 2 1 1 0 1 1 0-2M19 11a1 1 0 1 1 0 2 1 "
                 "1 0 1 1 0-2"},
        {"find", "M17 10.5a6.5 6.5 0 1 1-13 0 6.5 6.5 0 1 1 13 0M16 16l5 5"}};
    bool fill = name == "play" || name == "pause" || name == "stop";
    QString svg =
        QString("<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'><path stroke='%1' fill='%2' "
                "stroke-linecap='round' stroke-linejoin='round' stroke-width='1.8' d='%3'/></svg>")
            .arg(color, fill ? color : "none", paths.value(name));
    QSvgRenderer render(svg.toUtf8());
    QPixmap pix(64, 64);
    pix.fill(Qt::transparent);
    QPainter painter(&pix);
    render.render(&painter);
    painter.end();
    return QIcon(pix);
}

QPushButton *button(QString text, QString style, QString glyph, QString tip, Action click) {
    auto b = new QPushButton(text);
    b->setObjectName(style);
    b->setCursor(Qt::PointingHandCursor);
    b->setFocusPolicy(Qt::NoFocus);
    if (!glyph.isEmpty())
        b->setIcon(icon(glyph, style == "accent" ? "#261712" : style == "discord" ? "#ffffff" : "#d0d1dc"));
    b->setIconSize({18, 18});
    b->setToolTip(tip);
    b->setAutoDefault(false);
    if (style == "icon")
        b->setFixedSize(34, 34);
    if (click)
        QObject::connect(b, &QPushButton::clicked, b, std::move(click));
    return b;
}
QLabel *label(QString text, QString style) {
    auto l = new QLabel;
    l->setObjectName(style);
    l->setTextFormat(Qt::PlainText);
    l->setText(text);
    return l;
}
QFrame *panel(const QString &style) {
    auto w = new QFrame;
    w->setObjectName(style);
    return w;
}
QHBoxLayout *row(int spacing) {
    auto l = new QHBoxLayout;
    l->setContentsMargins(0, 0, 0, 0);
    l->setSpacing(spacing);
    return l;
}
void restyle(QWidget *w, const QString &style) {
    w->setObjectName(style);
    w->style()->unpolish(w);
    w->style()->polish(w);
    w->update();
}
QString sizeText(qint64 bytes) {
    return QString::number(bytes / 1e6, 'f', 1) + " МБ";
}
QString clockText(qint64 ms, bool precise) {
    ms = qMax(0LL, ms);
    auto pair = [](qint64 n) { return QString::number(n).rightJustified(2, '0'); };
    return (ms >= 3600000 ? pair(ms / 3600000) + ":" : "") + pair(ms / 60000 % 60) + ":" +
           pair(ms / 1000 % 60) + (precise ? "." + pair(ms / 10 % 100) : "");
}
QMimeData *fileMime(const QString &file) {
    auto data = new QMimeData;
    QUrl url = QUrl::fromLocalFile(QFileInfo(file).absoluteFilePath());
    data->setUrls({url});
    data->setData("x-special/gnome-copied-files", "copy\n" + url.toEncoded());
    data->setData("application/x-kde-cutselection", "0");
    return data;
}
void showFile(const QString &file) {
    auto bus = QDBusConnection::sessionBus();
    if (bus.interface() && bus.interface()->isServiceRegistered("org.freedesktop.FileManager1")) {
        auto msg =
            QDBusMessage::createMethodCall("org.freedesktop.FileManager1", "/org/freedesktop/FileManager1",
                                           "org.freedesktop.FileManager1", "ShowItems");
        msg << QStringList{QUrl::fromLocalFile(file).toString(QUrl::FullyEncoded)} << QString();
        bus.asyncCall(msg);
    } else
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(file).absolutePath()));
}
QString runtimeDir() {
    return QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
}
bool globalAvailable() {
#ifdef HAS_KDE
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE", Qt::CaseInsensitive)) {
        auto bus = QDBusConnection::sessionBus();
        return bus.interface() && bus.interface()->isServiceRegistered("org.kde.kglobalaccel");
    }
#endif
    return false;
}
bool keyAvailable(const QKeySequence &key) {
#ifdef HAS_KDE
    if (!key.isEmpty() && globalAvailable())
        return KGlobalAccel::isGlobalShortcutAvailable(key, "medallion");
#endif
    return true;
}

static QString loginFile() {
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) +
           "/autostart/medallion.desktop";
}
static bool setLogin(bool enabled) {
    if (!enabled)
        return !QFile::exists(loginFile()) || QFile::remove(loginFile());
    if (!QDir().mkpath(QFileInfo(loginFile()).absolutePath()))
        return false;
    QSaveFile file(loginFile());
    if (!file.open(QIODevice::WriteOnly))
        return false;
    QString exe = QCoreApplication::applicationFilePath();
    exe.replace("\\", "\\\\\\\\")
        .replace("\"", "\\\\\"")
        .replace("%", "%%")
        .replace("$", "\\\\$")
        .replace("`", "\\\\`");
    file.write("[Desktop "
               "Entry]\nType=Application\nName=Medallion\nIcon=medallion\nTerminal=false\nStartupNotify="
               "false\nExec=\"" +
               exe.toUtf8() + "\" --background\n");
    return file.commit();
}
static QString primaryMonitor() {
    // On KDE/Wayland the first screen in Qt's enumeration can be a secondary output.
    if (qEnvironmentVariable("XDG_CURRENT_DESKTOP").contains("KDE", Qt::CaseInsensitive)) {
        QProcess query;
        query.start("kscreen-doctor", {"-j"});
        if (query.waitForFinished(1500)) {
            auto outputs =
                QJsonDocument::fromJson(query.readAllStandardOutput()).object()["outputs"].toArray();
            for (const auto output : outputs) {
                auto obj = output.toObject();
                if (obj["enabled"].toBool() && obj["priority"].toInt() == 1 &&
                    !obj["name"].toString().isEmpty())
                    return obj["name"].toString();
            }
        }
    }
    return QGuiApplication::primaryScreen()->name();
}
Settings::Settings() {
    QSettings s;
    auto movies = QStandardPaths::writableLocation(QStandardPaths::MoviesLocation);
    if (movies.isEmpty() || QDir(movies) == QDir::home())
        movies = QDir::homePath() + "/Videos";
    folder = s.value("folder", QDir(movies).filePath("Medallion")).toString();
    monitor = s.contains("monitor") ? s.value("monitor").toString() : primaryMonitor();
    size = s.value("size", "1920x1080").toString();
    saveKey = s.value("saveKey", "F7").toString();
    shotKey = s.value("shotKey", "F8").toString();
    recordKey = s.value("recordKey", "F9").toString();
    seconds = s.value("seconds", 30).toInt();
    mbps = s.value("mbps", 8).toInt();
    fps = s.value("fps", 30).toInt();
    limit = qBound(1, s.value("limit", 19).toInt(), 19);
    desktop = s.value("desktop", true).toBool();
    mic = s.value("mic", false).toBool();
    cursor = s.value("cursor", true).toBool();
    notify = s.value("notify", true).toBool();
    automatic = s.value("automatic", QFile::exists(loginFile())).toBool();
}
QJsonObject Settings::capture() const {
    return {{"folder", folder}, {"runtime", runtimeDir()}, {"monitor", monitor},
            {"size", size},     {"seconds", seconds},      {"fps", fps},
            {"mbps", mbps},     {"desktop", desktop},      {"mic", mic},
            {"cursor", cursor}};
}
void Settings::write() const {
    QSettings s;
    auto values = capture().toVariantMap();
    values.remove("runtime");
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        s.setValue(it.key(), it.value());
    s.setValue("saveKey", saveKey);
    s.setValue("shotKey", shotKey);
    s.setValue("automatic", automatic);
    s.setValue("recordKey", recordKey);
    s.setValue("limit", limit);
    s.setValue("notify", notify);
    s.sync();
}

bool Settings::edit(QWidget *parent) {
    QDialog dialog(parent);
    dialog.setWindowTitle("Настройки Medallion");
    dialog.setMinimumWidth(558);
    auto outer = new QVBoxLayout(&dialog);
    outer->setContentsMargins(24, 19, 24, 20);
    outer->setSpacing(13);
    outer->addWidget(label("Настройки", "title"));
    auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto contents = new QWidget;
    contents->setObjectName("window");
    scroll->setWidget(contents);
    outer->addWidget(scroll, 1);
    auto form = new QGridLayout(contents);
    form->setContentsMargins(1, 2, 9, 6);
    form->setVerticalSpacing(10);
    form->setHorizontalSpacing(12);
    form->setColumnStretch(1, 1);
    form->setColumnStretch(2, 1);
    form->addWidget(label("ЗАПИСЬ", "section"), 0, 0, 1, 3);
    auto source = new QComboBox;
    auto primary = primaryMonitor();
    for (auto screen : QGuiApplication::screens()) {
        auto dim = screen->size() * screen->devicePixelRatio();
        source->addItem(QString("%1  ·  %2 × %3%4")
                            .arg(screen->name())
                            .arg(dim.width())
                            .arg(dim.height())
                            .arg(screen->name() == primary ? "  ·  основной" : ""),
                        screen->name());
    }
    if (QGuiApplication::platformName().startsWith("wayland"))
        source->addItem("Выбрать через портал Wayland", "portal");
    if (source->findData(monitor) >= 0)
        source->setCurrentIndex(source->findData(monitor));
    form->addWidget(label("Монитор", "primary"), 1, 0);
    form->addWidget(source, 1, 1, 1, 2);
    auto res = new QComboBox;
    res->addItem("Исходное", "0x0");
    res->addItem("До 720p", "1280x720");
    res->addItem("До 1080p", "1920x1080");
    res->addItem("До 1440p", "2560x1440");
    res->setCurrentIndex(res->findData(size));
    auto rate = new QComboBox;
    for (int r : {24, 30, 60, 90, 120})
        rate->addItem(QString::number(r) + " FPS", r);
    rate->setCurrentIndex(rate->findData(fps));
    form->addWidget(label("Видео", "primary"), 2, 0);
    form->addWidget(res, 2, 1);
    form->addWidget(rate, 2, 2);
    auto number = [](int n, int low, int high, QString suffix) {
        auto b = new QSpinBox;
        b->setRange(low, high);
        b->setValue(n);
        b->setSuffix(suffix);
        b->setKeyboardTracking(false);
        return b;
    };
    auto length = number(seconds, 2, 600, " с");
    auto quality = number(mbps, 2, 50, " Мбит/с");
    length->setToolTip("От 2 секунд до 10 минут");
    quality->setToolTip("Битрейт H.264: от 2 до 50 Мбит/с");
    form->addWidget(label("Реплей и битрейт", "primary"), 3, 0);
    form->addWidget(length, 3, 1);
    form->addWidget(quality, 3, 2);
    auto ram = label("", "small");
    form->addWidget(ram, 4, 1, 1, 2);
    auto check = [](QString text, bool on) {
        auto b = new QCheckBox(text);
        b->setChecked(on);
        return b;
    };
    auto audio = check("Звук системы", desktop), voice = check("Микрофон", mic),
         pointer = check("Курсор", cursor), messages = check("Уведомления", notify);
    auto estimate = [=] {
        ram->setText(
            QString("Видео в ОЗУ ≈ %1 МБ  ·  H.264 на GPU")
                .arg(qCeil(length->value() *
                           (quality->value() + (audio->isChecked() || voice->isChecked() ? 0.16 : 0.)) /
                           8.)));
    };
    estimate();
    for (auto box : {length, quality})
        QObject::connect(box, &QSpinBox::valueChanged, &dialog, estimate);
    for (auto box : {audio, voice})
        QObject::connect(box, &QCheckBox::toggled, &dialog, estimate);
    form->addWidget(label("Звук", "primary"), 5, 0);
    form->addWidget(audio, 5, 1);
    form->addWidget(voice, 5, 2);
    form->addWidget(label("Дополнительно", "primary"), 6, 0);
    form->addWidget(pointer, 6, 1);
    form->addWidget(messages, 6, 2);
    form->addWidget(panel("line"), 7, 0, 1, 3);
    form->addWidget(label("ГОРЯЧИЕ КЛАВИШИ", "section"), 8, 0, 1, 3);
    auto key = [](QString text) {
        auto k = new QKeySequenceEdit(QKeySequence(text));
        k->setMaximumSequenceLength(1);
        k->setClearButtonEnabled(true);
        return k;
    };
    auto clip = key(saveKey), shot = key(shotKey), record = key(recordKey);
    form->addWidget(label("Сохранить клип", "primary"), 9, 0);
    form->addWidget(clip, 9, 1, 1, 2);
    form->addWidget(label("Скриншот", "primary"), 10, 0);
    form->addWidget(shot, 10, 1, 1, 2);
    form->addWidget(label("Начать / закончить запись", "primary"), 11, 0);
    form->addWidget(record, 11, 1, 1, 2);
    auto hint = label(
        globalAvailable()
            ? "Нажмите поле и введите сочетание. Действует в играх при включённом буфере."
            : "Вне KDE: команды medallion --save, --screenshot и --record доступны для привязки в системе.",
        "small");
    hint->setWordWrap(true);
    form->addWidget(hint, 12, 0, 1, 3);
    form->addWidget(panel("line"), 13, 0, 1, 3);
    form->addWidget(label("ФАЙЛЫ И DISCORD", "section"), 14, 0, 1, 3);
    auto path = new QLineEdit(folder);
    path->setCursorPosition(0);
    auto choose = button("", "icon", "folder", "Выбрать папку", [&] {
        auto selected = QFileDialog::getExistingDirectory(&dialog, "Папка клипов", path->text());
        if (!selected.isEmpty())
            path->setText(selected);
    });
    auto folderRow = row(4);
    folderRow->addWidget(path, 1);
    folderRow->addWidget(choose);
    form->addWidget(label("Папка клипов", "primary"), 15, 0);
    form->addLayout(folderRow, 15, 1, 1, 2);
    auto budget = number(limit, 1, 19, " МБ");
    form->addWidget(label("Лимит Discord", "primary"), 16, 0);
    form->addWidget(budget, 16, 1);
    form->addWidget(label("Максимум 19 МБ", "small"), 16, 2);
    form->addWidget(panel("line"), 17, 0, 1, 3);
    auto login = check("Запускать в трее при входе в систему", QFile::exists(loginFile()));
    auto start = check("Включать буфер при старте Medallion", automatic);
    form->addWidget(login, 18, 0, 1, 3);
    form->addWidget(start, 19, 0, 1, 3);
    form->setRowStretch(20, 1);
    auto error = label("", "alert");
    error->setWordWrap(true);
    error->hide();
    outer->addWidget(error);
    auto actions = row();
    actions->addStretch();
    actions->addWidget(button("Отмена", "ghost", {}, {}, [&] { dialog.reject(); }));
    actions->addWidget(button("Сохранить", "accent", {}, {}, [&] {
        auto fail = [&](QString s) {
            error->setText(s);
            error->show();
        };
        auto a = clip->keySequence(), b = record->keySequence(), c = shot->keySequence();
        if ((!a.isEmpty() && (a == b || a == c)) || (!c.isEmpty() && c == b))
            return fail("Выберите разные сочетания клавиш.");
        for (auto k : {a, b, c}) {
            if (k.isEmpty())
                continue;
            auto first = k[0];
            if (first.keyboardModifiers() == Qt::NoModifier &&
                !(first.key() >= Qt::Key_F1 && first.key() <= Qt::Key_F35))
                return fail("Используйте F1–F35 или сочетание с модификатором.");
            if (k != QKeySequence(saveKey) && k != QKeySequence(recordKey) && k != QKeySequence(shotKey) &&
                !keyAvailable(k))
                return fail(k.toString() + " уже используется в KDE.");
        }
        auto dir = QDir::cleanPath(path->text().trimmed());
        if (!QDir::isAbsolutePath(dir) || !QDir().mkpath(dir) || !QFileInfo(dir).isWritable())
            return fail("Папка недоступна для записи. Укажите полный путь.");
        if (!setLogin(login->isChecked()))
            return fail("Не удалось обновить автозапуск.");
        automatic = start->isChecked();
        folder = dir;
        monitor = source->currentData().toString();
        size = res->currentData().toString();
        fps = rate->currentData().toInt();
        seconds = length->value();
        mbps = quality->value();
        desktop = audio->isChecked();
        mic = voice->isChecked();
        cursor = pointer->isChecked();
        notify = messages->isChecked();
        limit = budget->value();
        saveKey = a.toString();
        shotKey = c.toString();
        recordKey = b.toString();
        write();
        dialog.accept();
    }));
    outer->addLayout(actions);
    dialog.resize(610, qMin(852, parent->screen()->availableGeometry().height() - 70));
    return dialog.exec() == QDialog::Accepted;
}

void Cover::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.translate(155, 83);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#353540"));
    for (int x = -11; x <= 11; ++x)
        for (int y = -5; y <= 5; ++y)
            if (x * x * 0.24 + y * y < 34)
                p.drawEllipse(QPoint(x * 13, y * 13), 1, 1);
    for (int i : {-1, 1, 0}) {
        p.save();
        p.translate(i * 32, i ? -4 : 5);
        p.rotate(i * 13);
        QLinearGradient g(-40, -50, 40, 50);
        g.setColorAt(0, i ? "#35333f" : "#804632");
        g.setColorAt(1, i ? "#21222b" : "#3d2725");
        p.setBrush(g);
        p.setPen(QPen(QColor(i ? "#524955" : "#f99162"), 1.6));
        p.drawRoundedRect(QRectF(-67, -44, 134, 88), 12, 12);
        if (!i) {
            p.setBrush(QColor("#ff9b68"));
            p.setPen(Qt::NoPen);
            for (int s : {-1, 1})
                for (int k = -3; k <= 3; ++k)
                    p.drawRoundedRect(QRect(k * 17 - 4, s * 35 - 2, 8, 4), 1, 1);
            p.drawEllipse(QPoint(0, 0), 22, 22);
            p.setBrush(QColor("#42261f"));
            p.drawPolygon(QPolygon({{-5, -10}, {11, 0}, {-5, 10}}));
        }
        p.restore();
    }
    p.setPen(QPen(QColor("#ffb574"), 2, Qt::SolidLine, Qt::RoundCap));
    for (auto point : {QPoint(-113, 35), QPoint(111, -46)}) {
        p.drawLine(point - QPoint(5, 0), point + QPoint(5, 0));
        p.drawLine(point - QPoint(0, 5), point + QPoint(0, 5));
    }
}

void ClipDelegate::paint(QPainter *p, const QStyleOptionViewItem &o, const QModelIndex &idx) const {
    p->save();
    p->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    bool selected = o.state & QStyle::State_Selected, over = o.state & QStyle::State_MouseOver;
    auto r = o.rect.adjusted(2, 3, -3, -3);
    p->setPen(selected ? QPen(QColor("#81523e")) : QPen(Qt::NoPen));
    p->setBrush(QColor(selected ? "#362721" : over ? "#24252e" : "#1d1e26"));
    p->drawRoundedRect(r, 10, 10);
    QRect shot(r.x() + 10, r.y() + 11, 100, 56);
    QPainterPath shape;
    shape.addRoundedRect(shot, 6, 6);
    p->save();
    p->setClipPath(shape);
    p->fillRect(shot, QColor("#101115"));
    auto pix = idx.data(Poster).value<QPixmap>();
    if (!pix.isNull())
        p->drawPixmap(shot, pix);
    else
        icon("clip", "#626574").paint(p, shot.center().x() - 11, shot.center().y() - 11, 22, 22);
    p->restore();
    auto meta = idx.data(Meta).toJsonObject();
    auto font = o.font;
    font.setPixelSize(11);
    font.setWeight(QFont::DemiBold);
    p->setFont(font);
    if (!meta.isEmpty()) {
        auto t = clockText(qRound64(meta["duration"].toDouble() * 1000), false);
        auto w = p->fontMetrics().horizontalAdvance(t) + 9;
        QRect badge(shot.right() - w - 3, shot.bottom() - 19, w, 17);
        p->setBrush(QColor(5, 6, 10, 206));
        p->setPen(Qt::NoPen);
        p->drawRoundedRect(badge, 4, 4);
        p->setPen(Qt::white);
        p->drawText(badge, Qt::AlignCenter, t);
    }
    int x = shot.right() + 12, w = r.right() - x - 9;
    bool star = idx.data(Favorite).toBool();
    if (star)
        icon("star", "#ffb371").paint(p, r.right() - 23, r.top() + 15, 15, 15);
    p->setPen(QColor(selected ? "#ffb694" : "#efeff6"));
    font.setPixelSize(13);
    p->setFont(font);
    p->drawText(x, r.top() + 12, w, 20, Qt::AlignVCenter,
                p->fontMetrics().elidedText(idx.data().toString(), Qt::ElideMiddle, w - (star ? 19 : 0)));
    font.setPixelSize(12);
    font.setWeight(QFont::Normal);
    p->setFont(font);
    p->setPen(QColor("#a4a5b5"));
    auto file = idx.data(File).toString();
    QFileInfo info(file);
    p->drawText(x, r.top() + 33, w, 16, Qt::AlignVCenter, info.lastModified().toString("dd.MM.yy   HH:mm"));
    auto desc = idx.data(Failed).toBool() ? QString("Ошибка чтения") : sizeText(info.size());
    if (!meta.isEmpty())
        desc += QString("  ·  %1p").arg(meta["height"].toInt());
    p->drawText(x, r.top() + 49, w, 17, Qt::AlignVCenter, desc);
    p->restore();
}

Timeline::Timeline() {
    setFixedHeight(88);
    setMouseTracking(true);
    setCursor(Qt::PointingHandCursor);
    setToolTip("Перетащите оранжевые метки для обрезки. Нажмите на ленту для перемотки.");
}
double Timeline::px(qint64 v) const {
    return 12. + (width() - 24) * double(v) / qMax<qint64>(duration, 1);
}
void Timeline::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    int n = qMax(2, (width() - 44) / 90);
    auto font = p.font();
    font.setPixelSize(11);
    p.setFont(font);
    p.setPen(QColor("#9495a6"));
    for (int i = 0; i <= n; i++) {
        qint64 time = duration * i / n;
        int x = qRound(px(time));
        QString stamp = clockText(time, false);
        int w = p.fontMetrics().horizontalAdvance(stamp);
        p.drawText(qBound(0, x - w / 2, width() - w), 13, stamp);
        for (int j = 1; i < n + 1 && j < 5; j++)
            if (i < n) {
                int k = qRound(px(duration * (5 * i + j) / (n * 5)));
                p.drawLine(k, 18, k, 20);
            }
    }
    auto l = px(in), r = px(out), head = px(pos);
    QRectF frames(12, 25, width() - 24, 56);
    p.fillRect(frames, QColor("#302d34"));
    if (!strip.isNull())
        p.drawPixmap(frames, strip, strip.rect());
    p.fillRect(QRectF(12, 25, l - 12, 56), QColor(9, 10, 14, 184));
    p.fillRect(QRectF(r, 25, width() - 12 - r, 56), QColor(9, 10, 14, 184));
    QColor orange("#ff9466");
    p.setPen(QPen(orange, 2));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(l, 25, r - l, 56));
    for (auto x : {l - 6, r + 6}) {
        p.setPen(Qt::NoPen);
        p.setBrush(orange);
        p.drawRoundedRect(QRectF(x - 6, 24, 12, 58), 4, 4);
        p.setPen(QPen(QColor("#302025"), 2, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(QPointF(x, 46), QPointF(x, 60));
    }
    p.setPen(QPen(QColor(0, 0, 0, 110), 4));
    p.drawLine(QPointF(head, 22), QPointF(head, 84));
    p.setPen(QPen(Qt::white, 2));
    p.drawLine(QPointF(head, 22), QPointF(head, 84));
    p.setBrush(Qt::white);
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygonF({{head - 5, 17}, {head + 5, 17}, {head + 5, 23}, {head, 28}, {head - 5, 23}}));
}
void Timeline::mark(bool left, qint64 ms) {
    auto distance = qMin<qint64>(duration, 100);
    if (left)
        in = qBound<qint64>(0, ms, out - distance);
    else
        out = qBound<qint64>(in + distance, ms, duration);
    if (changed)
        changed();
    update();
}
void Timeline::moveTo(double x) {
    qint64 t = qRound64(qBound(0., (x - 12.) / (width() - 24.), 1.) * duration);
    if (drag != Head) {
        mark(drag == Left, t);
        t = drag == Left ? in : out;
    }
    if (seek)
        seek(t);
}
void Timeline::mousePressEvent(QMouseEvent *e) {
    if (e->button() != Qt::LeftButton)
        return;
    auto x = e->position().x();
    drag = qAbs(x - px(in) + 6) < 8 ? Left : qAbs(x - px(out) - 6) < 8 ? Right : Head;
    if (drag == Head)
        moveTo(x);
}
void Timeline::mouseMoveEvent(QMouseEvent *e) {
    auto x = e->position().x();
    if (drag != None)
        moveTo(x + (drag == Left ? 6 : drag == Right ? -6 : 0));
    else
        setCursor(qAbs(x - px(in) + 6) < 8 || qAbs(x - px(out) - 6) < 8 ? Qt::SizeHorCursor
                                                                        : Qt::PointingHandCursor);
}
void Timeline::mouseReleaseEvent(QMouseEvent *) {
    drag = None;
}
