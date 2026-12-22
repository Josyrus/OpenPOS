#pragma once
#include <QHash>
#include <QWidget>

class QLineEdit;
class QTextEdit;
class QLabel;
class QCheckBox;
class QComboBox;
class QSpinBox;
class QTimer;

class StoreConfigWidget : public QWidget {
    Q_OBJECT
public:
    explicit StoreConfigWidget(QWidget *parent = nullptr);

protected:
    void showEvent(QShowEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private slots:
    void onSave();
    void onChooseLogo();
    void onTestTelegram();

private:
    QLineEdit *m_nameEdit;
    QLineEdit *m_contactEdit;
    QTextEdit *m_ticketDescEdit;
    QLabel *m_logoPreview;
    QComboBox *m_typeCombo;
    QLineEdit *m_wifiSsidEdit;
    QLineEdit *m_wifiPasswordEdit;
    QLineEdit *m_transferInfoEdit;
    QLabel *m_codiPreview;
    QString m_codiPayload;
    void setCodiPayload(const QString &payload); // vacío = sin QR
    QCheckBox *m_menu3dCheck;
    QComboBox *m_menuDesignCombo;
    QCheckBox *m_gameTruthCheck;
    QCheckBox *m_gameGuessCheck;
    QCheckBox *m_blindCutCheck;
    QSpinBox *m_returnDaysSpin;
    QCheckBox *m_notifyReturnsCheck;
    QHash<QString, QCheckBox *> m_sectionChecks; // por clave de StoreConfig::Sections; marcada = se muestra
    QString m_logoPath;
    QComboBox *m_logoPlaceCombo;
    QComboBox *m_printerCombo;

    QCheckBox *m_telegramEnabledCheck;
    QLineEdit *m_telegramTokenEdit;
    QLineEdit *m_telegramChatIdEdit;

    QTimer *m_autoSave;
    QLabel *m_saveStatus;
};
