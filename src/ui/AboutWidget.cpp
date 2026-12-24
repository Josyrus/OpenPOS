#include "include/AboutWidget.h"
#include <QFile>
#include <QFormLayout>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QPlainTextEdit>
#include <QVBoxLayout>

AboutWidget::AboutWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *aboutBox = new QGroupBox(QObject::tr("Acerca de OpenPOS"));
    auto *aboutLayout = new QVBoxLayout(aboutBox);
    auto *logo = new QLabel();
    logo->setPixmap(QIcon(":/icon.svg").pixmap(72, 72));
    logo->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(logo);
    auto *title = new QLabel(QString("OpenPOS ") + OPENPOS_VERSION);
    title->setObjectName("pageTitle");
    title->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(title);
    auto *about = new QLabel(QObject::tr("Punto de venta gratuito para tiendas y restaurantes.\nSoftware libre con licencia GPL v3 o posterior."));
    about->setObjectName("hint");
    about->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(about);

    auto *links = new QFormLayout();
    const auto addLink = [links](const QString &name, const QString &address) {
        auto *link = new QLabel(QString("<a href=\"https://%1\">%1</a>").arg(address));
        link->setTextInteractionFlags(Qt::TextBrowserInteraction); // también con Tab y Enter
        link->setOpenExternalLinks(true);
        links->addRow(name, link);
    };
    addLink(QObject::tr("Página web:"), "josyrus.github.io/OpenPOS-Page");
    addLink(QObject::tr("Código en GitHub:"), "github.com/Josyrus/OpenPOS");
    addLink(QObject::tr("App de Android:"), "github.com/Josyrus/OpenPOS-app");
    // Al publicarse: addLink("F-Droid:", "f-droid.org/packages/com.josyrus.openpos")
    links->addRow("F-Droid:", new QLabel(QObject::tr("Próximamente")));
    addLink(QObject::tr("Autor (josyrus):"), "github.com/Josyrus");
    aboutLayout->addLayout(links);
    layout->addWidget(aboutBox);

    auto *creditsBox = new QGroupBox(QObject::tr("Créditos"));
    auto *creditsLayout = new QVBoxLayout(creditsBox);
    QFile file(":/CREDITOS.txt");
    auto *credits = new QPlainTextEdit(file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString());
    credits->setReadOnly(true);
    credits->setMinimumHeight(260);
    credits->setAccessibleName(creditsBox->title());
    creditsLayout->addWidget(credits);
    layout->addWidget(creditsBox, 1);
}

// QLabel fija el color del enlace al recibir el texto: se vuelve a poner por si cambió el tema en otra sección.
void AboutWidget::showEvent(QShowEvent *event) {
    QWidget::showEvent(event);
    for (QLabel *label : findChildren<QLabel *>()) {
        if (!label->openExternalLinks()) continue;
        const QString text = label->text();
        label->clear(); // con el mismo texto, setText no hace nada
        label->setText(text);
    }
}
