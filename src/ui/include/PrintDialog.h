#pragma once
#include <QString>
#include <functional>

class QPrinter;
class QWidget;

// Ventana propia para imprimir: vista previa a un lado y, al otro, impresora (o PDF), copias y el botón Imprimir.
// [paint] dibuja el documento completo: se usa igual para la vista previa y para imprimir; false si no se pudo.
// [rollWidth]: para rollos, el ancho en mm; se puede cambiar solo para esta impresión y [paint] lo lee. Nulo: hojas o
// etiquetas, que se eligen por tamaño y se pueden girar. [kind] recuerda la última impresora de cada tipo de documento
// (QSettings print/<kind>). [fixedPaper]: el tamaño ya se eligió antes y lo pone [paint]; aquí no se pregunta.
// true si se imprimió (o se guardó el PDF).
bool showPrintDialog(QPrinter &printer, const QString &title, const QString &kind, int *rollWidth,
                     const std::function<bool(QPrinter &)> &paint, QWidget *parent, bool fixedPaper = false);
