#include "include/AboutWidget.h"
#include "include/WhatsNew.h"
#include <QEvent>
#include <QFile>
#include <QApplication>
#include <QFormLayout>
#include <QGroupBox>
#include <QIcon>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

AboutWidget::AboutWidget(QWidget *parent) : QWidget(parent) {
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(14);

    auto *aboutBox = new QGroupBox(QObject::tr("about_about_openpos"));
    auto *aboutLayout = new QVBoxLayout(aboutBox);
    m_logo = new QLabel();
    m_logo->setPixmap(qApp->windowIcon().pixmap(72, 72)); // Theme::apply lo pinta con el acento
    m_logo->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(m_logo);
    auto *title = new QLabel(QString("OpenPOS ") + OPENPOS_VERSION);
    title->setObjectName("pageTitle");
    title->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(title);
    auto *about = new QLabel(QObject::tr("about_free_point_sale_shops_restaurants"));
    about->setObjectName("hint");
    about->setAlignment(Qt::AlignCenter);
    aboutLayout->addWidget(about);
    auto *news = new QPushButton(QObject::tr("whatsnew_view"));
    connect(news, &QPushButton::clicked, this, [this] { WhatsNew::showAll(this); });
    aboutLayout->addWidget(news, 0, Qt::AlignCenter);

    auto *links = new QFormLayout();
    const auto addLink = [links](const QString &name, const QString &address) {
        auto *link = new QLabel(QString("<a href=\"https://%1\">%1</a>").arg(address));
        link->setTextInteractionFlags(Qt::TextBrowserInteraction); // también con Tab y Enter
        link->setOpenExternalLinks(true);
        links->addRow(name, link);
    };
    addLink(QObject::tr("about_website"), "josyrus.github.io/OpenPOS-Page");
    addLink(QObject::tr("about_code_github"), "github.com/Josyrus/OpenPOS");
    addLink(QObject::tr("about_android_app"), "github.com/Josyrus/OpenPOS-app");
    // Al publicarse: addLink("F-Droid:", "f-droid.org/packages/com.josyrus.openpos")
    links->addRow("F-Droid:", new QLabel(QObject::tr("settings_about_soon")));
    addLink(QObject::tr("about_author_josyrus"), "github.com/Josyrus");
    aboutLayout->addLayout(links);
    layout->addWidget(aboutBox);

    auto *creditsBox = new QGroupBox(QObject::tr("settings_about_credits"));
    auto *creditsLayout = new QVBoxLayout(creditsBox);
    QFile file(":/CREDITOS.txt");
    auto *credits = new QPlainTextEdit(file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll()) : QString());
    credits->setReadOnly(true);
    credits->setMinimumHeight(260);
    credits->setAccessibleName(creditsBox->title());
    creditsLayout->addWidget(credits);
    layout->addWidget(creditsBox, 1);
}

void AboutWidget::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::StyleChange && m_logo) m_logo->setPixmap(qApp->windowIcon().pixmap(72, 72));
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
