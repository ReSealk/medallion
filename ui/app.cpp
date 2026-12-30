#include "editor.hpp"
#include <QLocalServer>
#include <QLocalSocket>
#include <QtDBus>
#include <sys/prctl.h>
#include <csignal>
#ifdef HAS_KDE
#include <KGlobalAccel>
#endif

namespace {
const QStringList extensions = {"mp4", "mkv", "mov", "webm", "avi", "m4v", "ts", "flv", "m2ts"};
QString movieFilter() {
    return "Видео (*." + extensions.join(" *.") + ")";
}
QString cacheDir() {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/posters/";
}
QString cacheKey(const QString &file) {
    QFileInfo info(file);
    auto data = file.toUtf8() + ':' + QByteArray::number(info.size()) + ':' +
                QByteArray::number(info.lastModified().toMSecsSinceEpoch());
    return cacheDir() + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}
QString timeStamp() {
    return QDateTime::currentDateTime().toString("yyyy-MM-dd_HH-mm-ss-zzz");
}
void worker(QProcess &proc, QStringList args) {
    proc.setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
    proc.start(QCoreApplication::applicationFilePath(), args);
}
QByteArray compact(QJsonObject data) {
    return QJsonDocument(data).toJson(QJsonDocument::Compact);
}

class Window : public QWidget {
    Settings settings;
    QSystemTrayIcon tray;
    QMenu trayMenu;
    QAction *trayClip, *trayShot, *trayRecord, *trayPower;
    QList<QAction *> keys;
    QLabel *stateText, *detail, *count, *emptyList, *emptyTitle, *instructions, *hint, *noticeText, *status;
    QPushButton *power, *clip, *shot, *record, *settingsButton, *favorites, *reveal, *recopy;
    QLineEdit *search;
    QListWidget *library;
    QStackedWidget *pages;
    QFrame *empty, *notice, *progress;
    QProgressBar *bar;
    Editor *editor = nullptr;
    QProcess inspector, recorder, encoder, camera;
    QString shotPath;
    QString inspecting, cacheBase, exportPath, encoderName, messageFile;
    QStringList imported, stars;
    enum Phase { Idle, Starting, Ready, Stopping, Waiting } phase = Idle;
    QAction locked;
    QTimer wake;
    bool recording = false, pending = false, exiting = false, restart = false, discord = false,
         cancelled = false;
    int exportCap = 0;
    QElapsedTimer elapsed;
    QTimer clock, scanTimer;
    QByteArray recLog;
    QHash<QString, QListWidgetItem *> items;
    bool foreground() const { return isVisible() && !isMinimized(); }
    bool exporting() const { return encoder.state() != QProcess::NotRunning; }

  public:
    Window();
    ~Window() override;
    void request(QString arg);
    QByteArray report() const {
        return compact({{"state", stateText->text().mid(3)},
                        {"monitor", settings.monitor},
                        {"seconds", settings.seconds},
                        {"fps", settings.fps},
                        {"shortcuts", keys.size()}}) +
               "\n";
    }
    void launch(QString arg);

