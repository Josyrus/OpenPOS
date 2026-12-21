#pragma once
#include <QDialog>

class QLineEdit;
class QLabel;

class LoginWindow : public QDialog {
    Q_OBJECT
public:
    explicit LoginWindow(QWidget *parent = nullptr);

private slots:
    void onLoginClicked();

private:
    bool createAdmin();
    bool m_firstRun = false;
    QLineEdit *m_fullNameEdit = nullptr;
    QLineEdit *m_confirmEdit = nullptr;
    QLineEdit *m_userEdit;
    QLineEdit *m_passEdit;
    QLabel *m_errorLabel;
};
