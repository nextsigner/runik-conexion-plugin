#include "canal.h"
#include "puertos_linux.h"

#include <QFile>
#include <QThread>

#include <atomic>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <asm/termbits.h>   // termios2: cualquier velocidad
#ifndef TCSETS2
#define TCSETS2 _IOW('T', 0x2B, struct termios2)
#endif

namespace {

const QString kDesconectado = QStringLiteral("Se desconectó el cable USB");

// Puerto serie de Linux (o impresora USB). El chip lo configura el sistema.
class CanalSerie : public Canal
{
public:
    CanalSerie(const QString &clave, const Opciones &o) : m_clave(clave), m_op(o) {}
    ~CanalSerie() override { cerrar(); }

    QString abrir() override
    {
        Puerto p;
        const QList<Puerto> lista = leerPuertos();
        for (const Puerto &a : lista) {
            if (a.clave == m_clave)
                p = a;
        }
        if (p.ruta.isEmpty())
            return QStringLiteral("El aparato USB no está conectado");
        m_serie = p.serie;
        m_fd = ::open(QFile::encodeName(p.ruta).constData(), (m_serie ? O_RDWR : O_WRONLY) | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
        if (m_fd < 0)
            return errno == EACCES ? QStringLiteral("Falta el permiso para usar ") + p.ruta
                                         + QStringLiteral(". El usuario tiene que estar en el grupo dialout (o lp, si es una impresora)")
                                   : QStringLiteral("No se pudo abrir ") + p.ruta + QStringLiteral(": ")
                                         + QString::fromLocal8Bit(std::strerror(errno));
        if (!m_serie)
            return QString();
        if (::ioctl(m_fd, TIOCEXCL) < 0)
            return QStringLiteral("Otra aplicación está usando el aparato USB");

        termios2 t;
        std::memset(&t, 0, sizeof t);
        const Chips::Formato &f = m_op.formato;
        static const tcflag_t bits[] = {CS5, CS6, CS7, CS8};
        t.c_cflag = BOTHER | CREAD | CLOCAL | bits[f.bits - 5];
        if (f.parada == 2)
            t.c_cflag |= CSTOPB;
        if (f.paridad != 'N')
            t.c_cflag |= PARENB | (f.paridad == 'O' ? PARODD : 0);
        t.c_ispeed = t.c_ospeed = speed_t(f.baudios);
        if (::ioctl(m_fd, TCSETS2, &t) < 0)
            return QStringLiteral("El chip no admite esa velocidad");
        lineas(m_op.dtr, m_op.rts);      // algunos CDC no las tienen: no es grave
        return QString();
    }

    bool leer(Paquete *p, QString *error) override
    {
        if (!m_serie) {                  // impresora: solo se vigila el cable
            QThread::msleep(300);
            return sigue(error);
        }
        pollfd f{m_fd, POLLIN, 0};
        if (::poll(&f, 1, 200) <= 0)
            return true;
        char d[4096];
        const ssize_t n = ::read(m_fd, d, sizeof d);
        if (n > 0) {
            p->bytes = QByteArray(d, n);
            return true;
        }
        if (n < 0 && (errno == EAGAIN || errno == EINTR))
            return true;
        if (n == 0 && !(f.revents & (POLLHUP | POLLERR)))
            return true;
        *error = kDesconectado;
        return false;
    }

    bool ejecutar(const Orden &o, QString *error) override
    {
        if (o.tipo == Orden::Lineas) {
            if (m_serie && !lineas(o.a, o.b))
                *error = QStringLiteral("No se pudieron cambiar las líneas DTR y RTS");
            return true;
        }
        if (o.tipo != Orden::Datos) {
            *error = QStringLiteral("Eso es solo para aparatos BLE");
            return true;
        }
        int espera = 0;
        for (qsizetype i = 0; i < o.datos.size() && !m_cortar;) {
            const ssize_t n = ::write(m_fd, o.datos.constData() + i, size_t(o.datos.size() - i));
            if (n > 0) {
                i += n;
                espera = 0;
            } else if (n < 0 && errno != EAGAIN && errno != EINTR) {
                *error = kDesconectado;
                return false;
            } else {
                pollfd f{m_fd, POLLOUT, 0};
                ::poll(&f, 1, 200);
                if (++espera > 15) {
                    *error = QStringLiteral("El aparato USB no recibió los datos");
                    return sigue(error);
                }
            }
        }
        return true;
    }

    void cortar() override { m_cortar = true; }

    void cerrar() override
    {
        if (m_fd >= 0)
            ::close(m_fd);
        m_fd = -1;
    }

private:
    // En un solo pedido: en las placas ESP32, prenderlas de a una las reinicia
    bool lineas(bool dtr, bool rts)
    {
        int v = 0;
        if (::ioctl(m_fd, TIOCMGET, &v) < 0)
            return false;
        v = (v & ~(TIOCM_DTR | TIOCM_RTS)) | (dtr ? TIOCM_DTR : 0) | (rts ? TIOCM_RTS : 0);
        return ::ioctl(m_fd, TIOCMSET, &v) >= 0;
    }

    bool sigue(QString *error) const
    {
        const QList<Puerto> lista = leerPuertos();
        for (const Puerto &a : lista) {
            if (a.clave == m_clave)
                return true;
        }
        *error = kDesconectado;
        return false;
    }

    const QString m_clave;
    const Opciones m_op;
    std::atomic_bool m_cortar{false};
    bool m_serie = true;
    int m_fd = -1;
};

} // namespace

std::unique_ptr<Canal> crearCanalUsb(const QString &clave, const Opciones &o) { return std::make_unique<CanalSerie>(clave, o); }
// No se llega: conPermisoBluetooth contesta antes que no hay
std::unique_ptr<Canal> crearCanalBt(const QString &mac) { return std::make_unique<CanalSerie>(mac, Opciones()); }
std::unique_ptr<Canal> crearCanalBle(const QString &mac) { return std::make_unique<CanalSerie>(mac, Opciones()); }