  private:
    QFrame *header();
    QFrame *sidebar();
    QWidget *workspace();
    void setupTray();
    void setupWorkers();
    void refresh();
    void configure();
    void notify(QString message, QString file = {}, bool copy = false, bool system = false);
    void copyFile(const QString &file);
    void browse();
    void add(QStringList files);
    void reload(QString select = {});
    void filter();
    void inspectNext();
    void openItem();
    void clearEditor();
    void menu(QPoint pos);
    void bind();
    void unbind();
    void togglePower();
    bool asleep() const;
    void waitForScreen();
    void resizeEvent(QResizeEvent *event) override {
        QWidget::resizeEvent(event);
        refreshKeys();
    }
    void refreshKeys();
    void command(bool save);
    void screenshot();
    void receive();
    void ended(int code);
    void render(bool forDiscord);
    void finished(int code);
    void cancelExport();
    void quit();
    void showMain();
    void visibleChanged();
    void closeEvent(QCloseEvent *e) override;
    void hideEvent(QHideEvent *e) override {
        QWidget::hideEvent(e);
        visibleChanged();
    }
    void showEvent(QShowEvent *e) override {
        QWidget::showEvent(e);
        visibleChanged();
    }
    void changeEvent(QEvent *e) override {
        QWidget::changeEvent(e);
        if (e->type() == QEvent::WindowStateChange)
            visibleChanged();
    }
    void dragEnterEvent(QDragEnterEvent *e) override {
        if (e->mimeData()->hasUrls())
            e->acceptProposedAction();
    }
    void dropEvent(QDropEvent *e) override {
        QStringList files;
        for (auto url : e->mimeData()->urls())
            if (url.isLocalFile())
                files << url.toLocalFile();
        if (!files.isEmpty()) {
            add(files);
            e->acceptProposedAction();
        }
    }
};

Window::Window() {
    setWindowTitle("Medallion");
    setObjectName("window");
    setMinimumSize(970, 610);
    setAcceptDrops(true);
    auto main = new QVBoxLayout(this);
    main->setContentsMargins(0, 0, 0, 0);
    main->setSpacing(0);
    main->addWidget(header());
    auto body = row(0);
    body->addWidget(sidebar());
    body->addWidget(workspace(), 1);
    main->addLayout(body, 1);
    QSettings s;
    imported = s.value("imported").toStringList();
    stars = s.value("stars").toStringList();
    auto available = screen()->availableGeometry().size() - QSize(36, 65);
    resize(s.value("windowSize", QSize(1210, 790)).toSize().boundedTo(available));
    setupTray();
    setupWorkers();
    refresh();
    reload();
    auto shortcut = [this](QString seq, Action fn) {
        auto k = new QShortcut(QKeySequence(seq), this);
        connect(k, &QShortcut::activated, this, std::move(fn));
    };
    shortcut("Ctrl+O", [this] { browse(); });
    shortcut("Ctrl+,", [this] { configure(); });
    shortcut("Ctrl+Q", [this] { quit(); });
    shortcut("Escape", [this] {
        notice->hide();
        search->clearFocus();
    });
    shortcut("F5", [this] { reload(editor ? editor->path : QString()); });
}

Window::~Window() {
    unbind();
    clearEditor();
    if (recorder.state() != QProcess::NotRunning) {
        recorder.write("stop\n");
        recorder.waitForFinished(5000);
    }
    for (auto proc : {&encoder, &inspector, &recorder, &camera})
        if (proc->state() != QProcess::NotRunning) {
            proc->terminate();
            proc->waitForFinished(2000);
        }
}

QFrame *Window::header() {
    auto w = panel("header");
    auto layout = new QHBoxLayout(w);
    layout->setContentsMargins(21, 14, 20, 14);
    layout->setSpacing(10);
    auto logo = label("");
    logo->setPixmap(QIcon(":/logo.svg").pixmap(38, 38));
    layout->addWidget(logo);
    layout->addWidget(label("Medallion", "brand"));
    layout->addSpacing(13);
    auto divider = panel("divider");
    divider->setFixedSize(1, 30);
    divider->setStyleSheet("background:#34353f;");
    layout->addWidget(divider);
    layout->addSpacing(9);
    auto text = new QVBoxLayout;
    text->setSpacing(2);
    stateText = label("", "primary");
    detail = label("", "small");
    text->addWidget(stateText);
    text->addWidget(detail);
    layout->addLayout(text);
    layout->addStretch();
    clip = button("", "normal", "clip", "Сохранить последние секунды в MP4", [this] { command(true); });
    shot = button("", "normal", "camera", "Скриншот выбранного монитора в PNG", [this] { screenshot(); });
    record =
        button("", "normal", "record", "Начать или завершить отдельную запись", [this] { command(false); });
    power = button("", "accent", "buffer", "", [this] { togglePower(); });
    settingsButton = button("", "icon", "settings", "Настройки (Ctrl+,)", [this] { configure(); });
    settingsButton->setIconSize({21, 21});
    for (auto b : {clip, shot, record, power, settingsButton})
        layout->addWidget(b);
    return w;
}

QFrame *Window::sidebar() {
    auto w = panel("library");
    w->setFixedWidth(292);
    auto layout = new QVBoxLayout(w);
    layout->setContentsMargins(15, 17, 15, 12);
    layout->setSpacing(12);
    auto line = row(6);
    line->addSpacing(5);
    line->addWidget(label("Клипы", "title"));
    count = label("0", "tag");
    line->addWidget(count);
    line->addStretch();
    favorites = button("", "icon", "star", "Только избранное", [this] {
        favorites->setIcon(icon("star", favorites->isChecked() ? "#ffac64" : "#d0d1dc"));
        filter();
    });
    favorites->setCheckable(true);
    line->addWidget(favorites);
    line->addWidget(button("", "icon", "plus", "Добавить видео (Ctrl+O)", [this] { browse(); }));
    layout->addLayout(line);
    search = new QLineEdit;
    search->setFocusPolicy(Qt::ClickFocus);
    search->setPlaceholderText("Поиск клипов");
    search->setClearButtonEnabled(true);
    search->addAction(icon("find", "#989aa9"), QLineEdit::LeadingPosition);
    layout->addWidget(search);
    library = new QListWidget;
    library->setMouseTracking(true);
    library->setItemDelegate(new ClipDelegate(library));
    library->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    library->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    library->setUniformItemSizes(true);
    library->setContextMenuPolicy(Qt::CustomContextMenu);
    layout->addWidget(library, 1);
    emptyList = label("");
    emptyList->setAlignment(Qt::AlignCenter);
    emptyList->setWordWrap(true);
    layout->addWidget(emptyList, 1);
    layout->addWidget(panel("line"));
    auto foot = row();
    foot->addWidget(button(" Папка клипов", "ghost", "folder", "Открыть папку записей", [this] {
        if (!QDir().mkpath(settings.folder) ||
            !QDesktopServices::openUrl(QUrl::fromLocalFile(settings.folder)))
            notify("Не удалось открыть папку клипов");
    }));
    foot->addStretch();
    foot->addWidget(button("", "icon", "reset", "Обновить библиотеку (F5)",
                           [this] { reload(editor ? editor->path : QString()); }));
    layout->addLayout(foot);
    connect(search, &QLineEdit::textChanged, this, [this] { filter(); });
    connect(library, &QListWidget::customContextMenuRequested, this, [this](QPoint p) { menu(p); });
    connect(library, &QListWidget::currentItemChanged, this, [this] { openItem(); });
    connect(library, &QListWidget::itemClicked, this, [this] { openItem(); });
    connect(library->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] { scanTimer.start(120); });
    return w;
}

