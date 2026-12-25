#pragma once
#include <QTcpServer>

// Servidor del menú web de clientes: HTTP en el wifi del local (ver CustomerApi). Las páginas van dentro de la app (resources/web).
class MenuServer : public QTcpServer {
    Q_OBJECT
public:
    static constexpr quint16 DefaultPort = 8080;
    explicit MenuServer(QObject *parent = nullptr);
    static QString counterUrl(); // modo tienda: el mismo QR para todos
    static QString tableUrl(int tableId, const QString &key); // lo que va en el QR de la mesa
};
