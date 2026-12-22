#include "include/BarcodeGenerator.h"
#include <QPainter>
#include <QFont>
#include <QMap>
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <ZXing/ReadBarcode.h>

QImage BarcodeGenerator::qrCode(const QString &text) {
    const auto qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int border = 2;
    QImage img(qr.getSize() + 2 * border, qr.getSize() + 2 * border, QImage::Format_RGB32);
    img.fill(Qt::white);
    for (int y = 0; y < qr.getSize(); ++y)
        for (int x = 0; x < qr.getSize(); ++x)
            if (qr.getModule(x, y)) img.setPixel(x + border, y + border, qRgb(0, 0, 0));
    return img;
}

QString BarcodeGenerator::readQrCode(const QImage &image) {
    const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
    if (gray.isNull()) return {};
    const ZXing::ImageView view(gray.constBits(), gray.width(), gray.height(), ZXing::ImageFormat::Lum, int(gray.bytesPerLine()));
    const auto result = ZXing::ReadBarcode(view, ZXing::ReaderOptions().setFormats(ZXing::BarcodeFormat::QRCode).setTryHarder(true));
    return result.isValid() ? QString::fromStdString(result.text()) : QString();
}

namespace {

// Cada patrón: 9 elementos (5 barras negras + 4 espacios blancos intercalados),
// 'N' = angosto, 'W' = ancho. Empieza y termina en barra negra.
const QMap<QChar, QString> &code39Table() {
    static const QMap<QChar, QString> table = {
        {'0', "NNNWWNWNN"}, {'1', "WNNWNNNNW"}, {'2', "NNWWNNNNW"}, {'3', "WNWWNNNNN"},
        {'4', "NNNWWNNNW"}, {'5', "WNNWWNNNN"}, {'6', "NNWWWNNNN"}, {'7', "NNNWNNWNW"},
        {'8', "WNNWNNWNN"}, {'9', "NNWWNNWNN"},
        {'A', "WNNNNWNNW"}, {'B', "NNWNNWNNW"}, {'C', "WNWNNWNNN"}, {'D', "NNNNWWNNW"},
        {'E', "WNNNWWNNN"}, {'F', "NNWNWWNNN"}, {'G', "NNNNNWWNW"}, {'H', "WNNNNWWNN"},
        {'I', "NNWNNWWNN"}, {'J', "NNNNWWWNN"}, {'K', "WNNNNNNWW"}, {'L', "NNWNNNNWW"},
        {'M', "WNWNNNNWN"}, {'N', "NNNNWNNWW"}, {'O', "WNNNWNNWN"}, {'P', "NNWNWNNWN"},
        {'Q', "NNNNNNWWW"}, {'R', "WNNNNNWWN"}, {'S', "NNWNNNWWN"}, {'T', "NNNNWNWWN"},
        {'U', "WWNNNNNNW"}, {'V', "NWWNNNNNW"}, {'W', "WWWNNNNNN"}, {'X', "NWNNWNNNW"},
        {'Y', "WWNNWNNNN"}, {'Z', "NWWNWNNNN"},
        {'-', "NWNNNNWNW"}, {'.', "WWNNNNWNN"}, {' ', "NWWNNNWNN"},
        {'$', "NWNWNWNNN"}, {'/', "NWNWNNNWN"}, {'+', "NWNNNWNWN"}, {'%', "NNNWNWNWN"},
        {'*', "NWNNWNWNN"} // caracter start/stop
    };
    return table;
}

QString sanitize(const QString &input) {
    QString out;
    for (QChar c : input.toUpper()) {
        if (code39Table().contains(c)) out += c;
    }
    if (out.isEmpty()) out = "0";
    return out;
}

} // namespace

QImage BarcodeGenerator::generateCode39(const QString &rawCode, int barHeight, int narrowWidth, int wideRatio) {
    QString code = "*" + sanitize(rawCode) + "*";
    int wideWidth = narrowWidth * wideRatio;

    // Calcula el ancho total
    int totalWidth = 0;
    for (QChar c : code) {
        const QString &pattern = code39Table().value(c);
        for (QChar p : pattern) {
            totalWidth += (p == 'W') ? wideWidth : narrowWidth;
        }
        totalWidth += narrowWidth; // espacio inter-caracter
    }

    int textHeight = 20;
    int margin = 10;
    QImage img(totalWidth + margin * 2, barHeight + textHeight + margin * 2, QImage::Format_RGB32);
    img.fill(Qt::white);

    QPainter painter(&img);
    painter.setRenderHint(QPainter::Antialiasing, false);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::black);

    int x = margin;
    for (QChar c : code) {
        const QString &pattern = code39Table().value(c);
        bool isBar = true; // el patrón alterna barra/espacio empezando en barra
        for (QChar p : pattern) {
            int w = (p == 'W') ? wideWidth : narrowWidth;
            if (isBar) {
                painter.drawRect(x, margin, w, barHeight);
            }
            x += w;
            isBar = !isBar;
        }
        x += narrowWidth; // espacio blanco entre caracteres
    }

    painter.setPen(Qt::black);
    QFont font("Monospace", 10);
    painter.setFont(font);
    painter.drawText(QRect(0, barHeight + margin, img.width(), textHeight),
                      Qt::AlignCenter, rawCode);
    painter.end();

    return img;
}
