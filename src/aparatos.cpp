#include "aparatos.h"
#include "android.h"

#include <QCoreApplication>
#include <QPermissions>
#include <QVariantMap>

using namespace Android;

static QBluetoothPermission permiso()
{
    QBluetoothPermission p;
    p.setCommunicationModes(QBluetoothPermission::Access);
    return p;
}

static QString faltaBluetooth()
{
    if (!hayBluetoothEnRunik())
        return QStringLiteral("Esta versión de Runik no tiene Bluetooth. Hay que instalar la APK nueva.");
    if (!adaptador().isValid())
        return QStringLiteral("Este equipo no tiene Bluetooth");
    return QString();
}

void conPermisoBluetooth(QObject *dueno, std::function<void(const QString &)> listo)
{
    const QString falta = faltaBluetooth();
    if (!falta.isEmpty()) {
        listo(falta);
        return;
    }
    const auto responder = [listo](Qt::PermissionStatus s) {
        listo(s == Qt::PermissionStatus::Granted
                  ? QString()
                  : QStringLiteral("Falta el permiso de Bluetooth. Se da en los ajustes de Android, en la aplicación Runik"));
    };
    const Qt::PermissionStatus s = qApp->checkPermission(permiso());
    if (s == Qt::PermissionStatus::Undetermined)
        qApp->requestPermission(permiso(), dueno, [responder](const QPermission &p) { responder(p.status()); });
    else
        responder(s);
}

Aparatos::Aparatos(QObject *parent) : QObject(parent)
{
    // Android avisa los cambios con una clase Java propia, que un plugin no puede traer:
    // se vuelve a mirar cada 2 segundos
    connect(&m_reloj, &QTimer::timeout, this, &Aparatos::revisar);
    m_reloj.start(2000);
    connect(&m_relojBusqueda, &QTimer::timeout, this, &Aparatos::leerBusqueda);
    revisar();
}

Aparatos::~Aparatos()
{
    if (m_buscando)
        QJniObject::callStaticMethod<void>(kClaseBle, "pararBusqueda", "()V");
}

bool Aparatos::bluetoothDisponible() const
{
    return faltaBluetooth().isEmpty();
}