QWidget *Window::workspace() {
    auto w = new QWidget;
    auto layout = new QVBoxLayout(w);
    layout->setContentsMargins(22, 16, 22, 19);
    layout->setSpacing(12);
    pages = new QStackedWidget;
    layout->addWidget(pages, 1);
    empty = panel("empty");
    auto inner = new QVBoxLayout(empty);
    inner->setSpacing(10);
    inner->addStretch();
    inner->addWidget(new Cover, 0, Qt::AlignHCenter);
    emptyTitle = label("", "hero");
    instructions = label("");
    hint = label("", "small");
    for (auto l : {emptyTitle, instructions}) {
        l->setAlignment(Qt::AlignCenter);
        l->setWordWrap(true);
        inner->addWidget(l);
    }
    inner->addSpacing(13);
    inner->addWidget(button(" Открыть видео", "normal", "open", "Добавить видео в библиотеку (Ctrl+O)",
                            [this] { browse(); }),
                     0, Qt::AlignHCenter);
    inner->addWidget(hint, 0, Qt::AlignHCenter);
    inner->addStretch();
    inner->addSpacing(40);
    pages->addWidget(empty);
    progress = panel("box");
    auto p = new QHBoxLayout(progress);
    p->setContentsMargins(14, 7, 9, 7);
    status = label("Экспорт");
    bar = new QProgressBar;
    bar->setTextVisible(false);
    bar->setRange(0, 100);
    p->addWidget(status);
    p->addWidget(bar, 1);
    p->addWidget(button("Отмена", "ghost", {}, {}, [this] { cancelExport(); }));
    layout->addWidget(progress);
    progress->hide();
    notice = panel("message");
    auto msg = new QHBoxLayout(notice);
    msg->setContentsMargins(13, 7, 7, 7);
    msg->setSpacing(4);
    noticeText = label("", "primary");
    noticeText->setWordWrap(true);
    noticeText->setMaximumHeight(64);
    noticeText->setMinimumWidth(1);
    noticeText->setTextInteractionFlags(Qt::TextSelectableByMouse);
    msg->addWidget(noticeText, 1);
    recopy = button("", "icon", "copy", "Скопировать файл ещё раз", [this] { copyFile(messageFile); });
    reveal =
        button("Показать", "ghost", "folder", "Показать файл в папке", [this] { showFile(messageFile); });
    msg->addWidget(recopy);
    msg->addWidget(reveal);
    msg->addWidget(button("", "icon", "close", "Закрыть", [this] { notice->hide(); }));
    layout->addWidget(notice);
    notice->hide();
    return w;
}

void Window::setupTray() {
    tray.setIcon(windowIcon());
    tray.setToolTip("Medallion");
    trayMenu.addAction("Открыть Medallion", this, [this] { showMain(); });
    trayMenu.addSeparator();
    trayClip = trayMenu.addAction("Сохранить клип", this, [this] { command(true); });
    trayShot = trayMenu.addAction("Скриншот", this, [this] { screenshot(); });
    trayRecord = trayMenu.addAction("Запись", this, [this] { command(false); });
    trayPower = trayMenu.addAction("Буфер", this, [this] { togglePower(); });
    trayMenu.addSeparator();
    trayMenu.addAction("Настройки", this, [this] {
        showMain();
        configure();
    });
    trayMenu.addAction("Выйти", this, [this] { quit(); });
    tray.setContextMenu(&trayMenu);
    connect(&tray, &QSystemTrayIcon::activated, this, [this](auto reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick)
            showMain();
    });
    connect(&tray, &QSystemTrayIcon::messageClicked, this, [this] { showMain(); });
    tray.show(); // Qt also registers when the KDE tray appears after login.
}

void Window::refresh() {
    auto key = [](QString seq) {
        return seq.isEmpty() ? QString() : "   " + QKeySequence(seq).toString(QKeySequence::NativeText);
    };
    bool ready = phase == Ready;
    stateText->setText(recording           ? "●  Запись  " + clockText(elapsed.elapsed(), false)
                       : ready             ? "●  Буфер активен"
                       : phase == Idle     ? "●  Буфер выключен"
                       : phase == Waiting  ? "◌  Ждём монитор"
                       : phase == Starting ? "◌  Подключение…"
                                           : "◌  Остановка…");
    stateText->setStyleSheet(QString("color:%1;").arg(recording ? "#ff795f" : ready ? "#6fdaae" : "#c1c2ce"));
    detail->setText(QString("%1   ·   %2 с   ·   %3 FPS")
                        .arg(settings.monitor == "portal" ? "Портал" : settings.monitor)
                        .arg(settings.seconds)
                        .arg(settings.fps));
    tray.setToolTip("Medallion · " + stateText->text().mid(3));
    refreshKeys();
    record->setIcon(icon(recording ? "stop" : "record", recording ? "#ff856d" : "#d0d1dc"));
    restyle(record, recording ? "active" : "normal");
    power->setText(phase == Idle ? " Включить буфер" : phase == Starting ? " Отмена" : " Выкл. буфер");
    power->setIcon(icon(phase == Idle ? "buffer" : "stop", phase == Idle ? "#291812" : "#ff9371"));
    restyle(power, phase == Idle ? "accent" : "active");
    power->setToolTip(phase == Idle ? "Начать хранить последние секунды игры в ОЗУ"
                                    : "Остановить захват и очистить буфер");
    power->setEnabled(phase != Stopping && !pending);
    clip->setEnabled(ready && !pending);
    shot->setEnabled(camera.state() == QProcess::NotRunning && phase != Stopping && phase != Waiting);
    record->setEnabled(ready && !pending);
    settingsButton->setEnabled(phase != Stopping && !pending);
    trayClip->setEnabled(clip->isEnabled());
    trayShot->setEnabled(shot->isEnabled());
    trayRecord->setEnabled(record->isEnabled());
    trayPower->setEnabled(power->isEnabled());
    trayClip->setText("Сохранить клип" + key(settings.saveKey));
    trayShot->setText("Скриншот" + key(settings.shotKey));
    trayRecord->setText((recording ? "Завершить запись" : "Начать запись") + key(settings.recordKey));
    trayPower->setText(power->text().trimmed());
    emptyTitle->setText(ready             ? "Буфер включён"
                        : items.isEmpty() ? "Сохрани момент из игры"
                                          : "Выбери клип для монтажа");
    auto trigger = settings.saveKey.isEmpty() ? "«Клип»" : settings.saveKey;
    instructions->setText((ready ? QString("Нажми ") : QString("Включи буфер и нажми ")) + trigger +
                          ", чтобы сохранить последние " + QString::number(settings.seconds) + " с.");
    hint->setText("Или перетащи видео в окно");
    if (editor)
        editor->setLimit(settings.limit);
}
void Window::refreshKeys() {
    auto key = [this](QString seq) {
        return seq.isEmpty() || width() < 1080 || (width() < 1290 && seq.length() > 5)
                   ? QString()
                   : "   " + QKeySequence(seq).toString(QKeySequence::NativeText);
    };
    clip->setText(" Клип" + key(settings.saveKey));
    shot->setText(" Снимок" + key(settings.shotKey));
    record->setText((recording ? " Стоп" : " Запись") + key(settings.recordKey));
}

