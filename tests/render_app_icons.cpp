#include <QGuiApplication>
#include <QSvgRenderer>
#include <QImage>
#include <QPainter>
int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    if (argc != 3) return 1;
    QSvgRenderer renderer(QString::fromLocal8Bit(argv[1]));
    if (!renderer.isValid()) return 2;
    for (int size : {192, 512}) {
        QImage image(size, size, QImage::Format_ARGB32);
        image.fill(QColor(QStringLiteral("#141020")));
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing);
        renderer.render(&painter, QRectF(size * .2, size * .2, size * .6, size * .6));
        painter.end();
        if (!image.save(QString::fromLocal8Bit(argv[2]) + QStringLiteral("/app-%1.png").arg(size))) return 3;
    }
    return 0;
}
