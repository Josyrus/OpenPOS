#pragma once
#include <QString>
#include <QStringList>
#include <QByteArray>

struct StoreConfig {
    // Diseños del menú web de clientes (resources/web/app.css, body[data-design]). El primero es el predeterminado.
    static inline const QStringList MenuDesigns{"clasico", "elegante", "dibujado", "barra", "naranja"};
    QString storeName;
    QString taxId;             // RFC del negocio
    QString address;
    QString contactInfo;       // teléfono, correo, etc.; en las tiendas de antes también puede traer la dirección y el RFC
    QString ticketDescription; // texto que aparece en cada ticket (pie de página, leyenda legal, etc.)
    QString logoPath;          // logo en blanco y negro para ticket y POS
    bool logoCorner = false;   // en el ticket: chico junto al nombre; si no, arriba y centrado
    bool restaurant = false;   // restaurante: mesas, meseros y comandas a cocina; si no, comercio
    QString wifiSsid;          // red del menú web: va impresa en el QR de cada mesa
    QString wifiPassword;
    // Cobro por transferencia: se muestra al cobrar, cada dato en su renglón.
    QString transferInfo;      // CLABE
    QString transferHolder;    // titular de la cuenta
    QString transferBank;
    QString codiPayload;       // contenido del QR estático de CoDi (leído de la captura del banco); va firmado: no se edita
    bool tableMenu = true;    // restaurante: los clientes ven el menú y piden desde su mesa; apagado, el menú web no se sirve
    bool menu3d = false;      // el cliente ve en 3D los platillos que tienen modelo
    QString menuDesign = "clasico"; // diseño del menú web de clientes: uno de StoreConfig::MenuDesigns
    // Modo tienda: categorías que salen en el menú digital, solo para consultar (un mismo QR para todos). Vacía = sin menú.
    QStringList menuCategories;
    QStringList prepCategories; // modo tienda: al cobrar algo de estas categorías sale su comanda para la barra. Vacía = sin comanda
    bool gameTruth = false;   // juegos del menú web: verdad o reto
    bool gameGuess = false;   //                      adivina el personaje
    bool paymentCopy = true;   // con tarjeta, transferencia o vales, imprime aparte un comprobante corto para el negocio
    bool blindCut = false;
    // Devoluciones: por falla siempre se aceptan hasta DefectReturnDays días naturales después de la venta (lo marca la ley).
    // Sin falla (cambio de opinión) solo si el dueño ofrece una política: returnDays días naturales; 0 = no la ofrece.
    static constexpr int DefectReturnDays = 60; // 2 meses
    int returnDays = 0;
    bool notifyReturns = true; // avisar al administrador (Telegram) de cada devolución; lo decide él, no el cajero    // corte a ciegas: el vendedor cuenta sin ver el efectivo esperado ni la diferencia
    // Secciones que el admin apagó porque la tienda no las usa (no salen para nadie, ni para él). Ventas, Mesas,
    // Productos, Usuarios y Configuración no se apagan: sin ellas no se vende o no se puede volver a encender nada.
    static inline const QStringList Sections{"devoluciones", "corte", "estadisticas", "clientes", "promociones", "registros", "pedidos", "proveedores"};
    QStringList hiddenSections;

    // Telegram (solo configurable por administrador)
    bool telegramEnabled = false;
    QString telegramBotToken;
    QString telegramChatId;
    // Qué se avisa. Las devoluciones van aparte, en notifyReturns.
    static inline const QStringList TelegramEvents{"corte", "apertura", "movimientos", "autorizaciones", "inventario",
                                                   "ventas", "pedidos", "cancelaciones", "reimpresiones", "admin"};
    QStringList telegramEvents{"corte", "apertura", "movimientos", "autorizaciones", "inventario"}; // igual que el DEFAULT de la columna
    bool notifies(const QString &event) const {
        return telegramEnabled && (event == "devoluciones" ? notifyReturns : telegramEvents.contains(event));
    }
};