void Window::notify(QString message, QString file, bool copy, bool system) {
    messageFile = file;
    noticeText->setText(message.simplified().left(300));
    noticeText->setToolTip(message);
    reveal->setVisible(!file.isEmpty());
    recopy->setVisible(copy);
    notice->show();
    if (system && settings.notify && tray.isVisible() && !isActiveWindow())
        tray.showMessage("Medallion", message.left(180), QSystemTrayIcon::Information, 2500);
}
void Window::copyFile(const QString &file) {
    QFileInfo info(file);
    if (!info.isFile() || info.size() <= 0 || info.size() > 19000000) {
        notify("Не удалось скопировать файл. Проверьте размер и доступность.");
        return;
    }
    // On Wayland the user can switch to Discord before FFmpeg finishes. Data-control
    // can still publish the URI without raising the window or requiring keyboard focus.
    bool published = false;
    if (QGuiApplication::platformName().startsWith("wayland") &&
        !QStandardPaths::findExecutable("wl-copy").isEmpty()) {
        QProcess copy;
        copy.setStandardOutputFile(QProcess::nullDevice());
        copy.setStandardErrorFile(QProcess::nullDevice());
        copy.start("wl-copy", {"--type", "text/uri-list"});
        copy.write(QUrl::fromLocalFile(info.absoluteFilePath()).toEncoded() + "\r\n");
        copy.closeWriteChannel();
        published =
            copy.waitForFinished(1500) && copy.exitStatus() == QProcess::NormalExit && copy.exitCode() == 0;
    }
    if (!published)
        QApplication::clipboard()->setMimeData(fileMime(file));
    notify("Файл скопирован · " + sizeText(info.size()) + "   —   вставь в Discord через Ctrl+V", file, true,
           true);
}

void Window::configure() {
    if (phase == Stopping || pending || phase == Starting)
        return;
    if (recording) {
        notify("Сначала завершите текущую запись.");
        return;
    }
    if (editor)
        editor->pause();
    auto previous = settings;
    if (phase == Ready)
        unbind();
    if (settings.edit(this)) {
        if (previous.folder != settings.folder)
            reload(editor ? editor->path : QString());
        if (phase == Ready && previous.capture() != settings.capture()) {
            restart = true;
            togglePower();
            return;
        }
        if (phase == Waiting && !locked.isChecked())
            wake.start(100);
        refresh();
    }
    if (phase == Ready)
        bind();
}

