#pragma once
#include "../../models/Sale.h"
#include "../../models/StoreConfig.h"
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include <QTimer>
#include <QWidget>

// Pantalla del cliente: un segundo monitor (o una ventana) con lo que lleva y lo que paga. Se configura por computadora en
// QSettings (display/...). Es una sola: apagada también recibe los avisos, y así al encenderla ya muestra el ticket.
class CustomerDisplay : public QWidget {
public:
    enum Page { Ticket, Transfer, Terminal, Error, Thanks };

    static void open(QWidget *cashier, const QString &storeName); // con la ventana del cajero ya a la vista
    static void reload();                                         // tras cambiar la configuración
    static void showTicket(const QVector<SaleItem> &items);       // vacío = bienvenida
    static void showTransfer(double amount, const StoreConfig &cfg);
    static void showTerminal(double amount, const QString &text);
    static void endPayment();                    // vuelve al ticket; no quita un error ni las gracias
    static void showError(const QString &text);  // unos segundos
    static void showThanks(double change);       // hasta que empiece el siguiente ticket, o unos segundos
    static QStringList images();                          // las del carrusel, en orden
    static int secondsPerImage();
    static QImage readImage(const QString &path, int side); // de ese tamaño como mucho; nula si no se puede abrir
    static QPixmap preview(const QString &image);           // cómo se ve sin productos en el ticket, con esa imagen y la configuración actual
    static CustomerDisplay &instance();
    Page page() const { return m_page; }

protected:
    void paintEvent(QPaintEvent *event) override;
    void closeEvent(QCloseEvent *event) override; // no se cierra por accidente: se apaga en Configuración

private:
    CustomerDisplay();
    void place(); // en su monitor; escondida si no está conectado o si taparía al cajero
    void setPage(Page page, int seconds = 0);
    void nextImage(); // se salta las que ya no están
    void paintImage(QPainter &p, double height); // la del carrusel, arriba de la barra
    void paintTicket(QPainter &p, double u);
    void paintTransfer(QPainter &p, double u);
    void paintMessage(QPainter &p, double u);

    QPointer<QWidget> m_cashier;
    QString m_where; // dónde está puesta ahora
    QString m_storeName;
    Page m_page = Ticket;
    QTimer m_back; // regresa al ticket
    QVector<SaleItem> m_items;
    double m_amount = 0; // lo que se paga ahora, o el cambio en las gracias
    QString m_text;
    QImage m_image, m_qr;
    int m_imageIndex = -1; // la que se ve, en images()
    QTimer m_carousel;
    QVector<QPair<QString, QString>> m_fields; // datos de la transferencia
};
