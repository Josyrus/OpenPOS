#pragma once
#include <Qt>

class QPixmap;
class QRect;
class QWidget;

// Animaciones (Configuración → Apariencia, por computadora). Se anima una foto de la pantalla puesta encima: lo de abajo ya cambió
// y ya se puede usar, así que nunca hacen esperar al cajero.
namespace Motion {
bool enabled();
void setEnabled(bool on);
void fade(QWidget *widget);              // llamar justo antes de cambiar su contenido: lo de antes se desvanece sobre lo nuevo
void appear(QWidget *window);            // una ventana que se abre: su contenido aparece poco a poco
void setOpen(QWidget *panel, bool open, Qt::Edge from); // muestra u oculta un panel, que entra y sale por ese lado
// Una imagen salta de un lugar a otro de la misma ventana, haciéndose chica. Puede haber varias a la vez.
void fly(const QPixmap &image, QWidget *from, const QRect &fromRect, QWidget *to, const QRect &toRect);
} // namespace Motion