void Window::browse() {
    if (editor)
        editor->pause();
    auto paths = QFileDialog::getOpenFileNames(
        this, "Добавить видео", QDir(settings.folder).exists() ? settings.folder : QDir::homePath(),
        movieFilter() + ";;Все файлы (*)");
    if (!paths.isEmpty())
        add(paths);
}
void Window::add(QStringList files) {
    QString select;
    for (auto file : files) {
        QFileInfo info(file);
        if (!info.isFile() || !extensions.contains(info.suffix().toLower()))
            continue;
        file = info.absoluteFilePath();
        if (info.absolutePath() != settings.folder && !imported.contains(file))
            imported << file;
        if (select.isEmpty())
            select = file;
    }
    if (select.isEmpty()) {
        notify("Выберите локальное видео: MP4, MKV, MOV, WebM или AVI.");
        return;
    }
    QSettings().setValue("imported", imported);
    search->clear();
    favorites->setChecked(false);
    favorites->setIcon(icon("star"));
    notice->hide();
    reload(select);
}
void Window::reload(QString select) {
    QSignalBlocker block(library);
    auto files = QDir(settings.folder).entryInfoList(QDir::Files | QDir::Readable, QDir::Time);
    for (auto &s : imported)
        if (QFileInfo(s).absolutePath() != settings.folder && QFileInfo(s).isFile())
            files << QFileInfo(s);
    std::sort(files.begin(), files.end(),
              [](auto &a, auto &b) { return a.lastModified() > b.lastModified(); });
    items.clear();
    library->clear();
    for (auto &file : files) {
        if (!extensions.contains(file.suffix().toLower()) || file.size() == 0)
            continue;
        auto path = file.absoluteFilePath();
        if (items.contains(path))
            continue;
        auto item = new QListWidgetItem(file.completeBaseName(), library);
        items.insert(path, item);
        item->setData(File, path);
        item->setData(Favorite, stars.contains(path));
        item->setToolTip(path + "\nПравая кнопка — действия с клипом");
    }
    filter();
    if (items.contains(select)) {
        auto item = items.value(select);
        library->setCurrentItem(item);
        library->scrollToItem(item);
        openItem();
    } else
        clearEditor();
    refresh();
    scanTimer.start(20);
}
void Window::filter() {
    int shown = 0;
    for (auto item : items) {
        bool visible = item->text().contains(search->text().trimmed(), Qt::CaseInsensitive) &&
                       (!favorites->isChecked() || item->data(Favorite).toBool());
        item->setHidden(!visible);
        shown += visible;
    }
    count->setText(QString::number(shown));
    library->setVisible(shown > 0);
    emptyList->setVisible(!shown);
    emptyList->setText(items.isEmpty()          ? "Здесь появятся записи\nи добавленные видео"
                       : favorites->isChecked() ? "Нет избранных клипов"
                                                : "Ничего не найдено");
    scanTimer.start(100);
}
void Window::inspectNext() {
    if (!foreground() || inspector.state() != QProcess::NotRunning)
        return;
    auto consider = [this](QListWidgetItem *item) {
        if (!item || item->data(Meta).isValid() || item->data(Failed).toBool())
            return false;
        QString path = item->data(File).toString();
        auto base = cacheKey(path);
        QFile file(base + ".json");
        if (file.open(QIODevice::ReadOnly)) {
            auto info = QJsonDocument::fromJson(file.readAll()).object();
            if (!info.isEmpty()) {
                item->setData(Meta, info);
                item->setData(Poster, QPixmap(base + ".jpg"));
                if (item == library->currentItem())
                    openItem();
                return false;
            }
        }
        inspecting = path;
        cacheBase = base;
        QDir().mkpath(cacheDir());
        worker(inspector, {"--inspect", path, base + ".jpg"});
        return true;
    };
    if (consider(library->currentItem()))
        return;
    // Only generate thumbnails for visible rows, serially, and never in the tray.
    auto at = library->indexAt({4, 4});
    for (int i = at.isValid() ? at.row() : 0; i < library->count(); ++i) {
        auto item = library->item(i);
        if (item->isHidden())
            continue;
        if (library->visualItemRect(item).top() > library->viewport()->height())
            break;
        if (consider(item))
            break;
    }
}
void Window::clearEditor() {
    if (!editor)
        return;
    pages->setCurrentWidget(empty);
    pages->removeWidget(editor);
    delete editor;
    editor = nullptr;
}
void Window::openItem() {
    auto item = library->currentItem();
    if (!item || item->isHidden())
        return;
    auto path = item->data(File).toString();
    if (editor && editor->path == path)
        return;
    clearEditor();
    if (!foreground())
        return;
    if (item->data(Failed).toBool()) {
        notify("Не удалось открыть видео. Проверьте формат и наличие ffprobe.", path);
        return;
    }
    auto info = item->data(Meta).toJsonObject();
    if (info.isEmpty()) {
        emptyTitle->setText("Открываем клип…");
        scanTimer.start(0);
        return;
    }
    editor = new Editor(path, info, settings.limit);
    pages->addWidget(editor);
    pages->setCurrentWidget(editor);
    editor->render = [this](bool share) { render(share); };
    editor->problem = [this](QString error) { notify(error); };
    editor->setBusy(exporting());
    editor->resume();
}
void Window::menu(QPoint pos) {
    auto item = library->itemAt(pos);
    if (!item)
        return;
    auto file = item->data(File).toString();
    bool star = stars.contains(file);
    bool local = QFileInfo(file).absolutePath() == settings.folder;
    QMenu menu(this);
    auto favorite = menu.addAction(icon("star"), star ? "Убрать из избранного" : "Добавить в избранное");
    auto locate = menu.addAction(icon("folder"), "Показать в папке");
    menu.addSeparator();
    auto remove = menu.addAction(icon("trash"), local ? "В корзину…" : "Убрать из библиотеки");
    remove->setEnabled(!exporting());
    auto choice = menu.exec(library->viewport()->mapToGlobal(pos));
    if (choice == favorite) {
        if (star)
            stars.removeAll(file);
        else
            stars << file;
        QSettings().setValue("stars", stars);
        if (items.contains(file))
            items[file]->setData(Favorite, !star);
        filter();
    } else if (choice == locate)
        showFile(file);
    else if (choice == remove) {
        if (local && QMessageBox::question(this, "Удаление клипа",
                                           "Переместить «" + QFileInfo(file).fileName() + "» в корзину?",
                                           QMessageBox::Yes | QMessageBox::Cancel,
                                           QMessageBox::Cancel) != QMessageBox::Yes)
            return;
        if (editor && editor->path == file)
            clearEditor();
        auto base = cacheKey(file);
        if (local && !QFile::moveToTrash(file)) {
            notify("Не удалось переместить клип в корзину");
            return;
        }
        QFile::remove(base + ".jpg");
        QFile::remove(base + ".json");
        imported.removeAll(file);
        stars.removeAll(file);
        QSettings s;
        s.setValue("stars", stars);
        s.setValue("imported", imported);
        reload(editor ? editor->path : QString());
    }
}

