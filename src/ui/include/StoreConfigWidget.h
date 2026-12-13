#pragma once
#include <QWidget>

class QLineEdit;
class QTextEdit;
class QLabel;
class QCheckBox;

class StoreConfigWidget : public QWidget {
    Q_OBJECT
public:
    explicit StoreConfigWidget(QWidget *parent = nullptr);

private slots:
    void onSave();
    void onChooseLogo();
    void onTestTelegram();

private:
    QLineEdit *m_nameEdit;
    QLineEdit *m_contactEdit;
    QTextEdit *m_ticketDescEdit;
    QLabel *m_logoPreview;
    QString m_logoPath;

    QCheckBox *m_telegramEnabledCheck;
    QLineEdit *m_telegramTokenEdit;
    QLineEdit *m_telegramChatIdEdit;
};
