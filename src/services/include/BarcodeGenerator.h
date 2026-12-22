#pragma once
#include <QString>
#include <QImage>

// Generador de códigos de barras Code39, autocontenido (sin librerías externas), y QR (qrcodegen / ZXing-cpp).
// Code39 soporta dígitos, letras mayúsculas y algunos símbolos; es ideal para
// generar etiquetas propias cuando el producto no trae un código de barras real.
namespace BarcodeGenerator {

    // Genera una imagen del código de barras (patrón de barras) + texto legible debajo.
    // 'code' debe contener solo [0-9A-Z\-.\ $/+%]; se limpia automáticamente.
    // 'wideRatio': barra ancha entre angosta; 2 en vez de 3 lo hace más corto (rollo de 58 mm).
    QImage generateCode39(const QString &code, int barHeight = 80, int narrowWidth = 2, int wideRatio = 3);

    // QR con un píxel por módulo y 2 de margen: se dibuja escalado sin suavizar (Qt::FastTransformation).
    QImage qrCode(const QString &text);

    // Contenido del primer QR que encuentre en la imagen (p. ej. una captura de la app del banco), o vacío.
    QString readQrCode(const QImage &image);

}