void Window::setupWorkers() {
    locked.setCheckable(true);
    wake.setSingleShot(true);
    connect(&wake, &QTimer::timeout, this, [this] {
        if (phase != Waiting || exiting)
            return;
        phase = Idle;
        togglePower();
    });
    connect(&locked, &QAction::toggled, this, [this](bool active) {
        if (active && (phase == Ready || phase == Starting)) {
            restart = true;
            togglePower();
        } else if (!active && phase == Waiting)
            wake.start(1000);
    });
    const QString service = "org.freedesktop.ScreenSaver";
    auto bus = QDBusConnection::sessionBus();
    if (bus.interface() && bus.interface()->isServiceRegistered(service)) {
        bus.connect(service, QString(), service, "ActiveChanged", &locked, SLOT(setChecked(bool)));
        QDBusReply<bool> active =
            bus.call(QDBusMessage::createMethodCall(service, "/ScreenSaver", service, "GetActive"),
                     QDBus::Block, 1000);
        if (active.isValid())
            locked.setChecked(active.value());
    }
    connect(&camera, &QProcess::finished, this, [this](int code) {
        auto error = QString::fromUtf8(camera.readAllStandardError()).trimmed();
        camera.readAllStandardOutput();
        refresh();
        if (code != 0 || !QImageReader(shotPath).canRead()) {
            notify("Не удалось сделать снимок. " + error.right(190), {}, false, true);
            return;
        }
        notify("Скриншот сохранён  ·  " + QFileInfo(shotPath).fileName(), shotPath, false, true);
    });
    connect(&camera, &QProcess::errorOccurred, this, [this](auto e) {
        if (e == QProcess::FailedToStart) {
            refresh();
            notify(camera.errorString(), {}, false, true);
        }
    });
    scanTimer.setSingleShot(true);
    connect(&scanTimer, &QTimer::timeout, this, [this] { inspectNext(); });
    connect(&inspector, &QProcess::finished, this, [this](int code) {
        auto out = inspector.readAllStandardOutput();
        auto error = QString::fromUtf8(inspector.readAllStandardError());
        auto meta = QJsonDocument::fromJson(out).object();
        if (auto item = items.value(inspecting); item && cacheBase == cacheKey(inspecting)) {
            if (!code && !meta.isEmpty()) {
                item->setData(Meta, meta);
                item->setData(Poster, QPixmap(cacheBase + ".jpg"));
                QSaveFile cache(cacheBase + ".json");
                if (cache.open(QIODevice::WriteOnly)) {
                    cache.write(out);
                    cache.commit();
                }
                if (item == library->currentItem())
                    openItem();
            } else if (foreground()) {
                item->setData(Failed, true);
                if (item == library->currentItem()) {
                    refresh();
                    notify(error.isEmpty() ? "Не удалось открыть клип" : error, inspecting);
                }
            }
        }
        scanTimer.start(50);
    });
    clock.setInterval(1000);
    connect(&clock, &QTimer::timeout, this,
            [this] { stateText->setText("●  Запись  " + clockText(elapsed.elapsed(), false)); });
    connect(&recorder, &QProcess::readyReadStandardOutput, this, [this] { receive(); });
    connect(&recorder, &QProcess::readyReadStandardError, this,
            [this] { recLog = (recLog + recorder.readAllStandardError()).right(5000); });
    connect(&recorder, &QProcess::finished, this, [this](int code) {
        receive();
        ended(code);
    });
    connect(&recorder, &QProcess::errorOccurred, this, [this](auto e) {
        if (e == QProcess::FailedToStart) {
            recLog = recorder.errorString().toUtf8();
            ended(1);
        }
    });
    connect(&encoder, &QProcess::readyReadStandardOutput, this, [this] {
        while (encoder.canReadLine()) {
            auto packet = QJsonDocument::fromJson(encoder.readLine()).object();
            if (packet.contains("encoder")) {
                encoderName = packet["encoder"].toString();
                if (packet["attempt"].toInt() > 1)
                    encoderName += "  ·  пересчёт";
            }
            int percent = packet["progress"].toInt();
            bar->setValue(percent);
            status->setText(
                QString("%1  ·  %2  ·  %3 %").arg(discord ? "Discord" : "MP4", encoderName).arg(percent));
        }
    });
    connect(&encoder, &QProcess::finished, this, [this](int code) { finished(code); });
    connect(&encoder, &QProcess::errorOccurred, this, [this](auto e) {
        if (e == QProcess::FailedToStart)
            finished(1);
    });
}

