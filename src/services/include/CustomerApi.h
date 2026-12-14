#pragma once
#include "ScannerServer.h"

// Menú web de los clientes (modo restaurante), por HTTP sin cifrar en el wifi del local: no circula nada secreto.
// Cada mesa tiene una clave que va en su QR; sin ella no se ve ni se pide nada de esa mesa.
// Lo que pide el cliente no llega a cocina: el mesero lo confirma desde su teléfono.
//   GET  /img?code=                       foto de un producto activo
//   GET  /modelo?code=                    su modelo 3D (.glb), si "Platillos en 3D" está activado
//   GET  /personaje-foto?id=              foto de un personaje de "Adivina el personaje"
//   Las demás llevan mesa=<id>&k=<clave del QR>:
//   GET  /api/menu                        [{"code","title","price","category","description","img","model"}]
//   GET  /api/mesa                        la mesa: mesero, lo consumido, lo que espera atención, si ya calificó,
//                                         y qué juegos están activados ("games": {"truth","guess"})
//   GET  /api/mesero-foto                 foto del mesero de la mesa
//   GET  /api/retos                       {"verdad":[...],"reto":[...]} frases de Verdad o reto; vacía = las de fábrica
//   GET  /api/personajes                  [{"id","name"}] personajes con foto; vacío = los dibujados
//   POST /api/preorden                    cuerpo [{"code","qty","note"}]; el mesero la confirma
//   POST /api/servicio?tipo=&nota=        tipo: complementos, platos (retirar) o cuenta
//   POST /api/calificar                   cuerpo {"stars":1..5,"comment":"..."} (menos de 255 letras), una vez por visita
namespace CustomerApi {
ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body);
}
