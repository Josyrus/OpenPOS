#include "include/Scale.h"
#include <QRegularExpression>
#include <QSettings>
#ifdef Q_OS_LINUX
#include <QFileInfo>
#include <QSerialPortInfo>
#include <grp.h>
#include <pwd.h>
#include <unistd.h>
#endif

namespace {
constexpr int AskMs = 250, SilenceMs = 2000;
constexpr char Enq = 0x05, Ack = 0x06, Dc1 = 0x11;
}

const QVector<Scale::Model> &Scale::models() {
    // CAS: PD-II Protocol Manual v3.00. Torrey: "P" y contesta " 0.652kg". Las Rhino que lo documentan usan lo mismo.
    static const QVector<Model> list{{"torrey", "Torrey MFQ / EQ", Torrey},
                                     {"cas_pd2", "CAS PD-II (ECR TYPE-2)", CasType2},
                                     {"cas_er", "CAS ER Plus (ECR TYPE-6)", CasType6},
                                     {"rhino", "Rhino BACO / BAPO", Torrey}};
    return list;
}

bool Scale::configured() {
    return !QSettings().value("scale/model").toString().isEmpty() && !QSettings().value("scale/port").toString().isEmpty();
}

#ifdef Q_OS_LINUX
static QString userName() {
    const passwd *user = getpwuid(getuid());
    return user ? QString::fromLocal8Bit(user->pw_name) : QString();
}

Scale::Permission Scale::missingPermission() {
    // Debian tiene los dos grupos: manda el dueño de un puerto conectado. Solo estos dos: agregar a otro (root, disk) daría de más.
    QStringList groups{"dialout", "uucp"};
    for (const QSerialPortInfo &p : QSerialPortInfo::availablePorts())
        if (const QString owner = QFileInfo(p.systemLocation()).group(); groups.contains(owner)) groups = {owner};
    for (const QString &name : std::as_const(groups)) {
        const group *g = getgrnam(name.toLatin1().constData());
        if (!g) continue;
        QVector<gid_t> mine(qMax(0, getgroups(0, nullptr)));
        mine.resize(qMax(0, getgroups(int(mine.size()), mine.data())));
        if (getuid() == 0 || getegid() == g->gr_gid || mine.contains(g->gr_gid)) return {};
        Permission missing{name};
        const QByteArray user = userName().toLocal8Bit();
        for (char **member = g->gr_mem; *member; ++member) if (user == *member) missing.granted = true;
        return missing;
    }
    return {};
}

std::pair<QString, QStringList> Scale::permissionCommand(const QString &group) {
    return {"pkexec", {"--disable-internal-agent", "usermod", "-aG", group, userName()}}; // sin agente interno: ver MenuServer::firewallCommand
}
#else
Scale::Permission Scale::missingPermission() { return {}; }
std::pair<QString, QStringList> Scale::permissionCommand(const QString &) { return {}; }
#endif

std::optional<Scale::Reading> Scale::take(Protocol protocol, QByteArray &buffer) {
    // TYPE-2: STX, cinco dígitos en gramos y CR; con "?" y un byte de estado si se mueve, es negativo o se pasó.
    static const QRegularExpression type2("\\x02(?:(\\d{5})|\\?.)\\r", QRegularExpression::DotMatchesEverythingOption);
    // TYPE-6: SOH STX, estado (S = estable), signo (F = se pasó), peso, unidad, BCC, ETX EOT.
    static const QRegularExpression type6("\\x01\\x02([SU])([ \\-F])([ \\d.F]{6})(kg|lb).\\x03\\x04",
                                          QRegularExpression::DotMatchesEverythingOption | QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression text("(?:^|[^\\d.])(-?) *(\\d+\\.\\d+) *(kg|g|lb|oz)", QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch m = (protocol == CasType2 ? type2 : protocol == CasType6 ? type6 : text).match(QString::fromLatin1(buffer));
    if (!m.hasMatch()) return {};
    buffer.remove(0, m.capturedEnd()); // latin1: una letra por byte
    Reading r;
    if (protocol == CasType2) {
        r.stable = m.hasCaptured(1);
        r.grams = m.captured(1).toDouble();
        return r;
    }
    const bool cas = protocol == CasType6;
    const QString sign = m.captured(cas ? 2 : 1).trimmed(), unit = m.captured(cas ? 4 : 3).toLower();
    bool number = false;
    const double value = m.captured(cas ? 3 : 2).trimmed().toDouble(&number);
    r.stable = number && sign != "F" && (!cas || m.captured(1).toUpper() == "S");
    r.metric = unit == "kg" || unit == "g";
    r.grams = qRound((unit == "kg" ? value * 1000 : value) * (sign == "-" ? -1 : 1));
    return r;
}

Scale::Scale(QObject *parent) : QObject(parent) {
    const QSettings settings;
    const QString key = settings.value("scale/model").toString();
    for (const Model &m : models()) if (m.key == key) m_protocol = m.protocol;
    m_port.setPortName(settings.value("scale/port").toString());
    m_port.setBaudRate(settings.value("scale/baud", 9600).toInt());
    if (m_protocol == CasType2) {
        m_port.setDataBits(QSerialPort::Data7);
        m_port.setParity(QSerialPort::EvenParity);
    }
    connect(&m_port, &QSerialPort::readyRead, this, &Scale::receive);
    connect(&m_port, &QSerialPort::errorOccurred, this, [this](QSerialPort::SerialPortError error) {
        if (error == QSerialPort::ResourceError) m_port.close(); // la desconectaron: ask() la vuelve a buscar
    });
    connect(&m_timer, &QTimer::timeout, this, &Scale::ask);
    m_timer.start(AskMs);
}

void Scale::ask() {
    if (!m_port.isOpen()) {
        m_last = -1;
        m_buffer.clear();
        if (!m_port.open(QIODevice::ReadWrite)) {
            emit reading(0, QObject::tr("scale_cannot_open").arg(m_port.portName()));
            return;
        }
        m_port.setDataTerminalReady(true); // hay adaptadores y básculas que no transmiten sin estas señales
        m_port.setRequestToSend(true);
        m_answered.start();
    }
    if (m_answered.elapsed() > SilenceMs) {
        m_last = -1;
        emit reading(0, QObject::tr("scale_no_answer"));
    }
    m_port.write(m_protocol == Torrey ? QByteArray("P") : m_protocol == CasType2 ? QByteArray("W") : QByteArray(1, Enq));
}

void Scale::receive() {
    const QByteArray data = m_port.readAll();
    m_buffer = (m_buffer + data).right(256);
    if (m_protocol == CasType6 && data.contains(Ack)) m_port.write(QByteArray(1, Dc1));
    while (const auto r = take(m_protocol, m_buffer)) {
        m_answered.start();
        // Dos iguales seguidas: las Torrey no dicen si el peso ya se detuvo.
        const bool settled = r->stable && r->grams == m_last;
        m_last = r->stable ? r->grams : -1;
        if (!r->metric) emit reading(0, QObject::tr("scale_use_kg"));
        else if (!settled) emit reading(0, QObject::tr("scale_unstable"));
        else if (r->grams <= 0) emit reading(0, QObject::tr("scale_empty"));
        else emit reading(r->grams, QString::number(r->grams / 1000, 'f', 3) + " kg");
    }
}
