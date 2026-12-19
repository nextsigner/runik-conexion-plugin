#include "android.h"
#include "canal.h"

#include <QElapsedTimer>

#include <atomic>

using namespace Android;

namespace {

// Aparatos BLE que funcionan como un puerto serie: {servicio, por donde llega, por donde se manda}
const char *const kSerie[][3] = {
    {"6e400001-b5a3-f393-e0a9-e50e24dcca9e", "6e400003-b5a3-f393-e0a9-e50e24dcca9e",
     "6e400002-b5a3-f393-e0a9-e50e24dcca9e"},                                          // Nordic: ESP32, micro:bit
    {"0000ffe0-0000-1000-8000-00805f9b34fb", "0000ffe1-0000-1000-8000-00805f9b34fb",
     "0000ffe1-0000-1000-8000-00805f9b34fb"},                                          // HM-10, AT-09
    {"0000fff0-0000-1000-8000-00805f9b34fb", "0000fff1-0000-1000-8000-00805f9b34fb",
     "0000fff2-0000-1000-8000-00805f9b34fb"},                                          // ELM327 BLE
    {"000018f0-0000-1000-8000-00805f9b34fb", "00002af0-0000-1000-8000-00805f9b34fb",
     "00002af1-0000-1000-8000-00805f9b34fb"},                                          // ELM327 BLE (Vgate)
    {"49535343-fe7d-4ae5-8fa9-9fafd205e455", "49535343-1e4d-4bd9-ba61-23c647249616",
     "49535343-8841-43f4-a8d4-ecbe34729bb3"},                                          // Microchip
};

// La parte de Android está en Ble.java, dentro de Runik: BLE contesta a una clase Java.
class CanalBle : public Canal
{
public:
    explicit CanalBle(const QString &mac)
        : m_mac(mac), m_ble(kClaseBle)
    {
    }

    QString abrir() override
    {
        if (!bluetoothPrendido())
            return QStringLiteral("El Bluetooth está apagado");
        QString e;
        const QJniObject ctx = contexto();
        const QJniObject mac = texto(m_mac);
        const QJniObject falla = objeto(&e, m_ble, "conectar", "(Landroid/content/Context;Ljava/lang/String;)Ljava/lang/String;",
                                        ctx.object(), mac.object());
        if (!e.isEmpty() || falla.isValid())
            return falla.isValid() ? falla.toString() : e;

        QElapsedTimer reloj;
        reloj.start();
        while (!m_cortar && reloj.elapsed() < 25000) {
            const QByteArray s = esperar();
            if (s.isEmpty())
                continue;
            if (s.at(0) == 4)
                return QString::fromUtf8(s.mid(1));
            if (s.at(0) == 1) {
                m_caracteristicas = QString::fromUtf8(s.mid(1)).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
                return prepararSerie();
            }
        }
        return QStringLiteral("El aparato BLE no respondió");
    }

    bool leer(Paquete *p, QString *error) override
    {
        const QByteArray s = esperar();
        if (s.isEmpty())
            return true;
        if (s.at(0) == 4) {
            *error = QString::fromUtf8(s.mid(1));
            return false;
        }
        if (s.at(0) != 2 || s.size() < 2)
            return true;
        // 2, largo del identificador, "servicio/característica", datos
        const int n = uchar(s.at(1));
        const QString c = QString::fromLatin1(s.mid(2, n));
        p->bytes = s.mid(2 + n);
        if (c != m_llega)
            p->caracteristica = c;
        return true;
    }

    bool ejecutar(const Orden &o, QString *error) override
    {
        if (o.tipo == Orden::Lineas)
            return true;
        if (o.tipo == Orden::Datos && m_manda.isEmpty()) {
            *error = QStringLiteral("Este aparato BLE no es un puerto serie: usar escribir(característica, datos)");
            return true;
        }
        const QJniObject c = texto(o.tipo == Orden::Datos ? m_manda : o.caracteristica);
        QString e;
        QJniObject falla;
        if (o.tipo == Orden::Suscribir) {
            falla = objeto(&e, m_ble, "suscribir", "(Ljava/lang/String;Z)Ljava/lang/String;", c.object(), jboolean(o.a));
        } else if (o.tipo == Orden::Leer) {
            falla = objeto(&e, m_ble, "leer", "(Ljava/lang/String;)Ljava/lang/String;", c.object());
        } else {
            const QJniObject a = bytes(o.datos);
            falla = objeto(&e, m_ble, "escribir", "(Ljava/lang/String;[B)Ljava/lang/String;", c.object(), a.object());
        }
        if (falla.isValid())
            *error = falla.toString();
        else if (!e.isEmpty())
            *error = e;
        return true;   // si se cortó, lo avisa leer
    }

    void cortar() override
    {
        m_cortar = true;
        QString e;
        llamar(&e, m_ble, "cerrar", "()V");
    }

    void cerrar() override { cortar(); }
    bool esSerie() const override { return !m_manda.isEmpty(); }
    QStringList caracteristicas() const override { return m_caracteristicas; }

private:
    QByteArray esperar()
    {
        QString e;
        return desdeBytes(objeto(&e, m_ble, "esperar", "(I)[B", jint(200)));
    }

    bool tiene(const QString &c) const
    {
        for (const QString &linea : m_caracteristicas) {
            if (linea.section(QLatin1Char(' '), 0, 0) == c)
                return true;
        }
        return false;
    }

    QString prepararSerie()
    {
        for (const auto &s : kSerie) {
            const QString base = QString::fromLatin1(s[0]) + QLatin1Char('/');
            const QString llega = base + QLatin1String(s[1]);
            const QString manda = base + QLatin1String(s[2]);
            if (!tiene(llega) || !tiene(manda))
                continue;
            Orden o;
            o.tipo = Orden::Suscribir;
            o.caracteristica = llega;
            o.a = true;
            QString e;
            ejecutar(o, &e);
            if (!e.isEmpty())
                return e;
            m_llega = llega;
            m_manda = manda;
            break;
        }
        return QString();
    }

    const QString m_mac;
    QJniObject m_ble;
    std::atomic_bool m_cortar{false};
    QStringList m_caracteristicas;   // "servicio/característica propiedades"
    QString m_llega, m_manda;
};

} // namespace

std::unique_ptr<Canal> crearCanalBle(const QString &mac)
{
    return std::make_unique<CanalBle>(mac);
}