void Aparatos::ponerError(const QString &e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

static QVariantMap entrada(const QString &clave, const QString &tipo, const QString &nombre,
                           const QString &texto, bool compatible)
{
    return {{QStringLiteral("clave"), clave},
            {QStringLiteral("tipo"), tipo},
            {QStringLiteral("nombre"), nombre},
            {QStringLiteral("texto"), texto},
            {QStringLiteral("compatible"), compatible}};
}

void Aparatos::revisar()
{
    QVariantList nueva;
    const QList<AparatoUsb> usb = leerUsb();
    for (const AparatoUsb &a : usb) {
        const bool sirve = a.chip != Chips::Ninguno;
        nueva.append(entrada(a.clave, QStringLiteral("usb"), a.nombre,
                             QStringLiteral("USB ") + a.nombre
                                 + (sirve ? QStringLiteral(" (") + QLatin1String(Chips::nombre(a.chip)) + QLatin1Char(')')
                                          : QStringLiteral(" (no compatible)")),
                             sirve));
    }

    if (hayBluetoothEnRunik() && qApp->checkPermission(permiso()) == Qt::PermissionStatus::Granted
        && bluetoothPrendido()) {
        const QJniObject conjunto = adaptador().callObjectMethod("getBondedDevices", "()Ljava/util/Set;");
        const QList<QJniObject> lista = conjunto.isValid()
            ? elementos(conjunto.callObjectMethod("toArray", "()[Ljava/lang/Object;"))
            : QList<QJniObject>();
        for (const QJniObject &d : lista) {
            const QString mac = d.callObjectMethod("getAddress", "()Ljava/lang/String;").toString();
            const QJniObject n = d.callObjectMethod("getName", "()Ljava/lang/String;");
            const QString nombre = n.isValid() ? n.toString() : mac;
            // 2 = DEVICE_TYPE_LE: solo de bajo consumo
            const bool ble = d.callMethod<jint>("getType") == 2;
            nueva.append(entrada((ble ? QStringLiteral("ble:") : QStringLiteral("bt:")) + mac,
                                 ble ? QStringLiteral("ble") : QStringLiteral("bluetooth"), nombre,
                                 (ble ? QStringLiteral("BLE ") : QStringLiteral("Bluetooth ")) + nombre, true));
        }
    }

    for (const QVariant &v : std::as_const(m_ble)) {
        bool repetido = false;
        const QString clave = v.toMap().value(QStringLiteral("clave")).toString();
        for (const QVariant &o : std::as_const(nueva))
            repetido = repetido || o.toMap().value(QStringLiteral("clave")).toString() == clave;
        if (!repetido)
            nueva.append(v);
    }

    if (nueva == m_lista)
        return;
    m_lista = nueva;
    emit listaChanged();
}

void Aparatos::pedirBluetooth()
{
    conPermisoBluetooth(this, [this](const QString &e) {
        ponerError(!e.isEmpty() ? e
                                : bluetoothPrendido() ? QString() : QStringLiteral("El Bluetooth está apagado"));
        revisar();
    });
}

void Aparatos::buscarBle(int segundos)
{
    if (m_buscando)
        return;
    conPermisoBluetooth(this, [this, segundos](const QString &e) {
        if (m_buscando)
            return;
        if (!e.isEmpty()) {
            ponerError(e);
            return;
        }
        const QJniObject falla = QJniObject::callStaticObjectMethod(
            kClaseBle, "buscar", "(Landroid/content/Context;)Ljava/lang/String;", contexto().object());
        ponerError(falla.isValid() ? falla.toString() : QString());
        if (falla.isValid())
            return;
        m_ble.clear();
        m_durar = qBound(1, segundos, 60) * 1000;
        m_desde.start();
        m_relojBusqueda.start(500);
        m_buscando = true;
        emit buscandoChanged();
    });
}

void Aparatos::leerBusqueda()
{
    const QJniObject falla = QJniObject::callStaticObjectMethod(kClaseBle, "errorBusqueda", "()Ljava/lang/String;");
    if (falla.isValid())
        ponerError(falla.toString());
    // Un renglón por aparato: dirección, tabulador, nombre
    const QStringList lineas = QJniObject::callStaticObjectMethod(kClaseBle, "encontrados", "()Ljava/lang/String;")
                                   .toString().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    m_ble.clear();
    for (const QString &l : lineas) {
        const QString mac = l.section(QLatin1Char('\t'), 0, 0);
        const QString nombre = l.section(QLatin1Char('\t'), 1);
        m_ble.append(entrada(QStringLiteral("ble:") + mac, QStringLiteral("ble"), nombre.isEmpty() ? mac : nombre,
                             QStringLiteral("BLE ") + (nombre.isEmpty() ? QStringLiteral("sin nombre ") + mac : nombre),
                             true));
    }
    revisar();
    if (falla.isValid() || m_desde.elapsed() >= m_durar)
        pararBusqueda();
}

void Aparatos::pararBusqueda()
{
    if (!m_buscando)
        return;
    m_relojBusqueda.stop();
    QJniObject::callStaticMethod<void>(kClaseBle, "pararBusqueda", "()V");
    m_buscando = false;
    emit buscandoChanged();
}

bool Aparatos::abrirAjustesBluetooth()
{
    const QJniObject accion = Android::texto(QStringLiteral("android.settings.BLUETOOTH_SETTINGS"));
    const QJniObject pedido("android/content/Intent", "(Ljava/lang/String;)V", accion.object<jstring>());
    pedido.callObjectMethod("addFlags", "(I)Landroid/content/Intent;", jint(0x10000000));   // NEW_TASK
    QString e;
    llamar(&e, contexto(), "startActivity", "(Landroid/content/Intent;)V", pedido.object());
    return e.isEmpty();
}

QString Aparatos::texto(const QString &clave) const
{
    for (const QVariant &v : m_lista) {
        const QVariantMap a = v.toMap();
        if (a.value(QStringLiteral("clave")).toString() == clave)
            return a.value(QStringLiteral("texto")).toString();
    }
    return clave;
}
