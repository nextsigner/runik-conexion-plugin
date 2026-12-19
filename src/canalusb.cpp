#include "android.h"
#include "canal.h"

#include <QElapsedTimer>
#include <QGuiApplication>
#include <QThread>

#include <algorithm>
#include <atomic>

using namespace Android;

namespace {

const QString kDesconectado = QStringLiteral("Se desconectó el cable USB");

class CanalUsb : public Canal
{
public:
    CanalUsb(const QString &clave, const Opciones &o) : m_clave(clave), m_op(o) {}

    QString abrir() override
    {
        AparatoUsb ap;
        const QList<AparatoUsb> lista = leerUsb();
        for (const AparatoUsb &a : lista) {
            if (a.clave == m_clave)
                ap = a;
        }
        if (!ap.aparato.isValid())
            return QStringLiteral("El aparato USB no está conectado");
        if (ap.chip == Chips::Ninguno)
            return QStringLiteral("El plugin no conoce este aparato USB");
        m_chip = ap.chip;
        m_ruta = ap.ruta;
        m_usb = servicio("usb");

        QString e = pedirPermiso(ap.aparato);
        if (!e.isEmpty())
            return e;

        m_con = objeto(&e, m_usb, "openDevice",
                       "(Landroid/hardware/usb/UsbDevice;)Landroid/hardware/usb/UsbDeviceConnection;",
                       ap.aparato.object());
        if (!m_con.isValid())
            return QStringLiteral("Android no pudo abrir el aparato USB. ") + e;

        // Interfaz de datos y, en los CDC, la de control
        QJniObject control;
        const int n = ap.aparato.callMethod<jint>("getInterfaceCount");
        for (int i = 0; i < n && !m_datos.isValid(); ++i) {
            const QJniObject f = ap.aparato.callObjectMethod(
                "getInterface", "(I)Landroid/hardware/usb/UsbInterface;", jint(i));
            const int clase = f.callMethod<jint>("getInterfaceClass");
            if (m_chip == Chips::Cdc && clase == 2) {
                control = f;
                continue;
            }
            if ((m_chip == Chips::Cdc && clase != 10) || (m_chip == Chips::Impresora && clase != 7))
                continue;
            m_entrada = extremo(f, true);
            m_salida = extremo(f, false);
            if (m_salida.isValid() && (m_entrada.isValid() || m_chip == Chips::Impresora))
                m_datos = f;
        }
        if (!m_datos.isValid())
            return QStringLiteral("El aparato USB no tiene un canal de datos");
        if ((control.isValid() && !reclamar(control)) || !reclamar(m_datos))
            return QStringLiteral("Otra aplicación está usando el aparato USB");

        m_interfaz = (control.isValid() ? control : m_datos).callMethod<jint>("getId");
        const bool conPuerto = ap.pid == 0x6010 || ap.pid == 0x6011 || ap.pid == 0x6014;
        if (const char *falla = Chips::iniciar(m_chip, pedidos(), m_interfaz, m_op.formato,
                                               conPuerto, m_op.dtr, m_op.rts))
            return QString::fromUtf8(falla);

        if (m_entrada.isValid()) {
            m_paquete = std::max<int>(8, m_entrada.callMethod<jint>("getMaxPacketSize"));
            m_memoria = QJniObject::callStaticObjectMethod(
                "java/nio/ByteBuffer", "allocateDirect", "(I)Ljava/nio/ByteBuffer;", jint(kMemoria));
            m_pedido = QJniObject("android/hardware/usb/UsbRequest");
            if (!m_memoria.isValid()
                || !m_pedido.callMethod<jboolean>(
                    "initialize", "(Landroid/hardware/usb/UsbDeviceConnection;Landroid/hardware/usb/UsbEndpoint;)Z",
                    m_con.object(), m_entrada.object()))
                return QStringLiteral("No se pudo preparar la lectura por USB");
        }
        return QString();
    }

    bool leer(Paquete *p, QString *error) override
    {
        if (!m_entrada.isValid()) {   // impresora sin respuesta: solo se vigila el cable
            QThread::msleep(300);
            return sigue(error);
        }
        // Se usa UsbRequest y no bulkTransfer: al vencer la espera, el pedido sigue en
        // pie y no se pierden datos
        QString e;
        if (!m_enCola) {
            objeto(&e, m_memoria, "clear", "()Ljava/nio/Buffer;");
            if (!m_pedido.callMethod<jboolean>("queue", "(Ljava/nio/ByteBuffer;)Z", m_memoria.object())) {
                *error = kDesconectado;
                return false;
            }
            m_enCola = true;
        }
        const QJniObject r = objeto(&e, m_con, "requestWait", "(J)Landroid/hardware/usb/UsbRequest;", jlong(200));
        if (!r.isValid()) {
            if (e.contains(QLatin1String("TimeoutException")))
                return true;
            *error = kDesconectado;
            return false;
        }
        m_enCola = false;
        int n = m_memoria.callMethod<jint>("position");
        if (n <= 0) {
            // Si llegan muchas vacías seguidas puede ser que se haya desconectado
            if (++m_vacias >= 20) {
                m_vacias = 0;
                QThread::msleep(10);
                return sigue(error);
            }
            return true;
        }
        m_vacias = 0;
        QJniEnvironment env;
        uint8_t *d = static_cast<uint8_t *>(env->GetDirectBufferAddress(m_memoria.object()));
        if (m_chip == Chips::Ftdi)
            n = Chips::sacarEstadoFtdi(d, n, m_paquete);
        p->bytes = QByteArray(reinterpret_cast<const char *>(d), n);
        return true;
    }

