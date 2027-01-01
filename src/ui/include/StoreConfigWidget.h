#pragma once
#include <functional>
#include <QHash>
#include <QWidget>

class QLineEdit;
class QTextEdit;
class QLabel;
class QCheckBox;
class QComboBox;
class QSpinBox;
class QPushButton;
class QTimer;
class QFormLayout;
class QGroupBox;
class QHBoxLayout;
class QVBoxLayout;
class QListWidget;
struct StoreConfig;

class StoreConfigWidget : public QWidget {
    Q_OBJECT
public:
    explicit StoreConfigWidget(QWidget *parent = nullptr);

signals:
    void saved();
    void productsFileChosen(const QString &csv); // de otro programa: MainWindow lo abre en Productos
    void navMoved(); // las secciones pasan arriba o a un lado

protected:
    bool eventFilter(QObject *obj, QEvent *event) override; // busca impresoras al verse su sección
    void hideEvent(QHideEvent *event) override;
    void showEvent(QShowEvent *event) override;

private slots:
    void onSave();
    void onChooseLogo();
    void onPreviewTicket();
    void onTestTelegram();

private:
    bool confirmLeaveTables();
    StoreConfig formConfig() const; // lo que hay escrito, guardado o no
    QLineEdit *m_nameEdit;
    QLineEdit *m_taxIdEdit;
    QLineEdit *m_addressEdit;
    QLineEdit *m_contactEdit;
    QTextEdit *m_ticketDescEdit;
    QLabel *m_logoPreview;
    QComboBox *m_typeCombo;
    QLineEdit *m_wifiSsidEdit;
    QLineEdit *m_wifiPasswordEdit;
    QLineEdit *m_transferInfoEdit;
    QLineEdit *m_transferHolderEdit;
    QLineEdit *m_transferBankEdit;
    QLabel *m_codiPreview;
    QString m_codiPayload;
    void setCodiPayload(const QString &payload); // vacío = sin QR
    // Menú digital del modo tienda: categorías marcadas = las que salen; ninguna = apagado.
    QGroupBox *m_menuBox;
    QListWidget *m_menuCategories;
    QCheckBox *m_menuCheck;
    QWidget *m_menuOptions;
    QStringList m_menuBefore; // las marcadas al apagarlo, por si se vuelve a encender
    QPushButton *m_wifiBtn;
    bool useCurrentWifi();
    QPushButton *m_menuQrBtn;
    QFormLayout *m_storeForm;
    QHBoxLayout *m_wifiPassRow;
    QGroupBox *m_barBox;          // comanda de barra: categorías que se preparan
    QListWidget *m_prepCategories;
    QGroupBox *m_barPrinterBox;
    QGroupBox *m_kitchenPrinterBox;
    QComboBox *m_kitchenPrinterCombo; // por computadora
    QComboBox *m_labelPrinterCombo;
    QComboBox *m_cardPrinterCombo;
    QComboBox *m_barPrinterCombo; // por computadora
    void updateMenuRows(); // qué campos del menú se ven según el tipo de negocio
    void printMenuQr();
    QPushButton *m_firewallBtn;
    void openPorts(); // en el firewall
    // Corre command como administrador y al terminar llama a done con su código de salida (0 = bien, -1 = no arrancó) y lo que
    // escribió. Con contraseña si el escritorio no tiene con qué pedirla.
    void runAsAdmin(QPushButton *button, const QString &title, const std::pair<QString, QStringList> &command,
                    const std::function<void(int code, const QString &output)> &done, const QString &password = {});
    QCheckBox *m_tableMenuCheck;
    QCheckBox *m_menu3dCheck;
    QComboBox *m_menuDesignCombo;
    QCheckBox *m_gameTruthCheck;
    QCheckBox *m_gameGuessCheck;
    QCheckBox *m_paymentCopyCheck;
    // Terminal Mercado Pago Point, por computadora: se guarda al elegirla, no con el autoguardado.
    QLineEdit *m_pointTokenEdit;
    QComboBox *m_pointCombo;
    void findPointTerminals();
    void choosePointTerminal();
    void addDisplayOptions(QVBoxLayout *layout); // pantalla del cliente, por computadora
    void addStoreData(QVBoxLayout *layout);
    QCheckBox *m_blindCutCheck;
    QSpinBox *m_returnDaysSpin;
    QCheckBox *m_notifyReturnsCheck;
    QHash<QString, QCheckBox *> m_telegramChecks; // por clave de StoreConfig::TelegramEvents; marcada = se avisa
    QHash<QString, QCheckBox *> m_sectionChecks; // por clave de StoreConfig::Sections; marcada = se muestra
    QString m_logoPath;
    QComboBox *m_logoPlaceCombo;
    void fillPrinters(const QStringList &names);
    QComboBox *m_printerCombo;
    void fillScalePorts();
    QComboBox *m_scalePortCombo;
    QLabel *m_scalePermission; // Linux: falta permiso para los puertos serie
    QPushButton *m_scaleGrantBtn;
    void grantScalePermission();

    QCheckBox *m_telegramEnabledCheck;
    QLineEdit *m_telegramTokenEdit;
    QLineEdit *m_telegramChatIdEdit;

    QTimer *m_autoSave;
    QLabel *m_saveStatus;
};
