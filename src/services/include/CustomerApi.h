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
//   POST /api/preorden                    cuerpo [{"code","qty","note","diner"}]; el mesero la confirma.
//                                         diner: quién la pidió (nombre del teléfono); en caja se cobra por separado
//   POST /api/servicio?tipo=&nota=        tipo: complementos, platos (retirar) o cuenta
//   POST /api/nombre?de=&a=               el teléfono cambió su nombre para la cuenta: lo que falta cobrar pasa al nuevo
//   POST /api/cliente?numero=&tel=&diner= se identifica con su número de cliente (no el id) y los últimos 4 dígitos de su teléfono: queda en la visita y en el ticket;
//                                         5 fallos en una mesa: 429 durante 30 segundos;
//                                         sin mesero aún, se guarda en la mesa; si ese teléfono dejó pedido en espera,
//                                         al abrirla le llega al mesero para confirmarlo ("customerPending" en /api/mesa)
//   POST /api/calificar                   cuerpo {"stars":1..5,"comment":"..."} (menos de 255 letras), una vez por visita;
//                                         ya cobrada, hasta 15 min después de pedir la cuenta y con v=<visitKey>,
//                                         el código que /api/mesa le dio a ese navegador con la mesa abierta
namespace CustomerApi {
ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body);
}
