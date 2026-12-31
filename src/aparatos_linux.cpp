#include "aparatos.h"
#include "chips.h"
#include "puertos_linux.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QVariantMap>

static const QString kSinBluetooth = QStringLiteral("En Linux este plugin todavía no tiene Bluetooth: solo USB");

static QString renglon(const QString &archivo)
{
    QFile f(archivo);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).trimmed() : QString();
}

QList<Puerto> leerPuertos()
{
    QList<Puerto> lista;
    const auto mirar = [&lista](const QString &clase, const QStringList &filtro, const QString &dev, bool serie) {
        const QStringList nombres = QDir(clase).entryList(filtro, QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        for (const QString &n : nombres) {
            // Se sube desde el puerto hasta el aparato USB, que es el que tiene fabricante y producto
            QString d = QFileInfo(clase + QLatin1Char('/') + n + QStringLiteral("/device")).canonicalFilePath();
            while (d.size() > 5 && !QFile::exists(d + QStringLiteral("/idVendor")))
                d = QFileInfo(d).path();
            if (d.size() <= 5)
                continue;
            const QString vid = renglon(d + QStringLiteral("/idVendor")), pid = renglon(d + QStringLiteral("/idProduct"));
            Puerto p;
            p.serie = serie;
            p.ruta = dev + n;
            p.nombre = renglon(d + QStringLiteral("/product"));
            if (p.nombre.isEmpty())
                p.nombre = QStringLiteral("aparato");
            const Chips::Chip c = Chips::reconocer(vid.toInt(nullptr, 16), pid.toInt(nullptr, 16));
            p.chip = !serie ? QStringLiteral("impresora")
                     : c != Chips::Ninguno ? QString::fromLatin1(Chips::nombre(c))
                     : n.startsWith(QLatin1String("ttyACM")) ? QStringLiteral("CDC") : QStringLiteral("serie");
            const QString base = QStringLiteral("usb:") + vid + QLatin1Char(':') + pid;
            int repetidos = 0;
            for (const Puerto &o : std::as_const(lista))
                repetidos += o.clave == base || o.clave.startsWith(base + QLatin1Char('#'));
            p.clave = repetidos ? base + QLatin1Char('#') + QString::number(repetidos + 1) : base;
            lista.append(p);
        }
    };
    mirar(QStringLiteral("/sys/class/tty"), {QStringLiteral("ttyUSB*"), QStringLiteral("ttyACM*")}, QStringLiteral("/dev/"), true);
    mirar(QStringLiteral("/sys/class/usbmisc"), {QStringLiteral("lp*")}, QStringLiteral("/dev/usb/"), false);
    return lista;
}

void conPermisoBluetooth(QObject *, std::function<void(const QString &)> listo) { listo(kSinBluetooth); }

Aparatos::Aparatos(QObject *parent) : QObject(parent)
{
    connect(&m_reloj, &QTimer::timeout, this, &Aparatos::revisar);
    m_reloj.start(2000);
    revisar();
}

Aparatos::~Aparatos() = default;

bool Aparatos::bluetoothDisponible() const { return false; }

void Aparatos::ponerError(const QString &e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

void Aparatos::revisar()
{
    QVariantList nueva;
    const QList<Puerto> puertos = leerPuertos();
    for (const Puerto &p : puertos)
        nueva.append(QVariantMap{{QStringLiteral("clave"), p.clave},
                                 {QStringLiteral("tipo"), QStringLiteral("usb")},
                                 {QStringLiteral("nombre"), p.nombre},
                                 {QStringLiteral("texto"), QStringLiteral("USB ") + p.nombre + QStringLiteral(" (") + p.chip + QLatin1Char(')')},
                                 {QStringLiteral("compatible"), true}});
    if (nueva == m_lista)
        return;
    m_lista = nueva;
    emit listaChanged();
}

void Aparatos::pedirBluetooth() { ponerError(kSinBluetooth); }
void Aparatos::buscarBle(int) { ponerError(kSinBluetooth); }
void Aparatos::leerBusqueda() {}
void Aparatos::pararBusqueda() {}
bool Aparatos::abrirAjustesBluetooth() { return false; }

QString Aparatos::texto(const QString &clave) const
{
    for (const QVariant &v : m_lista) {
        const QVariantMap a = v.toMap();
        if (a.value(QStringLiteral("clave")).toString() == clave)
            return a.value(QStringLiteral("texto")).toString();
    }
    return clave;
}
