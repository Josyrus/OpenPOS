#include "include/StoreConfigWidget.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QImage>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QListWidget>
#include <QStackedWidget>
#include "../services/include/ScannerServer.h"
#include "../services/include/TlsIdentity.h"
#include "../database/include/DatabaseManager.h"
#include "../third_party/qrcodegen/qrcodegen.hpp"
#include <QFileInfo>
#include <QUrlQuery>
#include <QPainter>
#include <QImage>

// Formulario con aire entre etiquetas y campos (el espaciado por defecto queda apretado).
static QFormLayout *spaced(QFormLayout *form) {
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    return form;
}

// Campo secreto: oculto con puntos hasta tocar "Mostrar".
static QHBoxLayout *maskedRow(QLineEdit *edit) {
    edit->setEchoMode(QLineEdit::Password);
    auto *btn = new QPushButton(QIcon(":/icons/eye.svg"), "Mostrar");
    btn->setCheckable(true);
    QObject::connect(btn, &QPushButton::toggled, edit, [edit, btn](bool shown) {
        edit->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        btn->setText(shown ? "Ocultar" : "Mostrar");
        btn->setIcon(QIcon(shown ? ":/icons/eye-off.svg" : ":/icons/eye.svg"));
    });
    auto *row = new QHBoxLayout();
    row->addWidget(edit, 1);
    row->addWidget(btn);
    return row;
}

