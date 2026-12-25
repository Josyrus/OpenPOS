#pragma once
#include <QStringList>
#include <QTcpServer>
#include <utility>

// Servidor del menú web de clientes: HTTP en el wifi del local (ver CustomerApi). Las páginas van dentro de la app (resources/web).
class MenuServer : public QTcpServer {
    Q_OBJECT
public:
    static constexpr quint16 DefaultPort = 8080;
    explicit MenuServer(QObject *parent = nullptr);
    static QString counterUrl(); // modo tienda: el mismo QR para todos
    static QString tableUrl(int tableId, const QString &key); // lo que va en el QR de la mesa
    // Programa y argumentos que abren en el firewall el menú y el escáner/app (ScannerServer); el sistema pide la contraseña de administrador.
    static std::pair<QString, QStringList> firewallCommand();
    // Wifi al que está conectada esta computadora, para el QR. Vacíos si no hay o el sistema no lo dice.
    struct Wifi { QString profile, ssid; }; // profile: con qué lo guarda el sistema
    static Wifi currentWifi();
    static QString wifiPassword(const Wifi &wifi); // el sistema puede pedir permiso
    static constexpr int NoFirewall = 3; // código de salida: no hay un firewall conocido
};
