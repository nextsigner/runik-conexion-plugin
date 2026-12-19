#include "android.h"
#include "canal.h"

#include <QMutex>

using namespace Android;

namespace {

// Bluetooth clásico, perfil de puerto serie (SPP): ELM327, HC-05, HC-06, impresoras...
class CanalBt : public Canal
{
public:
    explicit CanalBt(const QString &mac) : m_mac(mac) {}

    QString abrir() override
    {
        if (!bluetoothPrendido())
            return QStringLiteral("El Bluetooth está apagado");
        QString e;
        const QJniObject mac = texto(m_mac);
        const QJniObject aparato = objeto(&e, adaptador(), "getRemoteDevice",
                                          "(Ljava/lang/String;)Landroid/bluetooth/BluetoothDevice;", mac.object());
        if (!aparato.isValid())
            return QStringLiteral("La dirección Bluetooth no es válida");
        const QJniObject numero = texto(QStringLiteral("00001101-0000-1000-8000-00805F9B34FB"));
        const QJniObject uuid = QJniObject::callStaticObjectMethod(
            "java/util/UUID", "fromString", "(Ljava/lang/String;)Ljava/util/UUID;", numero.object<jstring>());

        // Segura, sin cifrar y, para algunos clones del ELM327, directo al canal 1
        for (int intento = 0; intento < 3; ++intento) {
            static const char firma[] = "(Ljava/util/UUID;)Landroid/bluetooth/BluetoothSocket;";
            QJniObject s;
            if (intento == 0)
                s = objeto(&e, aparato, "createRfcommSocketToServiceRecord", firma, uuid.object());
            else if (intento == 1)
                s = objeto(&e, aparato, "createInsecureRfcommSocketToServiceRecord", firma, uuid.object());
            else
                s = objeto(&e, aparato, "createRfcommSocket", "(I)Landroid/bluetooth/BluetoothSocket;", jint(1));
            if (!s.isValid())
                continue;
            {
                QMutexLocker l(&m_llave);
                if (m_cortado)
                    return QStringLiteral("Cancelado");
                m_socket = s;
            }
            llamar(&e, s, "connect", "()V");
            if (e.isEmpty()) {
                m_entrada = objeto(&e, s, "getInputStream", "()Ljava/io/InputStream;");
                m_salida = objeto(&e, s, "getOutputStream", "()Ljava/io/OutputStream;");
                m_memoria = bytes(QByteArray(1024, '\0'));
                if (m_entrada.isValid() && m_salida.isValid())
                    return QString();
            }
            QString nada;
            llamar(&nada, s, "close", "()V");
        }
        if (e.contains(QLatin1String("SecurityException")))
            return QStringLiteral("Falta el permiso de Bluetooth");
        return QStringLiteral("No se pudo conectar. Fijate que esté prendido, cerca, emparejado y sin otra "
                              "aplicación conectada");
    }

    bool leer(Paquete *p, QString *error) override
    {
        QString e;
        const int n = entero(&e, m_entrada, "read", "([B)I", m_memoria.object());   // espera hasta que haya algo
        if (n < 0) {
            *error = QStringLiteral("Se cortó la conexión Bluetooth");
            return false;
        }
        p->bytes = desdeBytes(m_memoria).left(n);
        return true;
    }

    bool ejecutar(const Orden &o, QString *error) override
    {
        if (o.tipo == Orden::Lineas)
            return true;   // por Bluetooth no existen
        if (o.tipo != Orden::Datos) {
            *error = QStringLiteral("Eso es solo para aparatos BLE");
            return true;
        }
        QString e;
        const QJniObject a = bytes(o.datos);
        llamar(&e, m_salida, "write", "([B)V", a.object());
        if (e.isEmpty())
            return true;
        *error = QStringLiteral("Se cortó la conexión Bluetooth");
        return false;
    }

    void cortar() override
    {
        QJniObject s;
        {
            QMutexLocker l(&m_llave);
            m_cortado = true;
            s = m_socket;
        }
        QString e;
        if (s.isValid())
            llamar(&e, s, "close", "()V");   // destraba connect y read
    }

    void cerrar() override { cortar(); }

private:
    const QString m_mac;
    QMutex m_llave;
    bool m_cortado = false;
    QJniObject m_socket, m_entrada, m_salida, m_memoria;
};

} // namespace

std::unique_ptr<Canal> crearCanalBt(const QString &mac)
{
    return std::make_unique<CanalBt>(mac);
}
