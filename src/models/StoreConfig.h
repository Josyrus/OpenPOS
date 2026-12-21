#pragma once
#include <QString>
#include <QStringList>
#include <QByteArray>

struct StoreConfig {
    // Diseños del menú web de clientes (resources/web/app.css, body[data-design]). El primero es el predeterminado.
    static inline const QStringList MenuDesigns{"clasico", "elegante", "dibujado", "barra", "naranja"};
    QString storeName;
    QString contactInfo;       // teléfono, dirección, etc.
    QString ticketDescription; // texto que aparece en cada ticket (pie de página, leyenda legal, etc.)
    QString logoPath;          // logo en blanco y negro para ticket y POS
    bool logoCorner = false;   // en el ticket: chico junto al nombre; si no, arriba y centrado
    bool restaurant = false;   // restaurante: mesas, meseros y comandas a cocina; si no, comercio
    QString wifiSsid;          // red del menú web: va impresa en el QR de cada mesa
    QString wifiPassword;
    QString transferInfo;      // cobro por transferencia: CLABE, beneficiario y banco; se muestra como texto al cobrar
    QString codiPayload;       // contenido del QR estático de CoDi (leído de la captura del banco); va firmado: no se edita
    bool menu3d = false;      // el cliente ve en 3D los platillos que tienen modelo
    QString menuDesign = "clasico"; // diseño del menú web de clientes: uno de StoreConfig::MenuDesigns
    bool gameTruth = false;   // juegos del menú web: verdad o reto
    bool gameGuess = false;   //                      adivina el personaje
    bool blindCut = false;    // corte a ciegas: el vendedor cuenta sin ver el efectivo esperado ni la diferencia

    // Telegram (solo configurable por administrador)
    bool telegramEnabled = false;
    QString telegramBotToken;
    QString telegramChatId;
};
