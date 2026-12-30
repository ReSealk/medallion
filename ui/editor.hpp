#pragma once
#include "widgets.hpp"
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QVideoWidget>

class Editor : public QWidget {
  public:
    Editor(QString path, QJsonObject meta, int budget);
    ~Editor() override;
    QString path;
    std::function<void(bool)> render;
    std::function<void(QString)> problem;
    QJsonObject job() const;
    void setLimit(int budget);
    void setBusy(bool busy);
    void pause();
    void suspend();
    void resume();

  private:
    QMediaPlayer *player = nullptr;
    QAudioOutput *audio = nullptr;
    QVideoWidget *video = nullptr;
    QProcess frames;
    QTimer scrubbing;
    QJsonObject meta;
    Timeline *track;
    QLabel *current, *bounds, *span;
    QPushButton *play, *mute, *copy, *save;
    QSlider *volume;
    QComboBox *speed, *resolution;
    QVBoxLayout *stage;
    int lastVolume = 100;
    void toggle();
    void updateTimes();
    void jump(qint64 to);
    void step(int frames);
    void reset();
    bool eventFilter(QObject *, QEvent *) override;
};
