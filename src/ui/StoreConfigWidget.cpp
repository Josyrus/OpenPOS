#include "include/StoreConfigWidget.h"
#include "../services/include/TicketPrinter.h"
#include "include/CharactersWidget.h"
#include "include/PromptsWidget.h"
#include "../database/include/StoreConfigRepository.h"
#include "../services/include/TelegramService.h"
#include <QVBoxLayout>
#include <QFormLayout>
#include <QLineEdit>
#include <QTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QPixmap>
#include <QImage>
#include <QPlainTextEdit>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QCoreApplication>
#include <QApplication>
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
#include "include/Theme.h"

// Formulario con aire entre etiquetas y campos (el espaciado por defecto queda apretado).
static QFormLayout *spaced(QFormLayout *form) {
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    return form;
}

// Campo secreto: oculto con puntos hasta tocar "Mostrar".
static QHBoxLayout *maskedRow(QLineEdit *edit) {
    edit->setEchoMode(QLineEdit::Password);
    auto *btn = new QPushButton(Theme::icon("eye"), "Mostrar");
    btn->setCheckable(true);
    QObject::connect(btn, &QPushButton::toggled, edit, [edit, btn](bool shown) {
        edit->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
        btn->setText(shown ? "Ocultar" : "Mostrar");
        btn->setIcon(Theme::icon(shown ? "eye-off" : "eye"));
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
        auto *item = new QListWidgetItem(Theme::icon(icon), name);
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
    m_typeCombo = new QComboBox();
    m_typeCombo->addItem(Theme::icon("building-store"), "Tienda", false);
    m_typeCombo->addItem(Theme::icon("tools-kitchen"), "Restaurante: mesas, meseros y comandas a cocina", true);
    m_typeCombo->setToolTip("Se aplica al volver a iniciar sesión");
    form->addRow("Tipo de negocio:", m_typeCombo);

    // Tema de toda la app: por computadora, se ve al momento sin guardar.
    auto *themeCombo = new QComboBox();
    for (const QString &name : Theme::names()) {
        QPixmap swatch(16, 16);
        swatch.fill(Theme::color("accent", name));
        themeCombo->addItem(QIcon(swatch), name);
    }
    themeCombo->setCurrentText(Theme::current());
    connect(themeCombo, &QComboBox::currentTextChanged, this, &Theme::apply);
    auto *darkCheck = new QCheckBox("Modo oscuro");
    darkCheck->setChecked(Theme::dark());
    connect(darkCheck, &QCheckBox::toggled, this, &Theme::setDark);
    auto *themeRow = new QHBoxLayout();
    themeRow->addWidget(themeCombo, 1);
    themeRow->addWidget(darkCheck);
    form->addRow("Tema:", themeRow);
    m_wifiSsidEdit = new QLineEdit();
    m_wifiSsidEdit->setPlaceholderText("Nombre del hotspot donde los clientes ven el menú");
    m_wifiPasswordEdit = new QLineEdit();
    m_wifiPasswordEdit->setPlaceholderText("Contraseña WPA del hotspot (se imprime en el QR de cada mesa)");
    form->addRow("Wifi de clientes:", m_wifiSsidEdit);
    form->addRow("Contraseña del wifi:", maskedRow(m_wifiPasswordEdit));
    m_menu3dCheck = new QCheckBox("Platillos en 3D (los que tengan modelo, en Productos)");
    m_gameTruthCheck = new QCheckBox("Verdad o reto");
    m_gameGuessCheck = new QCheckBox("Adivina el personaje (cada quien en su teléfono)");
    m_menuDesignCombo = new QComboBox();
    m_menuDesignCombo->setAccessibleName("Diseño del menú de clientes");
    const QStringList designNames{"Clásico (verde, como el POS)", "Elegante (azul marino y dorado)", "Dibujado (crema y azul, a mano)",
                                  "Barra oscura (carbón y rojo)", "Naranja y negro"};
    for (int i = 0; i < StoreConfig::MenuDesigns.size(); ++i) m_menuDesignCombo->addItem(designNames[i], StoreConfig::MenuDesigns[i]);
    form->addRow("Diseño del menú:", m_menuDesignCombo);
    form->addRow("Menú de clientes:", m_menu3dCheck);
    form->addRow("Juegos:", m_gameTruthCheck);
    form->addRow("", m_gameGuessCheck);
    layout->addWidget(storeBox);

    auto *logoBox = new QGroupBox("Logo del ticket");
    auto *logoRow = new QVBoxLayout(logoBox);
    m_logoPreview = new QLabel("Sin logo");
    m_logoPreview->setFixedSize(150, 150);
    m_logoPreview->setObjectName("imagePreview");
    m_logoPreview->setAlignment(Qt::AlignCenter);
    auto *chooseLogoBtn = new QPushButton(Theme::icon("photo"), "Elegir logo (se mostrará en blanco y negro)");
    m_logoPlaceCombo = new QComboBox();
    m_logoPlaceCombo->setAccessibleName("Lugar del logo en el ticket");
    m_logoPlaceCombo->addItem("Arriba, centrado", false);
    m_logoPlaceCombo->addItem("En la esquina, junto al nombre (más chico)", true);
    logoRow->addWidget(m_logoPreview);
    logoRow->addWidget(chooseLogoBtn);
    logoRow->addWidget(m_logoPlaceCombo);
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
    auto *testBtn = new QPushButton(Theme::icon("send"), "Enviar mensaje de prueba");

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
    hint->setObjectName("hint");
    scannerLayout->addRow(hint);
    layout->addWidget(scannerBox);
    layout->addStretch();

    // --- Actualizar: corre scripts/update.cmake (respalda la base, baja la versión nueva y recompila). ---
    if (StoreConfigRepository::load().restaurant) { // se aplica al volver a iniciar sesión, como el resto del modo
        layout = addPage("users", "Personajes del juego");
        layout->addWidget(new CharactersWidget(), 1);
        layout = addPage("file-text", "Verdad o reto");
        layout->addWidget(new PromptsWidget(), 1);
    }

    layout = addPage("refresh", "Actualizar");
    auto *updateBox = new QGroupBox("Actualizar OpenPOS");
    auto *updateLayout = new QVBoxLayout(updateBox);
    const QString script = QStringLiteral(OPENPOS_SOURCE_DIR "/scripts/update.cmake");
    auto *updateHint = new QLabel("Versión instalada: " OPENPOS_VERSION "\n" + (QFile::exists(script)
        ? "Baja la última versión desde " + QDir::toNativeSeparators(QStringLiteral(OPENPOS_SOURCE_DIR))
              + " y la compila. Antes respalda la base en uso en la carpeta backups. Puede tardar unos minutos."
        : "No se encontró " + script + ": esta copia de OpenPOS no se compiló desde un clon del repo."));
    updateHint->setWordWrap(true);
    updateHint->setObjectName("hint");
    auto *updateBtn = new QPushButton(Theme::icon("refresh"), "Buscar y aplicar actualización");
    updateBtn->setEnabled(QFile::exists(script));
    auto *updateLog = new QPlainTextEdit();
    updateLog->setReadOnly(true);
    updateLog->setMinimumHeight(260);
    updateLog->setAccessibleName("Avance de la actualización");
    updateLog->setStyleSheet("font-family: monospace;");
    updateLayout->addWidget(updateHint);
    updateLayout->addWidget(updateBtn, 0, Qt::AlignLeft);
    updateLayout->addWidget(updateLog);
    layout->addWidget(updateBox);
    layout->addStretch();
    connect(updateBtn, &QPushButton::clicked, this, [this, script, updateBtn, updateLog] {
        // Antes de correrlo: en Windows el script renombra este .exe, y el nuevo queda con el nombre original.
        const QString exe = QCoreApplication::applicationFilePath();
        updateBtn->setEnabled(false);
        updateLog->clear();
        auto *proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        connect(proc, &QProcess::readyRead, updateLog, [proc, updateLog] {
            updateLog->moveCursor(QTextCursor::End);
            updateLog->insertPlainText(QString::fromLocal8Bit(proc->readAll()));
            updateLog->ensureCursorVisible();
        });
        connect(proc, &QProcess::errorOccurred, this, [proc, updateBtn, updateLog](QProcess::ProcessError e) {
            if (e != QProcess::FailedToStart) return;
            updateLog->appendPlainText("No se pudo ejecutar cmake: " + proc->errorString());
            updateBtn->setEnabled(true);
            proc->deleteLater();
        });
        connect(proc, &QProcess::finished, this, [this, proc, exe, updateBtn, updateLog](int code, QProcess::ExitStatus status) {
            proc->deleteLater();
            updateBtn->setEnabled(true);
            if (status != QProcess::NormalExit || code != 0) {
                QMessageBox::warning(this, "Actualizar", "La actualización no se completó. El detalle está en el recuadro.");
                return;
            }
            if (!updateLog->toPlainText().contains("Actualizado a:")) return; // ya estaba en la última versión
            if (QMessageBox::question(this, "Actualizar",
                    "Listo. ¿Reiniciar OpenPOS ahora para usar la versión nueva?\n"
                    "Si hay un ticket abierto en Ventas, se descarta.") != QMessageBox::Yes)
                return;
            if (QProcess::startDetached(exe, {})) qApp->quit();
            else QMessageBox::warning(this, "Actualizar", "No se pudo abrir la versión nueva: ciérrala y ábrela a mano.");
        });
#ifdef Q_OS_WIN
        // Instalado con el instalador (MSYS2): compilador, ninja y git no están en el PATH de una app abierta
        // desde un acceso directo. Viven junto a cmake (ucrt64/bin) y en usr/bin; en otras instalaciones no existen y no estorban.
        const QString bin = QFileInfo(QStringLiteral(OPENPOS_CMAKE)).absolutePath();
        QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
        env.insert("PATH", QDir::toNativeSeparators(bin + ";" + bin + "/../../usr/bin;") + env.value("PATH"));
        proc->setProcessEnvironment(env);
#endif
        proc->start(QStringLiteral(OPENPOS_CMAKE), {"-P", script});
    });

    sections->setCurrentRow(0);

    // Fuera de las secciones: guarda todas a la vez.
    auto *saveBtn = new QPushButton(Theme::icon("device-floppy-w"), "Guardar configuración");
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
    m_logoPlaceCombo->setCurrentIndex(cfg.logoCorner ? 1 : 0);
    m_typeCombo->setCurrentIndex(cfg.restaurant ? 1 : 0);
    m_wifiSsidEdit->setText(cfg.wifiSsid);
    m_wifiPasswordEdit->setText(cfg.wifiPassword);
    m_menu3dCheck->setChecked(cfg.menu3d);
    m_menuDesignCombo->setCurrentIndex(qMax(0, m_menuDesignCombo->findData(cfg.menuDesign)));
    m_gameTruthCheck->setChecked(cfg.gameTruth);
    m_gameGuessCheck->setChecked(cfg.gameGuess);
    if (const QImage bw = TicketPrinter::logo(cfg.logoPath); !bw.isNull()) {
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
    const QImage bw = TicketPrinter::logo(path);
    m_logoPreview->setPixmap(QPixmap::fromImage(bw).scaled(150, 150, Qt::KeepAspectRatio, Qt::SmoothTransformation));
}

void StoreConfigWidget::onSave() {
    StoreConfig cfg;
    cfg.storeName = m_nameEdit->text().trimmed().isEmpty() ? "Mi Tienda" : m_nameEdit->text().trimmed();
    cfg.contactInfo = m_contactEdit->text().trimmed();
    cfg.ticketDescription = m_ticketDescEdit->toPlainText().trimmed();
    cfg.logoPath = m_logoPath;
    cfg.logoCorner = m_logoPlaceCombo->currentData().toBool();
    cfg.restaurant = m_typeCombo->currentData().toBool();
    cfg.wifiSsid = m_wifiSsidEdit->text().trimmed();
    cfg.wifiPassword = m_wifiPasswordEdit->text();
    cfg.menu3d = m_menu3dCheck->isChecked();
    cfg.menuDesign = m_menuDesignCombo->currentData().toString();
    cfg.gameTruth = m_gameTruthCheck->isChecked();
    cfg.gameGuess = m_gameGuessCheck->isChecked();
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