StoreConfigWidget::StoreConfigWidget(QWidget *parent) : QWidget(parent) {
    // Barra lateral de secciones: a la derecha solo se ve una, en vez de todo amontonado en una columna.
    auto *outer = new QVBoxLayout(this);
    auto *title = new QLabel("Configuración de la tienda");
    QFont f = title->font(); f.setBold(true); f.setPointSize(13); title->setFont(f);
    outer->addWidget(title);
    auto *body = new QHBoxLayout();
    body->setSpacing(18);
    auto *sections = new QListWidget();
    sections->setObjectName("subNav");
    sections->setFixedWidth(210);
    sections->setAccessibleName("Secciones de configuración");
    sections->setIconSize(QSize(20, 20));
    auto *pages = new QStackedWidget();
    body->addWidget(sections);
    body->addWidget(pages, 1);
    outer->addLayout(body, 1);
    connect(sections, &QListWidget::currentRowChanged, pages, &QStackedWidget::setCurrentIndex);

    // Cada sección desplazable: si la ventana es baja, las filas conservan su alto y aparece la barra.
    auto addPage = [&](const QString &icon, const QString &name) {
        auto *item = new QListWidgetItem(QIcon(":/icons/" + icon + ".svg"), name);
        // Alto fijo: si la lista se mide antes de aplicar el estilo, las filas salen encimadas.
        item->setSizeHint(QSize(0, 46));
        sections->addItem(item);
        auto *scroll = new QScrollArea();
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->viewport()->setAutoFillBackground(false); // mismo fondo que el resto de la ventana
        auto *content = new QWidget();
        content->setAutoFillBackground(false);
        scroll->setWidget(content);
        pages->addWidget(scroll);
        auto *page = new QVBoxLayout(content);
        page->setContentsMargins(0, 6, 14, 0); // aire para el título del grupo y la barra de desplazamiento
        page->setSpacing(14);
        return page;
    };
    QVBoxLayout *layout = addPage("building-store", "Tienda y ticket");

    auto *storeBox = new QGroupBox("Datos de la tienda");
    auto *form = spaced(new QFormLayout(storeBox));
    m_nameEdit = new QLineEdit();
    m_contactEdit = new QLineEdit();
    m_ticketDescEdit = new QTextEdit();
    m_ticketDescEdit->setMaximumHeight(80);
    m_ticketDescEdit->setPlaceholderText("Texto que aparece al pie de cada ticket (política de devoluciones, agradecimiento, etc.)");

    form->addRow("Nombre de la tienda:", m_nameEdit);
    form->addRow("Información de contacto:", m_contactEdit);
    form->addRow("Descripción del ticket:", m_ticketDescEdit);
    layout->addWidget(storeBox);

    auto *logoBox = new QGroupBox("Logo del ticket");
    auto *logoRow = new QVBoxLayout(logoBox);
    m_logoPreview = new QLabel("Sin logo");
    m_logoPreview->setFixedSize(150, 150);
    m_logoPreview->setStyleSheet("border: 1px dashed #c5cec8; border-radius: 8px; background: #fafbfa;");
    m_logoPreview->setAlignment(Qt::AlignCenter);
    auto *chooseLogoBtn = new QPushButton(QIcon(":/icons/photo.svg"), "Elegir logo (se mostrará en blanco y negro)");
    logoRow->addWidget(m_logoPreview);
    logoRow->addWidget(chooseLogoBtn);
    layout->addWidget(logoBox);
    connect(chooseLogoBtn, &QPushButton::clicked, this, &StoreConfigWidget::onChooseLogo);

    layout->addStretch();
    layout = addPage("send", "Telegram");

    // --- Telegram (solo admin) ---
    auto *telegramBox = new QGroupBox("Notificaciones por Telegram (solo administrador)");
    auto *telegramLayout = spaced(new QFormLayout(telegramBox));
    m_telegramEnabledCheck = new QCheckBox("Habilitar notificaciones por Telegram");
    m_telegramTokenEdit = new QLineEdit();
    m_telegramTokenEdit->setPlaceholderText("Token del bot (BotFather)");
    m_telegramChatIdEdit = new QLineEdit();
    m_telegramChatIdEdit->setPlaceholderText("Chat ID del administrador");
    auto *testBtn = new QPushButton(QIcon(":/icons/send.svg"), "Enviar mensaje de prueba");

    telegramLayout->addRow(m_telegramEnabledCheck);
    telegramLayout->addRow("Bot Token:", maskedRow(m_telegramTokenEdit));
    telegramLayout->addRow("Chat ID:", m_telegramChatIdEdit);
    telegramLayout->addRow(testBtn);
    layout->addWidget(telegramBox);
    connect(testBtn, &QPushButton::clicked, this, &StoreConfigWidget::onTestTelegram);

    layout->addStretch();
    layout = addPage("device-mobile", "Escáner de teléfono");

    // --- Escáner de teléfono: datos para la app EscanerPOS. El código va oculto hasta pedir verlo. ---
    auto *scannerBox = new QGroupBox("Escáner de teléfono (app EscanerPOS)");
    auto *scannerLayout = spaced(new QFormLayout(scannerBox));
    auto *ipLabel = new QLabel(ScannerServer::localIp());
    auto *portLabel = new QLabel(QString::number(ScannerServer::DefaultPort));
    for (QLabel *l : {ipLabel, portLabel}) l->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *keyEdit = new QLineEdit(ScannerServer::pairingKey());
    keyEdit->setReadOnly(true);
    scannerLayout->addRow("IP local:", ipLabel);
    scannerLayout->addRow("Puerto:", portLabel);
    scannerLayout->addRow("Código:", maskedRow(keyEdit));

    // Huella del certificado HTTPS: el teléfono solo acepta un POS con esta huella.
    QSslCertificate cert;
    QSslKey certKey;
    QString certError;
    const QString fp = TlsIdentity::load(QFileInfo(DatabaseManager::localPath()).path(), &cert, &certKey, &certError)
                           ? TlsIdentity::fingerprint(cert) : QString();
    QString fpShown = fp; // en bloques de 8 para que parta en renglones; el teléfono ignora los espacios
    for (int i = fpShown.size() - 8; i > 0; i -= 8) fpShown.insert(i, ' ');
    auto *fpLabel = new QLabel(fp.isEmpty() ? certError : fpShown);
    fpLabel->setWordWrap(true);
    fpLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    fpLabel->setStyleSheet("font-family: monospace;");
    scannerLayout->addRow("Huella:", fpLabel);

    // El QR lleva el código: oculto hasta pedirlo, como el campo de arriba.
    QUrlQuery qrQuery;
    qrQuery.addQueryItem("ip", ScannerServer::localIp());
    qrQuery.addQueryItem("port", QString::number(ScannerServer::DefaultPort));
    qrQuery.addQueryItem("k", ScannerServer::pairingKey());
    qrQuery.addQueryItem("fp", fp);
    const auto qr = qrcodegen::QrCode::encodeText(("openpos://escaner?" + qrQuery.toString(QUrl::FullyEncoded)).toUtf8().constData(),
                                                  qrcodegen::QrCode::Ecc::MEDIUM);
    const int border = 4, scale = 6, side = (qr.getSize() + 2 * border) * scale;
    QImage qrImage(side, side, QImage::Format_RGB32);
    qrImage.fill(Qt::white);
    QPainter painter(&qrImage);
    for (int y = 0; y < qr.getSize(); ++y)
        for (int x = 0; x < qr.getSize(); ++x)
            if (qr.getModule(x, y)) painter.fillRect((x + border) * scale, (y + border) * scale, scale, scale, Qt::black);
    painter.end();
    auto *qrLabel = new QLabel();
    qrLabel->setPixmap(QPixmap::fromImage(qrImage));
    qrLabel->setAccessibleName("Código QR para configurar la app del teléfono");
    qrLabel->setVisible(false);
    auto *qrBtn = new QPushButton("Mostrar código QR");
    qrBtn->setCheckable(true);
    qrBtn->setEnabled(!fp.isEmpty());
    connect(qrBtn, &QPushButton::toggled, qrLabel, [qrLabel, qrBtn](bool shown) {
        qrLabel->setVisible(shown);
        qrBtn->setText(shown ? "Ocultar código QR" : "Mostrar código QR");
    });
    scannerLayout->addRow(qrBtn);
    scannerLayout->addRow(qrLabel);
    auto *hint = new QLabel("En la app del teléfono: Configuración → Escanear código QR del POS. O escribe estos datos a mano. "
                            "Teléfono y computadora deben estar en la misma red wifi.");
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #5b6a62;");
    scannerLayout->addRow(hint);
    layout->addWidget(scannerBox);
    layout->addStretch();
    sections->setCurrentRow(0);

    // Fuera de las secciones: guarda todas a la vez.
    auto *saveBtn = new QPushButton(QIcon(":/icons/device-floppy-w.svg"), "Guardar configuración");
    saveBtn->setObjectName("primary");
    auto *saveRow = new QHBoxLayout();
    saveRow->addStretch();
    saveRow->addWidget(saveBtn);
    outer->addLayout(saveRow);
    connect(saveBtn, &QPushButton::clicked, this, &StoreConfigWidget::onSave);

    // Cargar valores actuales
    StoreConfig cfg = StoreConfigRepository::load();
    m_nameEdit->setText(cfg.storeName);
    m_contactEdit->setText(cfg.contactInfo);
    m_ticketDescEdit->setPlainText(cfg.ticketDescription);
    m_logoPath = cfg.logoPath;
    if (!cfg.logoPath.isEmpty()) {
        QImage img(cfg.logoPath);
        QImage bw = img.convertToFormat(QImage::Format_Grayscale8);
        m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    m_telegramEnabledCheck->setChecked(cfg.telegramEnabled);
    m_telegramTokenEdit->setText(cfg.telegramBotToken);
    m_telegramChatIdEdit->setText(cfg.telegramChatId);
}

void StoreConfigWidget::onChooseLogo() {
    QString path = QFileDialog::getOpenFileName(this, "Elegir logo", QString(), "Imágenes (*.png *.jpg *.jpeg *.bmp)");
    if (path.isEmpty()) return;
    m_logoPath = path;
    QImage img(path);
    QImage bw = img.convertToFormat(QImage::Format_Grayscale8);
    m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void StoreConfigWidget::onSave() {
    StoreConfig cfg;
    cfg.storeName = m_nameEdit->text().trimmed().isEmpty() ? "Mi Tienda" : m_nameEdit->text().trimmed();
    cfg.contactInfo = m_contactEdit->text().trimmed();
    cfg.ticketDescription = m_ticketDescEdit->toPlainText().trimmed();
    cfg.logoPath = m_logoPath;
    cfg.telegramEnabled = m_telegramEnabledCheck->isChecked();
    cfg.telegramBotToken = m_telegramTokenEdit->text().trimmed();
    cfg.telegramChatId = m_telegramChatIdEdit->text().trimmed();

    if (StoreConfigRepository::save(cfg)) {
        QMessageBox::information(this, "Guardado", "Configuración actualizada correctamente.");
    } else {
        QMessageBox::critical(this, "Error", "No se pudo guardar la configuración.");
    }
}

void StoreConfigWidget::onTestTelegram() {
    static TelegramService telegram;
    telegram.sendMessage(m_telegramTokenEdit->text().trimmed(),
                          m_telegramChatIdEdit->text().trimmed(),
                          "✅ Mensaje de prueba desde el POS.");
    QMessageBox::information(this, "Enviado", "Se envió el mensaje de prueba (revisa Telegram).");
}
