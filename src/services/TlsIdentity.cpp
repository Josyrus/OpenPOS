#include "include/TlsIdentity.h"
#include <QFile>
#include <QCryptographicHash>
#include <functional>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/bn.h>

namespace TlsIdentity {

static QByteArray toPem(const std::function<int(BIO *)> &write) {
    BIO *bio = BIO_new(BIO_s_mem());
    QByteArray pem;
    if (write(bio) > 0) {
        char *data;
        const long n = BIO_get_mem_data(bio, &data);
        pem = QByteArray(data, n);
    }
    BIO_free(bio);
    return pem;
}

// Autofirmado: nadie lo valida contra una autoridad, el teléfono lo reconoce por su huella.
bool generate(QByteArray *certPem, QByteArray *keyPem) {
    EVP_PKEY *key = EVP_EC_gen("P-256");
    X509 *cert = X509_new();
    bool ok = key && cert;
    if (ok) {
        BIGNUM *serial = BN_new();
        BN_rand(serial, 63, BN_RAND_TOP_ANY, BN_RAND_BOTTOM_ANY);
        BN_to_ASN1_INTEGER(serial, X509_get_serialNumber(cert));
        BN_free(serial);
        X509_set_version(cert, 2);
        X509_gmtime_adj(X509_getm_notBefore(cert), 0);
        X509_gmtime_adj(X509_getm_notAfter(cert), 20L * 365 * 24 * 3600); // el teléfono no revisa la fecha, solo la huella
        X509_set_pubkey(cert, key);
        X509_NAME *name = X509_NAME_new();
        X509_NAME_add_entry_by_txt(name, "CN", MBSTRING_ASC, reinterpret_cast<const unsigned char *>("OpenPOS"), -1, -1, 0);
        X509_set_subject_name(cert, name);
        X509_set_issuer_name(cert, name); // autofirmado: emisor = sujeto
        X509_NAME_free(name);
        ok = X509_sign(cert, key, EVP_sha256()) > 0;
    }
    if (ok) {
        *certPem = toPem([cert](BIO *b) { return PEM_write_bio_X509(b, cert); });
        *keyPem = toPem([key](BIO *b) { return PEM_write_bio_PrivateKey(b, key, nullptr, nullptr, 0, nullptr, nullptr); });
        ok = !certPem->isEmpty() && !keyPem->isEmpty();
    }
    X509_free(cert);
    EVP_PKEY_free(key);
    return ok;
}

bool load(const QString &dir, QSslCertificate *cert, QSslKey *key, QString *error) {
    QFile certFile(dir + "/scanner-cert.pem"), keyFile(dir + "/scanner-key.pem");
    if (!certFile.exists() || !keyFile.exists()) {
        QByteArray certPem, keyPem;
        if (!generate(&certPem, &keyPem)) {
            *error = "No se pudo crear el certificado del escáner (OpenSSL)";
            return false;
        }
        // La llave privada solo la lee este usuario: con ella cualquiera se haría pasar por el POS.
        if (!keyFile.open(QIODevice::WriteOnly) || !keyFile.setPermissions(QFile::ReadOwner | QFile::WriteOwner)
            || keyFile.write(keyPem) != keyPem.size() || !certFile.open(QIODevice::WriteOnly)
            || certFile.write(certPem) != certPem.size()) {
            *error = "No se pudo guardar el certificado del escáner en " + dir;
            return false;
        }
        keyFile.close();
        certFile.close();
    }
    if (!certFile.open(QIODevice::ReadOnly) || !keyFile.open(QIODevice::ReadOnly)) {
        *error = "No se pudo leer el certificado del escáner en " + dir;
        return false;
    }
    *cert = QSslCertificate(certFile.readAll(), QSsl::Pem);
    *key = QSslKey(keyFile.readAll(), QSsl::Ec, QSsl::Pem);
    if (cert->isNull() || key->isNull()) {
        *error = "El certificado del escáner está dañado: borra scanner-cert.pem y scanner-key.pem en " + dir
                 + " y vuelve a configurar los teléfonos";
        return false;
    }
    return true;
}

QString fingerprint(const QSslCertificate &cert) {
    return cert.digest(QCryptographicHash::Sha256).toHex();
}

}
