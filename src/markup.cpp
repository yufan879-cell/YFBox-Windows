#include "window.h"
#include "convert.h"

namespace {
enum Tool { Crop, Pen, Frame, Text, Pixelate, Redact, Turn };
struct Stroke {
    int type;
    QPolygon points;
    int width;
    QString text;
    QRect bounds() const { return QRect(points.first(), points.last()).normalized(); }
};
// Keep small, replayable edit commands rather than a full bitmap for every undo step.
// The file we publish is a flattened new image without embedded source previews.
class Canvas final : public QWidget {
    QImage initial, rendered;
    QList<Stroke> strokes;
    QPolygon preview;
    int count = 0;
    QRect display() const {
        const auto s =
            rendered.size().scaled(size() - QSize(24, 24), Qt::KeepAspectRatio).expandedTo(QSize(1, 1));
        return QRect(QPoint((width() - s.width()) / 2, (height() - s.height()) / 2), s);
    }
    QPoint pixel(QPointF point) const {
        const auto rect = display();
        return QPoint(
            qBound(0, int((point.x() - rect.x()) * rendered.width() / rect.width()), rendered.width() - 1),
            qBound(0, int((point.y() - rect.y()) * rendered.height() / rect.height()), rendered.height() - 1));
    }
    int strokeWidth() const { return qBound(1, qRound(3. * rendered.width() / display().width()), 96); }
    static void draw(QPainter &p, const Stroke &s) {
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(QColor("#EE334B"), s.width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        if (s.type == Pen) {
            if (s.points.size() == 1 || s.points.boundingRect().size() == QSize(1, 1))
                p.drawPoint(s.points.first());
            else
                p.drawPolyline(s.points);
        } else if (s.type == Frame)
            p.drawRect(s.bounds());
        else if (s.type == Text) {
            auto f = QApplication::font();
            f.setBold(true);
            f.setPixelSize(qMax(12, s.width * 7));
            p.setFont(f);
            auto pos = s.points.first();
            p.drawText(pos + QPoint(0, p.fontMetrics().ascent()), s.text);
        }
    }
    void apply(const Stroke &s) {
        if (s.type == Turn)
            rendered = rendered.transformed(QTransform().rotate(90));
        else if (s.type == Crop)
            rendered = rendered.copy(s.bounds());
        else if (s.type == Pixelate) {
            const auto area = s.bounds();
            auto reduced = rendered.copy(area).scaled(qMax(1, area.width() / (s.width * 5)),
                                                      qMax(1, area.height() / (s.width * 5)),
                                                      Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            QPainter p(&rendered);
            p.setCompositionMode(QPainter::CompositionMode_Source);
            p.drawImage(area, reduced);
        } else {
            QPainter p(&rendered);
            if (s.type == Redact) {
                p.setCompositionMode(QPainter::CompositionMode_Source);
                p.fillRect(s.bounds(), QColor("#111827"));
            } else
                draw(p, s);
        }
    }
    void commit(Stroke s) {
        if (count >= 150)
            return;
        strokes.resize(count);
        strokes.append(s);
        ++count;
        apply(s);
        sync();
    }
    void sync() {
        update();
        if (change)
            change(count > 0, count < strokes.size(), rendered.size());
        if (count == 150)
            QToolTip::showText(mapToGlobal(rect().center()), "本次已做 150 步编辑，请保存后继续。", this);
    }

  public:
    int mode = Crop;
    std::function<void(bool, bool, QSize)> change;
    explicit Canvas(QImage image) : initial(image.size(), QImage::Format_ARGB32_Premultiplied) {
        initial.fill(Qt::transparent);
        {
            QPainter p(&initial);
            p.drawImage(0, 0, image);
        }
        rendered = initial;
        setCursor(Qt::CrossCursor);
        setMinimumSize(310, 160);
        setObjectName("markupSurface");
    }
    QImage result() const { return rendered; }
    void rotate() { commit({Turn, {}, 1, {}}); }
    void travel(int direction) {
        preview.clear();
        if (direction == -1 && count) {
            --count;
            rendered = initial;
            for (int i = 0; i < count; ++i)
                apply(strokes.at(i));
        } else if (direction == 1 && count < strokes.size())
            apply(strokes.at(count++));
        sync();
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#E8EDF5"));
        const auto area = display();
        p.fillRect(area, Qt::white);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(area, rendered);
        if (preview.isEmpty())
            return;
        p.setClipRect(area);
        p.translate(area.topLeft());
        p.scale(double(area.width()) / rendered.width(), double(area.height()) / rendered.height());
        Stroke s{mode, preview, strokeWidth(), {}};
        if (mode == Pen || mode == Frame)
            draw(p, s);
        else if (mode == Redact)
            p.fillRect(s.bounds(), QColor("#111827"));
        else {
            if (mode == Crop) {
                auto shade = QRegion(rendered.rect()).subtracted(QRegion(s.bounds()));
                for (const QRect &r : shade)
                    p.fillRect(r, QColor(17, 24, 46, 135));
            } else
                p.fillRect(s.bounds(), QColor(80, 99, 135, 85));
            p.setPen(QPen(QColor("#2367EC"), 0, Qt::DashLine));
            p.drawRect(s.bounds());
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        preview.clear();
        if (e->button() != Qt::LeftButton || !display().contains(e->pos())) {
            update();
            return;
        }
        preview << pixel(e->position());
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (preview.isEmpty() || !(e->buttons() & Qt::LeftButton))
            return;
        auto pos = pixel(e->position());
        if (mode != Pen)
            preview.resize(1);
        if (pos != preview.last() && preview.size() < 24000)
            preview << pos;
        update();
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (preview.isEmpty() || e->button() != Qt::LeftButton)
            return;
        const auto pos = pixel(e->position());
        if (pos != preview.last())
            preview << pos;
        Stroke s{mode, preview, strokeWidth(), {}};
        preview.clear();
        update();
        if (mode == Text) {
            s.text = QInputDialog::getText(this, "添加文字", "文字内容").trimmed().left(256);
            if (s.text.isEmpty())
                return;
        } else if (mode != Pen && (s.bounds().width() < 2 || s.bounds().height() < 2))
            return;
        commit(s);
    }
};
} // namespace

void Window::editImage() {
    if (busy || dragging || ids().size() != 1)
        return;
    QImage source;
    try {
        source = Convert::clipboardImage(store.paths(ids()).first());
    } catch (const std::exception &e) {
        warn(QString::fromUtf8(e.what()));
        return;
    }
    QDialog dlg(this);
    dlg.setWindowTitle("截图与图片标注");
    auto *v = new QVBoxLayout(&dlg);
    v->setContentsMargins(16, 15, 16, 15);
    v->setSpacing(11);
    auto *bar = new QHBoxLayout;
    bar->setSpacing(5);
    auto *tools = new QButtonGroup(&dlg);
    const QStringList modes{"裁剪", "画笔", "矩形", "文字", "马赛克", "遮挡"};
    auto *canvas = new Canvas(std::move(source));
    if (canvas->result().isNull()) {
        delete canvas;
        warn("图片过大，当前内存不足。");
        return;
    }
    for (int i = 0; i < modes.size(); ++i) {
        auto *b = actionButton(modes[i], {}, "nav");
        b->setCheckable(true);
        b->setChecked(i == 0);
        b->setAutoDefault(false);
        tools->addButton(b, i);
        bar->addWidget(b);
    }
    bar->addStretch();
    auto *turn = actionButton("旋转");
    auto *undo = actionButton("撤销");
    auto *redo = actionButton("重做");
    for (auto *b : {turn, undo, redo}) {
        b->setAutoDefault(false);
        bar->addWidget(b);
    }
    v->addLayout(bar);
    auto *note = labelOf("拖出矩形即可裁剪。动图与多页图片仅编辑首帧，原图会保留。", "hint");
    note->setWordWrap(true);
    v->addWidget(note);
    v->addWidget(canvas, 1);
    auto *actions = new QHBoxLayout;
    auto *size = labelOf("", "hint");
    actions->addWidget(size);
    actions->addStretch();
    auto *cancel = actionButton("取消");
    auto *save = actionButton("保存新副本", "done", "primary");
    save->setObjectName("primary");
    actions->addWidget(cancel);
    actions->addWidget(save);
    v->addLayout(actions);
    connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    connect(save, &QPushButton::clicked, &dlg, &QDialog::accept);
    connect(tools, &QButtonGroup::idClicked, &dlg, [=](int index) {
        canvas->mode = index;
        const QStringList tips{"拖出矩形即可裁剪，保留框内区域。",
                               "在图片上拖动绘制线条。",
                               "拖出矩形标记重点区域。",
                               "单击文字左上角的位置，输入标注。",
                               "马赛克只改变视觉效果。涉及隐私请用实心遮挡。",
                               "拖出矩形，用不透明色块覆盖敏感内容。保存前请确认边界。"};
        note->setText(tips.at(index));
    });
    connect(turn, &QPushButton::clicked, canvas, &Canvas::rotate);
    connect(undo, &QPushButton::clicked, canvas, [=] { canvas->travel(-1); });
    connect(redo, &QPushButton::clicked, canvas, [=] { canvas->travel(1); });
    undo->setShortcut(QKeySequence::Undo);
    redo->setShortcut(QKeySequence::Redo);
    canvas->change = [=](bool changed, bool canRedo, QSize dimensions) {
        undo->setEnabled(changed);
        redo->setEnabled(canRedo);
        save->setEnabled(changed && !dimensions.isEmpty());
        size->setText(QString("%1 × %2  像素    ·    PNG").arg(dimensions.width()).arg(dimensions.height()));
    };
    canvas->travel(0);
    dlg.resize(QSize(890, 620).boundedTo(screen()->availableSize() - QSize(28, 58)));
    if (dlg.exec() != QDialog::Accepted)
        return;
    auto image = canvas->result();
    if (image.isNull())
        return;
    start("正在保存标注副本…", [this, image] {
        QTemporaryDir work;
        const auto out =
            work.filePath("标注-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + ".png");
        if (!work.isValid() || !image.save(out, "PNG"))
            throw std::runtime_error("暂时无法保存 PNG，请检查磁盘空间。");
        const auto it = store.addFile(out, QUuid::createUuid().toString(QUuid::WithoutBraces), "result");
        return Result{{it.id}, {}, "已另存标注图片，原图保留。"};
    });
}
