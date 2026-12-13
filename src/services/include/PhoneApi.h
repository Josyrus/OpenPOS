#pragma once
#include "ScannerServer.h"

// Lo que la app del teléfono hace además de mandar códigos a Ventas.
// El teléfono inicia sesión con su usuario del POS, y solo puede actuar si es el mismo que tiene la sesión
// abierta en esta computadora: así nadie escanea, devuelve o suma inventario a nombre de otro.
// Todas las rutas (salvo /login) llevan t=<token de /login>.
//   POST /login                  cuerpo user=&pass= (formulario); responde {"token","user"}
//   POST /logout                 olvida el token
//   GET  /session                {"user"} si coincide con la sesión de la computadora
//   GET  /product?code=          datos del producto (JSON)
//   POST /stock?code=&qty=       suma existencias y deja registro (cualquier rol)
//   POST /return?code=&qty=&reason=&sale=   devolución, igual que la pantalla Devoluciones
//   POST /photo?code=            cuerpo = imagen; solo gerente o admin
namespace PhoneApi {
// Antes de cualquier ruta: 401 sin sesión válida, 409 si quien está en la computadora es otra persona.
std::optional<ScannerServer::Reply> guard(const QString &path, const QUrlQuery &query);
ScannerServer::Reply handle(const QString &method, const QString &path, const QUrlQuery &query, const QByteArray &body);
}
