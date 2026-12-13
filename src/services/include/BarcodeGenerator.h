#pragma once
#include <QString>
#include <QImage>

// Generador de códigos de barras Code39, autocontenido (sin librerías externas).
// Code39 soporta dígitos, letras mayúsculas y algunos símbolos; es ideal para
// generar etiquetas propias cuando el producto no trae un código de barras real.
namespace BarcodeGenerator {

    // Genera una imagen del código de barras (patrón de barras) + texto legible debajo.
    // 'code' debe contener solo [0-9A-Z\-.\ $/+%]; se limpia automáticamente.
    QImage generateCode39(const QString &code, int barHeight = 80, int narrowWidth = 2);

}
