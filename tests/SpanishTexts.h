#pragma once
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QTranslator>
#include <QXmlStreamReader>

// En el código van claves; las pruebas que revisan mensajes leen openpos_<idioma>.ts, sin depender de que se haya compilado.
// Uso: installSpanishTexts() al empezar. OPENPOS_SOURCE_DIR lo pone CMakeLists.txt.
class TextsFile : public QTranslator {
public:
    explicit TextsFile(const QString &language) {
        QFile file(QStringLiteral(OPENPOS_SOURCE_DIR "/translations/openpos_%1.ts").arg(language));
        if (!file.open(QIODevice::ReadOnly)) qFatal("No se pudo leer %s", qPrintable(file.fileName()));
        QXmlStreamReader xml(&file);
        QByteArray key;
        while (!xml.atEnd()) {
            xml.readNext();
            if (!xml.isStartElement()) continue;
            if (xml.name() == QLatin1String("source")) key = xml.readElementText().toUtf8();
            else if (xml.name() == QLatin1String("translation")) m_texts.insert(key, xml.readElementText());
        }
    }
    bool isEmpty() const override { return m_texts.isEmpty(); }
    QString translate(const char *, const char *key, const char *, int) const override { return m_texts.value(key); }

private:
    QHash<QByteArray, QString> m_texts;
};

inline void installSpanishTexts() {
    static TextsFile texts("es");
    QCoreApplication::installTranslator(&texts);
}
