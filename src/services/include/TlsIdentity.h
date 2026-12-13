#pragma once
#include <QSslCertificate>
#include <QSslKey>

// Certificado propio del POS para que el teléfono hable por HTTPS sin pagar a una autoridad certificadora:
// el teléfono no confía en una autoridad sino en la huella de este certificado, que toma del código QR.
namespace TlsIdentity {
// Lee scanner-cert.pem y scanner-key.pem de dir; la primera vez los crea (EC P-256). false y *error si falla.
bool load(const QString &dir, QSslCertificate *cert, QSslKey *key, QString *error);
// Crea un certificado autofirmado nuevo (EC P-256) con su llave, en PEM. También lo usa ServerEncryption.
bool generate(QByteArray *certPem, QByteArray *keyPem);
// SHA-256 del certificado en hex minúscula: lo que el teléfono compara en cada conexión.
QString fingerprint(const QSslCertificate &cert);
}
