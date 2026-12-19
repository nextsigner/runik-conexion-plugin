#include "android.h"

#include <QCoreApplication>

const char Android::kClaseBle[] = "org/unikode/runik/Ble";

bool Android::hayBluetoothEnRunik()
{
    static const bool hay = QJniObject::isClassAvailable(kClaseBle);
    return hay;
}

QString Android::motivo(JNIEnv *env)
{
    jthrowable e = env->ExceptionOccurred();
    if (!e)
        return QString();
    env->ExceptionClear();
    const QJniObject objeto = QJniObject::fromLocalRef(e);
    const QString t = objeto.toString();
    return t.isEmpty() ? QStringLiteral("error de Android") : t;
}

QJniObject Android::contexto()
{
    return QNativeInterface::QAndroidApplication::context();
}

QJniObject Android::texto(const QString &t)
{
    return QJniObject::fromString(t);
}

QJniObject Android::servicio(const char *nombre)
{
    const QJniObject n = texto(QString::fromLatin1(nombre));
    return contexto().callObjectMethod("getSystemService", "(Ljava/lang/String;)Ljava/lang/Object;",
                                       n.object<jstring>());
}

QJniObject Android::bytes(const QByteArray &datos)
{
    QJniEnvironment env;
    jbyteArray a = env->NewByteArray(jsize(datos.size()));
    env->SetByteArrayRegion(a, 0, jsize(datos.size()), reinterpret_cast<const jbyte *>(datos.constData()));
    return QJniObject::fromLocalRef(a);
}

QByteArray Android::desdeBytes(const QJniObject &arreglo)
{
    if (!arreglo.isValid())
        return QByteArray();
    QJniEnvironment env;
    jbyteArray a = static_cast<jbyteArray>(arreglo.object());
    QByteArray r(env->GetArrayLength(a), '\0');
    env->GetByteArrayRegion(a, 0, jsize(r.size()), reinterpret_cast<jbyte *>(r.data()));
    return r;
}

QList<QJniObject> Android::elementos(const QJniObject &arreglo)
{
    QList<QJniObject> lista;
    if (!arreglo.isValid())
        return lista;
    QJniEnvironment env;
    jobjectArray a = static_cast<jobjectArray>(arreglo.object());
    const jsize n = env->GetArrayLength(a);
    for (jsize i = 0; i < n; ++i)
        lista.append(QJniObject::fromLocalRef(env->GetObjectArrayElement(a, i)));
    return lista;
}

// ----- USB -----

QJniObject Android::extremo(const QJniObject &interfaz, bool entrada)
{
    const int n = interfaz.callMethod<jint>("getEndpointCount");
    for (int i = 0; i < n; ++i) {
        const QJniObject e = interfaz.callObjectMethod(
            "getEndpoint", "(I)Landroid/hardware/usb/UsbEndpoint;", jint(i));
        // 2 = USB_ENDPOINT_XFER_BULK, 128 = USB_DIR_IN
        if (e.callMethod<jint>("getType") == 2 && (e.callMethod<jint>("getDirection") == 128) == entrada)
            return e;
    }
    return QJniObject();
}

static Chips::Chip reconocerChip(const QJniObject &aparato, int vid, int pid)
{
    const Chips::Chip conocido = Chips::reconocer(vid, pid);
    if (conocido != Chips::Ninguno)
        return conocido;
    Chips::Chip c = Chips::Ninguno;
    const int n = aparato.callMethod<jint>("getInterfaceCount");
    for (int i = 0; i < n; ++i) {
        const QJniObject f = aparato.callObjectMethod(
            "getInterface", "(I)Landroid/hardware/usb/UsbInterface;", jint(i));
        const int clase = f.callMethod<jint>("getInterfaceClass");
        const bool salida = Android::extremo(f, false).isValid();
        if (clase == 10 && salida && Android::extremo(f, true).isValid())   // CDC, datos
            return Chips::Cdc;
        if (clase == 7 && salida)                                           // impresora
            c = Chips::Impresora;
    }
    return c;
}

QList<Android::AparatoUsb> Android::leerUsb()
{
    QList<AparatoUsb> lista;
    const QJniObject usb = servicio("usb");
    if (!usb.isValid())
        return lista;
    const QJniObject mapa = usb.callObjectMethod("getDeviceList", "()Ljava/util/HashMap;");
    if (!mapa.isValid())
        return lista;
    const QJniObject valores = mapa.callObjectMethod("values", "()Ljava/util/Collection;");
    const QList<QJniObject> aparatos = elementos(valores.callObjectMethod("toArray", "()[Ljava/lang/Object;"));
    for (const QJniObject &d : aparatos) {
        if (d.callMethod<jint>("getDeviceClass") == 9)   // hub
            continue;
        AparatoUsb a;
        a.aparato = d;
        a.vid = d.callMethod<jint>("getVendorId");
        a.pid = d.callMethod<jint>("getProductId");
        a.ruta = d.callObjectMethod("getDeviceName", "()Ljava/lang/String;").toString();
        a.chip = reconocerChip(d, a.vid, a.pid);
        const QJniObject n = d.callObjectMethod("getProductName", "()Ljava/lang/String;");
        a.nombre = n.isValid() ? n.toString().trimmed() : QString();
        if (a.nombre.isEmpty())
            a.nombre = QStringLiteral("aparato");
        const QString base = QStringLiteral("usb:%1:%2").arg(a.vid, 4, 16, QLatin1Char('0')).arg(a.pid, 4, 16, QLatin1Char('0'));
        int repetidos = 0;
        for (const AparatoUsb &otro : std::as_const(lista))
            repetidos += otro.vid == a.vid && otro.pid == a.pid;
        a.clave = repetidos ? base + QLatin1Char('#') + QString::number(repetidos + 1) : base;
        lista.append(a);
    }
    return lista;
}

// ----- Bluetooth -----

QJniObject Android::adaptador()
{
    const QJniObject s = servicio("bluetooth");
    return s.isValid() ? s.callObjectMethod("getAdapter", "()Landroid/bluetooth/BluetoothAdapter;") : QJniObject();
}

bool Android::bluetoothPrendido()
{
    const QJniObject a = adaptador();
    return a.isValid() && a.callMethod<jboolean>("isEnabled");
}
