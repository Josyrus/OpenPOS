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
    QLineEdit *m_userEdit;
    QLineEdit *m_passEdit;
    QLabel *m_errorLabel;
};
