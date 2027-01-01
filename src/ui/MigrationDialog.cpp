#include "include/MigrationDialog.h"
#include "../database/include/ProductRepository.h"
#include "../database/include/SaleRepository.h"
#include "../services/include/SessionManager.h"
#include "../services/include/SoftRestaurant.h"
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QTabWidget>
#include <QVBoxLayout>

QString chooseMigrationFile(QWidget *parent) {
    QDialog dlg(parent);
    dlg.setWindowTitle(QObject::tr("migrate_title"));
    dlg.setFixedWidth(620);
    auto *layout = new QVBoxLayout(&dlg);
    layout->setSpacing(12);
    const auto addText = [](QVBoxLayout *to, const QString &text) {
        auto *label = new QLabel(text);
        label->setTextFormat(Qt::RichText);
        label->setWordWrap(true);
        to->addWidget(label);
        return label;
    };
    addText(layout, QObject::tr("migrate_brief"))->setObjectName("cardTitle");
    auto *tabs = new QTabWidget();
    tabs->setUsesScrollButtons(false); // son dos: siempre a la vista
    // Un paso por renglón.
    for (const auto &[program, steps] : {std::pair{QStringLiteral("eleventa"), QObject::tr("migrate_eleventa_steps") + "\n" + QObject::tr("migrate_excel_steps")},
                                         std::pair{QStringLiteral("Soft Restaurant"), QObject::tr("migrate_soft_steps")}}) {
        auto *page = new QWidget();
        auto *box = new QVBoxLayout(page);
        addText(box, "<ol><li style='margin-bottom:8px'>" + QString(steps).replace("\n", "</li><li style='margin-bottom:8px'>") + "</li></ol>");
        box->addStretch();
        tabs->addTab(page, program);
    }
    layout->addWidget(tabs);
    addText(layout, QObject::tr("migrate_only_products"))->setObjectName("hint");

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto *choose = buttons->addButton(QObject::tr("migrate_choose_file"), QDialogButtonBox::ActionRole);
    choose->setObjectName("primary");
    choose->setDefault(true);
    layout->addWidget(buttons);
    choose->setFocus();
    QString path;
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(choose, &QPushButton::clicked, &dlg, [&] {
        path = QFileDialog::getOpenFileName(&dlg, QObject::tr("products_import_products"), QString(), QObject::tr("migrate_file_types"));
        if (!path.isEmpty()) dlg.accept(); // canceló: siguen a la vista los pasos
    });
    dlg.exec();
    return path;
}

bool importSoftSales(QWidget *parent, const QString &path) {
    const QString title = QObject::tr("migrate_title");
    SoftRestaurant::Tables tables;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QString error = SoftRestaurant::read(path, tables);
    QApplication::restoreOverrideCursor();
    if (!error.isEmpty()) {
        QMessageBox::warning(parent, title, error);
        return true;
    }
    if (!SoftRestaurant::hasSales(tables)) return false;

    QHash<QString, Product> products;
    for (const Product &p : ProductRepository::all(false)) products.insert(p.barcode, p);
    int skipped = 0;
    QSet<QString> unknown;
    QVector<Sale> sales = SoftRestaurant::sales(tables, products, &skipped, &unknown);
    if (sales.isEmpty()) {
        QMessageBox::information(parent, title, QObject::tr("migrate_sales_none").arg(skipped));
        return true;
    }
    double total = 0;
    QDateTime first = sales.first().timestamp, last = first;
    for (Sale &s : sales) {
        s.userId = SessionManager::instance().currentUser().id;
        total += s.total();
        first = qMin(first, s.timestamp);
        last = qMax(last, s.timestamp);
    }
    const QLocale locale;
    QString text = QObject::tr("migrate_sales_confirm").arg(sales.size())
                       .arg(locale.toString(first.date(), QLocale::ShortFormat), locale.toString(last.date(), QLocale::ShortFormat),
                            QString::number(total, 'f', 2)).arg(skipped);
    if (!unknown.isEmpty()) text += "\n\n" + QObject::tr("migrate_sales_unknown").arg(unknown.size());
    if (QMessageBox::question(parent, title, text) != QMessageBox::Yes) return true;

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const int added = SaleRepository::importHistory(sales, &error);
    QApplication::restoreOverrideCursor();
    if (added < 0) QMessageBox::critical(parent, title, QObject::tr("migrate_sales_failed").arg(error));
    else QMessageBox::information(parent, title, QObject::tr("migrate_sales_done").arg(added).arg(sales.size() - added));
    return true;
}
