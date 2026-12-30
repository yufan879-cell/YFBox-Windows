#include "support.h"
#include "visual.h"

QList<Support::Code> Support::readCodes(const QString &directory) {
    QList<Code> codes;
    const QFileInfo folder(directory);
    if (!folder.isDir() || folder.isSymLink() || folder.isJunction())
        return codes;
    for (const auto &file : {QStringLiteral("wechat.png"), QStringLiteral("alipay.png")}) {
        const QFileInfo f(QDir(directory).filePath(file));
        if (!f.isFile() || f.isSymLink() || f.size() > 2 * 1024 * 1024 ||
            f.canonicalPath() != folder.canonicalFilePath())
            continue;
        QImageReader reader(f.filePath(), "png");
        reader.setAutoDetectImageFormat(false);
        const auto sz = reader.size();
        if (sz.width() < 96 || sz.height() < 96 || sz.width() > 2048 || sz.height() > 2048)
            continue;
        auto img = reader.read();
        if (!img.isNull())
            codes.append(Code{file == "wechat.png" ? "微信" : "支付宝", img});
    }
    return codes;
}

void Support::show(QWidget *parent) {
    QDialog d(parent);
    d.setWindowTitle("支持作者");
    auto *layout = new QVBoxLayout(&d);
    layout->setContentsMargins(25, 24, 25, 20);
    layout->setSpacing(14);
    layout->addWidget(labelOf("请作者喝杯咖啡", "brand"));
    layout->addWidget(labelOf("如果 YF box 帮你省了时间，欢迎自愿打赏。\n所有功能永久免费，金额由你决定。"));
    const QString dir = QDir(QCoreApplication::applicationDirPath()).filePath("support");
    const auto codes = readCodes(dir);
    if (codes.isEmpty()) {
        layout->addWidget(labelOf("此版本未配置微信或支付宝收款码。\n谢谢你的支持！", "captionStrong"));
    } else {
        auto *line = new QHBoxLayout;
        for (const auto &c : codes) {
            auto *v = new QVBoxLayout;
            auto *qr = new QLabel;
            const auto ratio = d.devicePixelRatioF();
            auto pixmap = QPixmap::fromImage(c.image).scaled(qRound(208 * ratio), qRound(208 * ratio),
                                                             Qt::KeepAspectRatio, Qt::SmoothTransformation);
            pixmap.setDevicePixelRatio(ratio);
            qr->setPixmap(pixmap);
            v->addWidget(qr, 0, Qt::AlignCenter);
            v->addWidget(labelOf(c.channel, "captionStrong"), 0, Qt::AlignCenter);
            line->addLayout(v);
        }
        layout->addLayout(line);
        layout->addWidget(labelOf("仅扫描可信版本中的收款码，付款前请核对收款人。", "hint"));
    }
    auto *support = actionButton("前往爱发电支持 YF Lab", "heart", "quick");
    support->setToolTip("https://afdian.com/a/wszzhylcfyyy");
    QObject::connect(support, &QPushButton::clicked, &d, [&d] {
        if (!QDesktopServices::openUrl(QUrl("https://afdian.com/a/wszzhylcfyyy")))
            QMessageBox::information(&d, "爱发电主页", "请用浏览器打开 https://afdian.com/a/wszzhylcfyyy");
    });
    layout->addWidget(support);
    auto *close = actionButton("返回文件站", {}, "accent");
    QObject::connect(close, &QPushButton::clicked, &d, &QDialog::accept);
    layout->addWidget(close);
    d.exec();
}
