#include "include/PrintDialog.h"
#include "../services/include/TicketPrinter.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QFileDialog>
#include <QFormLayout>
#include <QGraphicsView>
#include <QHBoxLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPageSize>
#include <QPrintPreviewWidget>
#include <QPrinter>
#include <QPrinterInfo>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>

// "50 x 30" o "50.5x30" en mm; inválido si no se entiende o no es una medida de papel razonable.
static QPageSize customPaper(const QString &text) {
    static const QRegularExpression re(R"(^\s*(\d+(?:[.,]\d+)?)\s*[x×*]\s*(\d+(?:[.,]\d+)?)\s*(?:mm)?\s*$)",
                                       QRegularExpression::CaseInsensitiveOption);
    const auto m = re.match(text);
    const double w = m.captured(1).replace(',', '.').toDouble(), h = m.captured(2).replace(',', '.').toDouble();
    if (w < 10 || h < 10 || w > 2000 || h > 2000) return {};
    return QPageSize(QSizeF(w, h), QPageSize::Millimeter, QString(), QPageSize::ExactMatch);
}

bool showPrintDialog(QPrinter &printer, const QString &title, const QString &kind, int *rollWidth,
                     const std::function<bool(QPrinter &)> &paint, QWidget *parent, bool fixedPaper) {
    const bool roll = rollWidth, paper = !roll && !fixedPaper;
    const QString key = "print/" + kind, customKey = key + "-mm"; // última medida propia, si se usó
    const QPageSize original = printer.pageLayout().pageSize();

    QDialog dlg(parent);
    dlg.setWindowTitle(title);
    auto *preview = new QPrintPreviewWidget(&printer);
    QObject::connect(preview, &QPrintPreviewWidget::paintRequested, &dlg, [&](QPrinter *p) { paint(*p); });
    if (!roll) {
        preview->fitInView();
    } else {
        preview->fitToWidth(); // un ticket largo se recorre
        // Barra siempre puesta: si el ticket casi cabe, ponerla lo encoge, ya no hace falta, se quita, crece... sin fin.
        for (auto *view : preview->findChildren<QGraphicsView *>()) view->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);
    }

    auto *printers = new QComboBox();
    printers->setObjectName("printers");
    // Las ya conocidas de inmediato; las que falten entran al terminar la búsqueda (abajo), sin hacer esperar.
    QStringList names = TicketPrinter::knownPrinters();
    if (const QString ready = printer.outputFormat() == QPrinter::NativeFormat ? printer.printerName() : QString(); !ready.isEmpty() && !names.contains(ready)) names << ready;
    for (const QString &name : std::as_const(names)) printers->addItem(name, name);
    printers->addItem(QObject::tr("print_save_as_pdf"), QString());
    bool chosen = false; // ya eligió o ya está imprimiendo: la búsqueda no le cambia la impresora
    // La última usada; si no, la predeterminada; si tampoco hay, la primera (vacío sería "Guardar como PDF").
    const QString last = QSettings().value(key, QPrinterInfo::defaultPrinterName()).toString();
    const auto usual = [&] { return last.isEmpty() && !QSettings().contains(key) ? 0 : qMax(0, printers->findData(last)); };
    printers->setCurrentIndex(usual());
    auto *copies = new QSpinBox();
    copies->setRange(1, 999);
    auto *sizes = new QComboBox();
    sizes->setObjectName("paperSize");
    auto *custom = new QLineEdit(QSettings().value(customKey).toString());
    custom->setObjectName("customPaper");
    custom->setPlaceholderText(QObject::tr("print_width_height_hint"));
    custom->setToolTip(custom->placeholderText());
    custom->setAccessibleName(custom->placeholderText());
    custom->setMinimumWidth(custom->fontMetrics().horizontalAdvance(custom->placeholderText()) + 24);
    auto *width = new QSpinBox();
    width->setObjectName("rollWidth");
    width->setRange(TicketPrinter::MinPaper, TicketPrinter::MaxPaper);
    width->setSuffix(QObject::tr("common_mm"));
    width->setAccessibleName(QObject::tr("common_paper_width"));
    auto *landscape = new QCheckBox(QObject::tr("print_rotate_paper"));
    auto *print = new QPushButton();
    print->setObjectName("primary");
    print->setDefault(true);
    auto *cancel = new QPushButton(QObject::tr("common_cancel"));

    auto *form = new QFormLayout();
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->addRow(QObject::tr("common_printer_label"), printers);
    form->addRow(QObject::tr("print_copies"), copies);
    if (!fixedPaper) form->addRow(paper ? QObject::tr("print_paper") : QObject::tr("common_paper_width"), sizes);
    if (paper) {
        form->addRow(custom);
        form->addRow(landscape);
        delete width;
    } else if (fixedPaper) {
        for (QWidget *w : {static_cast<QWidget *>(sizes), static_cast<QWidget *>(custom), static_cast<QWidget *>(width), static_cast<QWidget *>(landscape)}) delete w;
    } else {
        form->addRow(width);
        delete custom;
        delete landscape;
        for (int mm : {80, 58}) sizes->addItem(QObject::tr("print_millimeters").arg(mm), mm);
        sizes->addItem(QObject::tr("common_other_more"));
        width->setValue(*rollWidth);
        const int index = sizes->findData(*rollWidth);
        sizes->setCurrentIndex(index < 0 ? sizes->count() - 1 : index);
    }
    auto *side = new QVBoxLayout();
    side->addLayout(form);
    side->addStretch();
    side->addWidget(print);
    side->addWidget(cancel);
    auto *layout = new QHBoxLayout(&dlg);
    layout->addWidget(preview, 1);
    layout->addLayout(side);

    const auto usePaper = [&] {
        if (paper) {
            const bool other = !sizes->currentData().isValid(); // "Otro…"
            custom->setVisible(other);
            const QPageSize size = other ? customPaper(custom->text()) : sizes->currentData().value<QPageSize>();
            print->setEnabled(size.isValid());
            if (!size.isValid()) return; // a medio escribir: la vista previa se queda como estaba
            printer.setPageSize(size);
            printer.setPageOrientation(landscape->isChecked() ? QPageLayout::Landscape : QPageLayout::Portrait);
            printer.setFullPage(true);
        } else if (roll) {
            const bool other = !sizes->currentData().isValid();
            width->setVisible(other);
            *rollWidth = other ? width->value() : sizes->currentData().toInt();
        }
        preview->updatePreview();
    };
    const auto usePrinter = [&] {
        const QString name = printers->currentData().toString();
        if (name.isEmpty()) printer.setOutputFormat(QPrinter::PdfFormat);
        else printer.setPrinterName(name); // también quita el PDF; con setOutputFormat, Qt buscaría en la red (~1 s)
        copies->setEnabled(!name.isEmpty());
        print->setText(name.isEmpty() ? QObject::tr("print_save_pdf") : QObject::tr("common_print"));
        if (paper) { // los tamaños que ofrece esa impresora, además del propio del documento
            const QSignalBlocker block(sizes);
            const QString other = QObject::tr("common_other_more");
            const QString size = sizes->count() == 0 && !custom->text().isEmpty() ? other : sizes->currentText();
            sizes->clear();
            sizes->addItem(original.name(), QVariant::fromValue(original));
            if (!name.isEmpty())
                for (const QPageSize &s : QPrinterInfo::printerInfo(name).supportedPageSizes())
                    if (sizes->findText(s.name()) < 0) sizes->addItem(s.name(), QVariant::fromValue(s));
            sizes->addItem(other);
            sizes->setCurrentIndex(qMax(0, sizes->findText(size)));
        }
        usePaper();
    };
    QObject::connect(printers, &QComboBox::currentIndexChanged, &dlg, usePrinter);
    QObject::connect(printers, &QComboBox::activated, &dlg, [&] { chosen = true; });
    if (!fixedPaper) QObject::connect(sizes, &QComboBox::currentIndexChanged, &dlg, usePaper);
    if (roll) QObject::connect(width, &QSpinBox::valueChanged, &dlg, usePaper);
    if (paper) {
        QObject::connect(sizes, &QComboBox::activated, custom, [=] { if (custom->isVisible()) custom->setFocus(); });
        QObject::connect(custom, &QLineEdit::textChanged, &dlg, usePaper);
        QObject::connect(landscape, &QCheckBox::toggled, &dlg, usePaper);
    }
    QObject::connect(cancel, &QPushButton::clicked, &dlg, &QDialog::reject);
    QObject::connect(print, &QPushButton::clicked, &dlg, [&] {
        if (dlg.result() == QDialog::Accepted) return; // un segundo Enter en cola imprimiría dos veces
        chosen = true;
        const QString name = printers->currentData().toString();
        if (name.isEmpty()) {
            QString file = QFileDialog::getSaveFileName(&dlg, QObject::tr("print_save_as_pdf"), title + ".pdf", "PDF (*.pdf)");
            if (file.isEmpty()) return;
            printer.setOutputFileName(file);
        } else {
            printer.setCopyCount(copies->value());
        }
        if (!paint(printer)) { // la ventana sigue abierta para elegir otra
            QMessageBox::warning(&dlg, title, name.isEmpty() ? QObject::tr("print_pdf_could_not_saved")
                                                             : QObject::tr("print_could_not_print_check_connected").arg(name));
            return;
        }
        QSettings().setValue(key, name);
        if (paper) QSettings().setValue(customKey, sizes->currentData().isValid() ? QString() : custom->text());
        dlg.accept();
    });
    usePrinter();
    TicketPrinter::findPrinters(&dlg, [&](const QStringList &now) {
        const QString current = printers->currentData().toString();
        {
            const QSignalBlocker block(printers);
            for (int i = printers->count() - 2; i >= 0; --i) // la última es "Guardar como PDF"
                if (const QString name = printers->itemData(i).toString(); name != current && !now.contains(name)) printers->removeItem(i);
            for (const QString &name : now)
                if (printers->findData(name) < 0) printers->insertItem(printers->count() - 1, name, name);
        }
        if (!chosen && current.isEmpty()) printers->setCurrentIndex(usual()); // se abrió antes de conocer ninguna
    });
    print->setFocus(); // Enter imprime
    dlg.resize(760, 640);
    return dlg.exec() == QDialog::Accepted;
}
