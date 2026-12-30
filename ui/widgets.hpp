#pragma once
#include <QtWidgets>
#include <functional>

using Action = std::function<void()>;
QIcon icon(const QString &name, const QString &color = "#d0d1dc");
QPushButton *button(QString text, QString style, QString glyph = {}, QString tip = {}, Action click = {});
QLabel *label(QString text, QString style = "sub");
QFrame *panel(const QString &style);
QHBoxLayout *row(int spacing = 10);
void restyle(QWidget *widget, const QString &style);
QString clockText(qint64 ms, bool precise = true);
QString sizeText(qint64 bytes);
QMimeData *fileMime(const QString &file);
void showFile(const QString &file);
QString runtimeDir();
bool globalAvailable();
bool keyAvailable(const QKeySequence &key);

struct Settings {
    QString folder, monitor, size;
    QString saveKey, shotKey, recordKey;
    int seconds, mbps, fps, limit;
    bool desktop, mic, cursor, notify, automatic;
    Settings();
    QJsonObject capture() const;
    bool edit(QWidget *parent);
    void write() const;
};

class Cover : public QWidget {
  public:
    explicit Cover(QWidget *p = nullptr) : QWidget(p) { setFixedSize(310, 166); }
    void paintEvent(QPaintEvent *) override;
};

enum Role { File = Qt::UserRole, Meta, Poster, Favorite, Failed };
class ClipDelegate : public QStyledItemDelegate {
  public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem &, const QModelIndex &) const override { return {245, 84}; }
    void paint(QPainter *, const QStyleOptionViewItem &, const QModelIndex &) const override;
};

class Timeline : public QWidget {
  public:
    qint64 duration = 1, in = 0, out = 1, pos = 0;
    QPixmap strip;
    std::function<void(qint64)> seek;
    Action changed;
    Timeline();
    void mark(bool left, qint64 ms);
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;

  private:
    enum Drag { None, Left, Right, Head } drag = None;
    double px(qint64 value) const;
    void moveTo(double x);
};
