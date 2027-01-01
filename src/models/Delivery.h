#pragma once
#include <QRegularExpression>
#include <QString>

// Entrega a domicilio de una venta de mostrador (restaurante). Sin address, no hay entrega. El nombre de quien recibe es Sale::orderName.
struct Delivery {
    QString address;
    QString phone;
    QString coords; // "19.4326,-99.1332"; vacío = no se dieron
    bool isSet() const { return !address.isEmpty(); }

    // De lo que se pega de Google Maps (las coordenadas, o un enlace con su marcador) a "lat,lng"; vacío si no las trae.
    // El "@lat,lng" de un enlace no sirve: es el centro de la pantalla, no el lugar. En una ruta (/dir/) no se sabe cuál es.
    static QString parseCoords(const QString &text) {
        static const QRegularExpression pin(R"(!3d(-?\d{1,2}\.\d+)!4d(-?\d{1,3}\.\d+))");
        static const QRegularExpression pair(R"((?:^|[(=:]|/search/)\s*(-?\d{1,2}\.\d+)\s*(?:,|%2C)[\s+]*(-?\d{1,3}\.\d+))",
                                             QRegularExpression::CaseInsensitiveOption);
        if (text.contains("/dir/")) return {};
        auto m = pin.match(text);
        if (!m.hasMatch()) m = pair.match(text.trimmed());
        if (!m.hasMatch() || qAbs(m.captured(1).toDouble()) > 90 || qAbs(m.captured(2).toDouble()) > 180) return {};
        return m.captured(1) + "," + m.captured(2);
    }
};
