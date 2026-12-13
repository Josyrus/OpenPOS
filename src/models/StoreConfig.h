#pragma once
#include <QString>

struct StoreConfig {
    QString storeName;
    QString contactInfo;       // teléfono, dirección, etc.
    QString ticketDescription; // texto que aparece en cada ticket (pie de página, leyenda legal, etc.)
    QString logoPath;          // logo en blanco y negro para ticket y POS

    // Telegram (solo configurable por administrador)
    bool telegramEnabled = false;
    QString telegramBotToken;
    QString telegramChatId;
};