    bool ejecutar(const Orden &o, QString *error) override
    {
        if (o.tipo == Orden::Lineas) {
            if (!Chips::lineas(m_chip, pedidos(), m_interfaz, o.a, o.b))
                *error = QStringLiteral("No se pudieron cambiar las líneas DTR y RTS");
            return true;
        }
        if (o.tipo != Orden::Datos) {
            *error = QStringLiteral("Eso es solo para aparatos BLE");
            return true;
        }
        for (qsizetype i = 0; i < o.datos.size() && !m_cortar;) {
            const QByteArray parte = o.datos.mid(i, 256);
            const QJniObject a = bytes(parte);
            QString e;
            const int n = entero(&e, m_con, "bulkTransfer", "(Landroid/hardware/usb/UsbEndpoint;[BII)I",
                                 m_salida.object(), a.object(), jint(parte.size()), jint(3000));
            if (n <= 0) {
                *error = QStringLiteral("El aparato USB no recibió los datos");
                return sigue(error);
            }
            i += n;
        }
        return true;
    }

    void cortar() override { m_cortar = true; }

    void cerrar() override
    {
        if (m_pedido.isValid()) {
            m_pedido.callMethod<jboolean>("cancel");
            m_pedido.callMethod<void>("close");
        }
        if (m_con.isValid())
            m_con.callMethod<void>("close");
    }

private:
    static constexpr int kMemoria = 4096;

    Chips::Control pedidos() const
    {
        return [this](int tipo, int pedido, int valor, int indice, uint8_t *datos, int largo) {
            const QJniObject a = datos ? bytes(QByteArray(reinterpret_cast<const char *>(datos), largo)) : QJniObject();
            QString e;
            const int n = entero(&e, m_con, "controlTransfer", "(IIII[BII)I", jint(tipo), jint(pedido),
                                 jint(valor), jint(indice), a.object(), jint(largo), jint(2000));
            if (n > 0 && (tipo & 0x80)) {
                const QByteArray r = desdeBytes(a);
                std::copy_n(reinterpret_cast<const uint8_t *>(r.constData()), std::min<qsizetype>(n, r.size()), datos);
            }
            return n;
        };
    }

    bool reclamar(const QJniObject &interfaz)
    {
        // Si se acaba de desconectar, la conexión anterior tarda un instante en soltarla
        for (int i = 0; i < 15 && !m_cortar; ++i) {
            if (m_con.callMethod<jboolean>("claimInterface", "(Landroid/hardware/usb/UsbInterface;Z)Z",
                                           interfaz.object(), jboolean(true)))
                return true;
            QThread::msleep(200);
        }
        return false;
    }

    bool sigue(QString *error) const
    {
        const QList<AparatoUsb> lista = leerUsb();
        for (const AparatoUsb &a : lista) {
            if (a.ruta == m_ruta)
                return true;
        }
        *error = kDesconectado;
        return false;
    }

    bool tienePermiso(const QJniObject &aparato) const
    {
        return m_usb.callMethod<jboolean>("hasPermission", "(Landroid/hardware/usb/UsbDevice;)Z", aparato.object());
    }

    // Android muestra su cartel. La respuesta llega a un BroadcastReceiver, que es una clase Java:
    // en su lugar se mira cada tanto si ya hay permiso.
    QString pedirPermiso(const QJniObject &aparato)
    {
        if (tienePermiso(aparato))
            return QString();
        const QJniObject ctx = contexto();
        const QJniObject accion = texto(QStringLiteral("org.unikode.runik.conexion.USB"));
        const QJniObject intento("android/content/Intent", "(Ljava/lang/String;)V", accion.object<jstring>());
        const QJniObject paquete = ctx.callObjectMethod("getPackageName", "()Ljava/lang/String;");
        intento.callObjectMethod("setPackage", "(Ljava/lang/String;)Landroid/content/Intent;", paquete.object<jstring>());
        const QJniObject aviso = QJniObject::callStaticObjectMethod(
            "android/app/PendingIntent", "getBroadcast",
            "(Landroid/content/Context;ILandroid/content/Intent;I)Landroid/app/PendingIntent;",
            ctx.object(), jint(0), intento.object(), jint(0x04000000));   // FLAG_IMMUTABLE
        QString e;
        llamar(&e, m_usb, "requestPermission", "(Landroid/hardware/usb/UsbDevice;Landroid/app/PendingIntent;)V",
               aparato.object(), aviso.object());
        if (!e.isEmpty())
            return QStringLiteral("No se pudo pedir permiso para el USB. ") + e;

        bool salio = false;   // el cartel le saca el foco a Runik
        QElapsedTimer reloj, volvio;
        reloj.start();
        while (!m_cortar && reloj.elapsed() < 60000) {
            QThread::msleep(150);
            if (tienePermiso(aparato))
                return QString();
            if (QGuiApplication::applicationState() != Qt::ApplicationActive) {
                salio = true;
                volvio.invalidate();
            } else if (salio) {
                if (!volvio.isValid())
                    volvio.start();
                else if (volvio.elapsed() > 1500)
                    break;        // volvió y no hay permiso: dijo que no
            }
        }
        return QStringLiteral("Falta el permiso para usar el aparato USB");
    }

    const QString m_clave;
    const Opciones m_op;
    std::atomic_bool m_cortar{false};
    Chips::Chip m_chip = Chips::Ninguno;
    QString m_ruta;
    int m_interfaz = 0;
    int m_paquete = 64;
    int m_vacias = 0;
    bool m_enCola = false;
    QJniObject m_usb, m_con, m_datos, m_entrada, m_salida, m_memoria, m_pedido;
};

} // namespace

std::unique_ptr<Canal> crearCanalUsb(const QString &clave, const Opciones &o)
{
    return std::make_unique<CanalUsb>(clave, o);
}