void Window::bind() {
    unbind();
    bool global = globalAvailable();
    struct Binding {
        QString key, name, id;
        Action run;
    };
    const QList<Binding> bindings = {
        {settings.saveKey, "Сохранить клип", "save-replay", [this] { command(true); }},
        {settings.shotKey, "Скриншот", "screenshot", [this] { screenshot(); }},
        {settings.recordKey, "Начать / закончить запись", "toggle-recording", [this] { command(false); }}};
    for (const auto &binding : bindings) {
        auto seq = QKeySequence(binding.key);
        if (seq.isEmpty())
            continue;
        auto action = new QAction(binding.name, this);
        action->setObjectName(binding.id);
        action->setAutoRepeat(false);
        keys << action;
        connect(action, &QAction::triggered, this, binding.run);
#ifdef HAS_KDE
        if (global) {
            auto accel = KGlobalAccel::self();
            if (!keyAvailable(seq) || !accel->setShortcut(action, {seq}, KGlobalAccel::NoAutoloading) ||
                !accel->shortcut(action).contains(seq)) {
                notify("KDE не назначил " + seq.toString() + ". Выберите свободное сочетание в настройках.",
                       {}, false, true);
            }
            continue;
        }
#endif
        action->setShortcut(seq);
        addAction(action);
    }
    if (!global)
        notify("Клавиши работают в окне. Для игр привяжите medallion --save, --screenshot и --record в "
               "настройках "
               "системы.");
}
void Window::unbind() {
    for (auto k : keys) {
#ifdef HAS_KDE
        if (globalAvailable() && KGlobalAccel::self()->hasShortcut(k))
            KGlobalAccel::self()->removeAllShortcuts(k);
#endif
        removeAction(k);
        k->deleteLater();
    }
    keys.clear();
}
bool Window::asleep() const {
    if (locked.isChecked())
        return true;
    if (settings.monitor == "portal")
        return false;
    bool connected = false;
    for (auto s : QGuiApplication::screens())
        connected |= s->name() == settings.monitor;
    if (!connected)
        return true;
    QDir drm("/sys/class/drm");
    bool known = false;
    for (const auto &name : drm.entryList({"card*-" + settings.monitor}, QDir::Dirs)) {
        QFile dpms(drm.filePath(name + "/dpms"));
        if (!dpms.open(QIODevice::ReadOnly))
            continue;
        if (dpms.readAll().trimmed() == "On")
            return false;
        known = true;
    }
    return known;
}
void Window::waitForScreen() {
    phase = Waiting;
    refresh();
    if (!locked.isChecked())
        wake.start(5000);
}
void Window::togglePower() {
    if (phase == Stopping)
        return;
    if (phase == Waiting) {
        wake.stop();
        phase = Idle;
        refresh();
        if (exiting)
            quit();
        return;
    }
    if (phase == Idle) {
        if (asleep()) {
            waitForScreen();
            return;
        }
        if (QStandardPaths::findExecutable("gpu-screen-recorder").isEmpty()) {
            notify("Установите GPU Screen Recorder с поддержкой -ipc.");
            return;
        }
        recLog.clear();
        notice->hide();
        phase = Starting;
        refresh();
        worker(recorder, {"--capture", QString::fromUtf8(compact(settings.capture()))});
    } else {
        unbind();
        bool starting = phase == Starting;
        phase = Stopping;
        refresh();
        if (starting)
            recorder.terminate();
        else
            recorder.write("stop\n");
    }
}
void Window::command(bool save) {
    if (phase != Ready || pending)
        return;
    pending = true;
    refresh();
    recorder.write(save ? "save\n" : "record\n");
}
void Window::screenshot() {
    if (!shot->isEnabled())
        return;
    auto dir = QDir(settings.folder).filePath("Screenshots");
    if (!QDir().mkpath(dir)) {
        notify("Нет доступа к папке снимков.", {}, false, true);
        return;
    }
    shotPath = QDir(dir).filePath("Medallion_" + timeStamp() + ".png");
    camera.setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
    camera.start("gpu-screen-recorder",
                 {"-w", settings.monitor, "-cursor", settings.cursor ? "yes" : "no", "-o", shotPath});
    refresh();
}
void Window::receive() {
    while (recorder.canReadLine()) {
        auto packet = QJsonDocument::fromJson(recorder.readLine()).object();
        auto event = packet["event"].toString(), value = packet["value"].toString();
        pending = false;
        if (event == "ready" && phase == Starting) {
            phase = Ready;
            bind();
        } else if (event == "recording") {
            recording = true;
            elapsed.start();
            if (foreground())
                clock.start();
            notify("Запись началась", {}, false, true);
        } else if (event == "saved" || event == "ended") {
            if (event == "ended") {
                recording = false;
                clock.stop();
            }
            if (QFileInfo(value).isFile()) {
                reload(editor ? editor->path : value);
                notify((event == "saved" ? "Клип сохранён  ·  " : "Запись сохранена  ·  ") +
                           QFileInfo(value).fileName(),
                       value, false, true);
            } else
                notify("Файл записи не найден: " + value, {}, false, true);
        } else if (event == "problem")
            notify(value, {}, false, true);
        refresh();
    }
}
void Window::ended(int code) {
    bool expected = phase == Stopping;
    unbind();
    clock.stop();
    phase = Idle;
    recording = false;
    pending = false;
    refresh();
    if (!exiting && (!expected || restart) && asleep()) {
        restart = false;
        waitForScreen();
        return;
    }
    if (!expected || code != 0) {
        auto error = QString::fromUtf8(recLog).trimmed();
        if (!expected || code != 15)
            notify("Захват остановлен. " + error.right(260), {}, false, true);
    }
    if (exiting)
        quit();
    else if (restart) {
        restart = false;
        QTimer::singleShot(0, this, [this] {
            if (phase == Idle)
                togglePower();
        });
    } else if (!isVisible())
        showMain();
}

void Window::render(bool forDiscord) {
    if (!editor || exporting())
        return;
    editor->pause();
    auto job = editor->job();
    discord = forDiscord;
    if (discord) {
        exportPath = QDir(settings.folder).filePath("Discord/Medallion_" + timeStamp() + ".mp4");
        exportCap = settings.limit * 1000000;
        job.insert("limit", exportCap);
        job.insert("height", 0);
    } else {
        auto path = QDir(settings.folder).filePath("Edit_" + timeStamp() + ".mp4");
        exportPath = QFileDialog::getSaveFileName(this, "Экспорт клипа", path, "Видео MP4 (*.mp4)", nullptr,
                                                  QFileDialog::DontConfirmOverwrite);
        if (exportPath.isEmpty())
            return;
        if (!exportPath.endsWith(".mp4", Qt::CaseInsensitive))
            exportPath += ".mp4";
        if (QFileInfo::exists(exportPath)) {
            notify("Файл уже есть. Выберите новое имя для экспорта.");
            return;
        }
    }
    job.insert("output", exportPath);
    cancelled = false;
    notice->hide();
    progress->show();
    bar->setValue(0);
    status->setText("Подготовка…");
    editor->setBusy(true);
    worker(encoder, {"--render", QString::fromUtf8(compact(job))});
}
void Window::cancelExport() {
    if (!exporting())
        return;
    cancelled = true;
    encoder.terminate();
    status->setText("Отмена…");
}
void Window::finished(int code) {
    auto error = QString::fromUtf8(encoder.readAllStandardError()).trimmed();
    progress->hide();
    if (editor)
        editor->setBusy(false);
    auto info = QFileInfo(exportPath);
    if (cancelled)
        notify("Экспорт отменён");
    else if (code || !info.isFile() || info.size() < 1 || (discord && info.size() > exportCap))
        notify("Ошибка экспорта: " + error.right(270), {}, false, true);
    else if (discord)
        copyFile(exportPath);
    else {
        if (info.absolutePath() == settings.folder)
            reload(editor ? editor->path : QString());
        notify("Экспорт завершён  ·  " + sizeText(info.size()), exportPath, false, true);
    }
    if (exiting)
        quit();
    else if (!isVisible() && phase == Idle)
        showMain();
}

