#include "editor.hpp"

Editor::Editor(QString file, QJsonObject info, int budget) : path(std::move(file)), meta(std::move(info)) {
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(12);
    auto head = row();
    auto title = label(QFontMetrics(QFont("Noto Sans", 12, QFont::Bold))
                           .elidedText(QFileInfo(path).completeBaseName(), Qt::ElideMiddle, 300),
                       "title");
    title->setToolTip(path);
    title->setMinimumWidth(40);
    title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    head->addWidget(title, 1);
    head->addWidget(label(QString("%1 × %2   ·   %3 FPS   ·   %4")
                              .arg(meta["width"].toInt())
                              .arg(meta["height"].toInt())
                              .arg(qRound(meta["fps"].toDouble()))
                              .arg(sizeText(meta["bytes"].toInteger())),
                          "sub"));
    head->addWidget(button("", "icon", "folder", "Показать исходник", [this] { showFile(path); }));
    layout->addLayout(head);
    auto frame = panel("preview");
    frame->setStyleSheet("QFrame#preview {background:#070709; border-radius:9px;}");
    frame->setMinimumHeight(120);
    stage = new QVBoxLayout(frame);
    stage->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(frame, 1);
    track = new Timeline;
    track->duration = track->out = qMax<qint64>(1, qRound64(meta["duration"].toDouble() * 1000));
    track->changed = [this] { updateTimes(); };
    scrubbing.setSingleShot(true);
    scrubbing.setInterval(33);
    connect(&scrubbing, &QTimer::timeout, this, [this] {
        if (player)
            player->setPosition(track->pos);
    });
    track->seek = [this](qint64 t) {
        pause();
        track->pos = t;
        updateTimes();
        if (!scrubbing.isActive())
            scrubbing.start();
    };

    auto transport = row(3);
    mute = button("", "icon", "volume", "Выключить / вернуть звук (M)", [this] {
        if (volume->value()) {
            lastVolume = volume->value();
            volume->setValue(0);
        } else
            volume->setValue(lastVolume);
    });
    volume = new QSlider(Qt::Horizontal);
    volume->setRange(0, 100);
    volume->setValue(100);
    volume->setFixedWidth(76);
    volume->setFocusPolicy(Qt::NoFocus);
    connect(volume, &QSlider::valueChanged, this, [this](int value) {
        if (audio)
            audio->setVolume(value / 100.f);
        mute->setIcon(icon(value ? "volume" : "mute"));
        volume->setToolTip(QString("Громкость: %1 %").arg(value));
    });
    if (!meta["audio"].isString()) {
        volume->setValue(0);
        volume->setEnabled(false);
        mute->setEnabled(false);
        mute->setToolTip("Нет звуковой дорожки");
    }
    transport->addWidget(mute);
    transport->addWidget(volume);
    transport->addSpacing(9);
    current = label("", "time");
    transport->addWidget(current);
    transport->addStretch();
    transport->addWidget(button("", "icon", "left", "Предыдущий кадр (←)", [this] { step(-1); }));
    play = button("", "accent", "play", "Смотреть выделение / пауза (Пробел)", [this] { toggle(); });
    play->setFixedWidth(50);
    transport->addWidget(play);
    transport->addWidget(button("", "icon", "right", "Следующий кадр (→)", [this] { step(1); }));
    transport->addStretch();
    speed = new QComboBox;
    speed->setToolTip("Скорость просмотра и экспорта");
    speed->setFocusPolicy(Qt::NoFocus);
    for (double s : {0.5, 0.75, 1., 1.25, 1.5, 2.})
        speed->addItem(QString::number(s) + "×", s);
    speed->setCurrentIndex(2);
    connect(speed, &QComboBox::currentIndexChanged, this, [this] {
        if (player)
            player->setPlaybackRate(speed->currentData().toDouble());
        updateTimes();
    });
    transport->addWidget(speed);
    transport->addSpacing(4);
    transport->addWidget(button("", "icon", "reset", "Сбросить монтаж", [this] { reset(); }));
    layout->addLayout(transport);

    auto edit = panel("box");
    auto trim = new QVBoxLayout(edit);
    trim->setContentsMargins(15, 10, 15, 12);
    trim->setSpacing(7);
    trim->addWidget(track);
    auto tools = row(7);
    tools->addWidget(button(" Начало  I", "compact", "in", "Обрезать до курсора (I)",
                            [this] { track->mark(true, track->pos); }));
    tools->addWidget(button(" Конец  O", "compact", "out", "Обрезать после курсора (O)",
                            [this] { track->mark(false, track->pos); }));
    bounds = label("", "time");
    tools->addSpacing(6);
    tools->addWidget(bounds);
    tools->addStretch();
    span = label("", "primary");
    tools->addWidget(span);
    trim->addLayout(tools);
    layout->addWidget(edit);
    auto bottom = row(8);
    resolution = new QComboBox;
    resolution->setFocusPolicy(Qt::NoFocus);
    resolution->setToolTip("Размер обычного MP4. Для Discord выбирается автоматически.");
    resolution->addItem("Исходное", 0);
    resolution->addItem("До 1080p", 1080);
    resolution->addItem("До 720p", 720);
    resolution->addItem("До 480p", 480);
    save = button(" Экспорт MP4", "normal", "save", "Сохранить смонтированный клип (Ctrl+S)", [this] {
        if (render)
            render(false);
    });
    copy = button("", "discord", "copy", "Сжать и скопировать файл (Ctrl+Shift+C)", [this] {
        if (render)
            render(true);
    });
    setLimit(budget);
    bottom->addWidget(resolution);
    bottom->addWidget(save);
    bottom->addStretch();
    bottom->addWidget(copy);
    layout->addLayout(bottom);
    auto bind = [this](QKeySequence key, Action slot) {
        auto s = new QShortcut(key, this);
        s->setContext(Qt::WindowShortcut);
        connect(s, &QShortcut::activated, this, std::move(slot));
    };
    bind(Qt::Key_Space, [this] { toggle(); });
    bind(Qt::Key_Left, [this] { step(-1); });
    bind(Qt::Key_Right, [this] { step(1); });
    bind(Qt::Key_I, [this] { track->mark(true, track->pos); });
    bind(Qt::Key_O, [this] { track->mark(false, track->pos); });
    bind(Qt::Key_M, [this] { mute->click(); });
    bind(QKeySequence("Ctrl+S"), [this] { save->click(); });
    bind(QKeySequence("Ctrl+Shift+C"), [this] { copy->click(); });
    connect(&frames, &QProcess::finished, this, [this] {
        auto data = frames.readAllStandardOutput();
        if (!data.isEmpty())
            track->strip.loadFromData(data);
        track->update();
    });
    updateTimes();
}
Editor::~Editor() {
    suspend();
}
void Editor::setLimit(int budget) {
    copy->setText(QString(" Копировать для Discord  ·  %1 МБ").arg(budget));
}
void Editor::setBusy(bool busy) {
    save->setEnabled(!busy);
    copy->setEnabled(!busy);
}
void Editor::pause() {
    if (player && player->isPlaying())
        player->pause();
}
void Editor::suspend() {
    scrubbing.stop();
    if (frames.state() != QProcess::NotRunning) {
        frames.kill();
        frames.waitForFinished(500);
    }
    if (!player)
        return;
    player->disconnect(this);
    player->stop();
    player->setVideoOutput(nullptr);
    player->setAudioOutput(nullptr);
    delete player;
    player = nullptr;
    audio = nullptr;
    delete video;
    video = nullptr;
    play->setIcon(icon("play", "#261712"));
}
void Editor::resume() {
    if (player)
        return;
    video = new QVideoWidget;
    stage->addWidget(video);
    video->setMinimumSize(1, 1);
    video->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    video->installEventFilter(this);
    video->setCursor(Qt::PointingHandCursor);
    player = new QMediaPlayer(this);
    player->setVideoOutput(video);
    if (meta["audio"].isString()) {
        audio = new QAudioOutput(player);
        player->setAudioOutput(audio);
        audio->setVolume(volume->value() / 100.f);
    }
    auto restore = track->pos;
    // FFmpeg can emit LoadedMedia again during pause/seek. Initialise once,
    // outside that signal and only for the lifetime of this decoder.
    connect(player, &QMediaPlayer::mediaStatusChanged, player,
            [this, restore, initialized = false](QMediaPlayer::MediaStatus state) mutable {
                if (initialized || state != QMediaPlayer::LoadedMedia)
                    return;
                initialized = true;
                QTimer::singleShot(0, player, [this, restore] {
                    player->setPlaybackRate(speed->currentData().toDouble());
                    player->pause();
                    if (restore > 0)
                        player->setPosition(restore);
                });
            });
    connect(player, &QMediaPlayer::errorOccurred, this, [this](QMediaPlayer::Error, const QString &error) {
        if (problem)
            problem("Просмотр: " + error);
    });
    connect(player, &QMediaPlayer::positionChanged, this, [this](qint64 ms) {
        if (scrubbing.isActive())
            return;
        if (player->isPlaying() && ms >= track->out) {
            player->pause();
            if (ms > track->out + 15)
                player->setPosition(track->out);
            ms = track->out;
        }
        track->pos = qBound<qint64>(0, ms, track->duration);
        updateTimes();
    });
    connect(player, &QMediaPlayer::playingChanged, this,
            [this](bool playing) { play->setIcon(icon(playing ? "pause" : "play", "#261712")); });
    player->setSource(QUrl::fromLocalFile(path));
    if (track->strip.isNull() && track->duration <= 600000)
        frames.start(QCoreApplication::applicationFilePath(),
                     {"--strip", path, QString::number(meta["duration"].toDouble(), 'f', 4)});
}
bool Editor::eventFilter(QObject *obj, QEvent *event) {
    if (obj == video && event->type() == QEvent::MouseButtonRelease) {
        toggle();
        return true;
    }
    return QWidget::eventFilter(obj, event);
}
void Editor::toggle() {
    if (!player)
        return;
    if (player->isPlaying()) {
        player->pause();
        return;
    }
    if (track->pos < track->in || track->pos >= track->out - 15)
        jump(track->in);
    player->play();
}
void Editor::jump(qint64 to) {
    scrubbing.stop();
    pause();
    track->pos = qBound<qint64>(0, to, track->duration);
    if (player)
        player->setPosition(track->pos);
    updateTimes();
}
void Editor::step(int count) {
    jump(track->pos + qRound64(count * 1000. / qMax(1., meta["fps"].toDouble())));
}
void Editor::reset() {
    track->in = 0;
    track->out = track->duration;
    speed->setCurrentIndex(2);
    resolution->setCurrentIndex(0);
    if (volume->isEnabled())
        volume->setValue(100);
    jump(0);
}
void Editor::updateTimes() {
    current->setText(clockText(track->pos) + " / " + clockText(track->duration, false));
    bounds->setText(clockText(track->in) + " — " + clockText(track->out));
    span->setText("Итог: " + clockText(qRound64((track->out - track->in) / speed->currentData().toDouble())));
    track->update();
}
QJsonObject Editor::job() const {
    return {{"input", path},
            {"start", track->in / 1000.},
            {"end", track->out / 1000.},
            {"speed", speed->currentData().toDouble()},
            {"volume", volume->value() / 100.},
            {"height", resolution->currentData().toInt()}};
}