void Window::visibleChanged() {
    if (!foreground()) {
        clock.stop();
        scanTimer.stop();
        if (inspector.state() != QProcess::NotRunning)
            inspector.terminate();
        if (editor)
            editor->suspend();
    } else {
        if (recording)
            clock.start();
        if (editor)
            editor->resume();
        else
            openItem();
        scanTimer.start(40);
    }
}
void Window::showMain() {
    if (isMinimized())
        showNormal();
    else
        show();
    raise();
    activateWindow();
}
void Window::launch(QString arg) {
    request(arg);
    if (settings.automatic && arg != "--editor") {
        QTimer::singleShot(arg == "--background" ? 900 : 0, this, [this] {
            if (phase == Idle)
                togglePower();
            if (phase == Idle && !isVisible())
                showMain();
        });
    }
    if (arg == "--background")
        QTimer::singleShot(6000, this, [this] {
            if (!QSystemTrayIcon::isSystemTrayAvailable() && !isVisible())
                showMain();
        });
}
void Window::request(QString arg) {
    if (arg == "--background")
        return;
    if (arg == "--screenshot") {
        screenshot();
        return;
    }
    if (arg == "--quit") {
        quit();
        return;
    }
    if (arg == "--save") {
        command(true);
        return;
    }
    if (arg == "--record") {
        command(false);
        return;
    }
    if (arg == "--stop") {
        if (phase != Idle)
            togglePower();
        return;
    }
    showMain();
    if (!arg.isEmpty() && arg != "--editor")
        add({arg});
}
void Window::closeEvent(QCloseEvent *e) {
    e->ignore();
    if (!exiting && (phase != Idle || exporting()) && QSystemTrayIcon::isSystemTrayAvailable()) {
        hide();
        if (settings.notify)
            tray.showMessage("Medallion", "Приложение работает в трее. Для полного выхода выберите «Выйти».",
                             QSystemTrayIcon::Information, 2200);
    } else
        quit();
}
void Window::quit() {
    if (exporting()) {
        if (!exiting && QMessageBox::question(this, "Выход", "Отменить экспорт и выйти?",
                                              QMessageBox::Yes | QMessageBox::Cancel,
                                              QMessageBox::Cancel) != QMessageBox::Yes)
            return;
        exiting = true;
        cancelExport();
        return;
    }
    exiting = true;
    if (phase != Idle) {
        togglePower();
        return;
    }
    if (!isMaximized() && !isMinimized())
        QSettings().setValue("windowSize", size());
    tray.hide();
    QCoreApplication::quit();
}

void style(QApplication &app) {
    app.setStyle("Fusion");
    QPalette p;
    p.setColor(QPalette::Window, QColor("#111217"));
    p.setColor(QPalette::WindowText, QColor("#e9e9f2"));
    p.setColor(QPalette::Text, QColor("#e9e9f2"));
    p.setColor(QPalette::Base, QColor("#21222b"));
    p.setColor(QPalette::Button, QColor("#292a35"));
    p.setColor(QPalette::ButtonText, QColor("#e9e9f2"));
    p.setColor(QPalette::PlaceholderText, QColor("#8b8c9c"));
    p.setColor(QPalette::Highlight, QColor("#764c39"));
    p.setColor(QPalette::HighlightedText, Qt::white);
    app.setPalette(p);
    QFile css(":/theme.qss");
    if (css.open(QIODevice::ReadOnly))
        app.setStyleSheet(QString::fromUtf8(css.readAll()));
    app.setWindowIcon(QIcon(":/logo.svg"));
}
} // namespace

// Referencing the resource initializer explicitly keeps the RCC object in the static archive.
static void loadResources() {
    Q_INIT_RESOURCE(resources);
}
extern "C" int medallion_ui(int argc, char **argv) {
    loadResources();
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    app.setOrganizationName("Medallion");
    app.setApplicationName("medallion");
    app.setApplicationDisplayName("Medallion");
    app.setDesktopFileName("medallion");
    QString arg = app.arguments().value(1);
    bool control = arg == "--status" || arg == "--save" || arg == "--record" || arg == "--stop" ||
                   arg == "--screenshot" || arg == "--quit";
    if (!control && !arg.isEmpty() && arg != "--background" && arg != "--editor")
        arg = QFileInfo(arg).absoluteFilePath();
    auto endpoint = runtimeDir() + "/medallion-control";
    QLockFile lock(endpoint + ".lock");
    lock.setStaleLockTime(0);
    if (!lock.tryLock(0)) {
        QLocalSocket peer;
        peer.connectToServer(endpoint);
        if (!peer.waitForConnected(1500)) {
            qWarning() << "Medallion уже запущен, соединение не удалось";
            return 1;
        }
        peer.write(compact({{"action", arg}}) + "\n");
        peer.waitForBytesWritten(1000);
        if (arg == "--status") {
            if (!peer.canReadLine() && !peer.waitForReadyRead(1500))
                return 1;
            auto reply = peer.readLine();
            fwrite(reply.constData(), 1, reply.size(), stdout);
        }
        peer.disconnectFromServer();
        return 0;
    }
    if (control) {
        qWarning() << "Сначала включите буфер в Medallion";
        return 1;
    }
    QLocalServer server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
    QLocalServer::removeServer(endpoint);
    if (!server.listen(endpoint)) {
        qWarning() << server.errorString();
        return 1;
    }
    style(app);
    Window window;
    QObject::connect(&server, &QLocalServer::newConnection, &window, [&] {
        while (auto peer = server.nextPendingConnection()) {
            QObject::connect(peer, &QLocalSocket::disconnected, peer, &QObject::deleteLater);
            QObject::connect(peer, &QLocalSocket::readyRead, &window, [&, peer] {
                if (peer->canReadLine()) {
                    auto action = QJsonDocument::fromJson(peer->readLine()).object()["action"].toString();
                    if (action == "--status")
                        peer->write(window.report());
                    else
                        window.request(action);
                    peer->disconnectFromServer();
                }
            });
        }
    });
    window.launch(arg);
    return app.exec();
}
