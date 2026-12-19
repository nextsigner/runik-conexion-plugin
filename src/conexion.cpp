#include "conexion.h"
#include "aparatos.h"

#include <QJSValue>

Conexion::Conexion(QObject *parent) : QObject(parent)
{
}

Conexion::~Conexion()
{
    if (m_sesion) {
        m_sesion->disconnect(this);
        m_sesion->cortar();
        m_sesion->wait(4000);   // se borra sola al terminar
    }
}

void Conexion::setAparato(const QString &clave)
{
    if (clave == m_aparato)
        return;
    desconectar();
    m_aparato = clave;
    emit aparatoChanged();
}

void Conexion::setDtr(bool v)
{
    if (v == m_dtr)
        return;
    m_dtr = v;
    emit opcionesChanged();
    if (conectado())
        poner({Orden::Lineas, {}, {}, m_dtr, m_rts});
}

void Conexion::setRts(bool v)
{
    if (v == m_rts)
        return;
    m_rts = v;
    emit opcionesChanged();
    if (conectado())
        poner({Orden::Lineas, {}, {}, m_dtr, m_rts});
}

void Conexion::ponerError(const QString &e)
{
    if (e == m_error)
        return;
    m_error = e;
    emit errorChanged();
}

void Conexion::conectar()
{
    if (m_estado != Desconectado)
        return;
    ponerError(QString());
    const int intento = ++m_intento;
    m_estado = Conectando;
    emit estadoChanged();

    if (m_aparato.startsWith(QLatin1String("usb:"))) {
        empezar();
        return;
    }
    if (!m_aparato.startsWith(QLatin1String("bt:")) && !m_aparato.startsWith(QLatin1String("ble:"))) {
        terminar(QStringLiteral("No hay ningún aparato elegido"));
        return;
    }
    conPermisoBluetooth(this, [this, intento](const QString &e) {
        if (intento != m_intento || m_estado != Conectando)
            return;
        if (e.isEmpty())
            empezar();
        else
            terminar(e);
    });
}

void Conexion::empezar()
{
    std::unique_ptr<Canal> canal;
    const QString direccion = m_aparato.section(QLatin1Char(':'), 1).toUpper();
    if (m_aparato.startsWith(QLatin1String("usb:"))) {
        Opciones o;
        if (!Chips::leerFormato(m_formato.toLatin1().constData(), &o.formato)) {
            terminar(QStringLiteral("El formato no es válido (ejemplo: 8N1)"));
            return;
        }
        o.formato.baudios = m_baudios;
        o.dtr = m_dtr;
        o.rts = m_rts;
        canal = crearCanalUsb(m_aparato, o);
    } else if (m_aparato.startsWith(QLatin1String("bt:"))) {
        canal = crearCanalBt(direccion);
    } else {
        canal = crearCanalBle(direccion);
    }

    const int intento = m_intento;
    Sesion *s = new Sesion(std::move(canal));
    m_sesion = s;
    m_resto.clear();
    connect(s, &QThread::finished, s, &QObject::deleteLater);
    connect(s, &Sesion::abierta, this, [this, intento](bool esSerie, const QStringList &lista) {
        if (intento != m_intento)
            return;
        m_esSerie = esSerie;
        m_caracteristicas = lista;
        m_estado = Conectado;
        emit estadoChanged();
        emit abierta();
    });
    connect(s, &Sesion::llego, this, [this, intento](const QByteArray &datos, const QString &caracteristica) {
        if (intento != m_intento)
            return;
        if (caracteristica.isEmpty())
            recibir(datos);
        else
            emit valor(caracteristica, datos);
    });
    connect(s, &Sesion::aviso, this, [this, intento](const QString &texto) {
        if (intento != m_intento)
            return;
        ponerError(texto);
        emit fallo(texto);
    });
    connect(s, &Sesion::terminada, this, [this, intento](const QString &e) {
        if (intento == m_intento)
            terminar(e);
    });
    s->start();
}

void Conexion::desconectar()
{
    if (m_estado == Desconectado)
        return;
    if (m_sesion)
        m_sesion->cortar();
    terminar(QString());
}

void Conexion::terminar(const QString &error)
{
    ++m_intento;
    m_sesion = nullptr;
    m_estado = Desconectado;
    m_esSerie = false;
    m_caracteristicas.clear();
    ponerError(error);
    emit estadoChanged();
    emit cerrada(error);
}

void Conexion::recibir(const QByteArray &datos)
{
    const int intento = m_intento;
    emit recibido(datos);
    const QByteArray sep = m_separador.toUtf8();
    if (sep.isEmpty())
        return;
    m_resto += datos;
    qsizetype desde = 0;
    for (qsizetype i; (i = m_resto.indexOf(sep, desde)) >= 0; desde = i + sep.size()) {
        QByteArray l = m_resto.mid(desde, i - desde);
        if (l.endsWith('\r'))
            l.chop(1);
        emit linea(QString::fromUtf8(l));
        if (intento != m_intento)   // la app desconectó al recibirla
            return;
    }
    m_resto.remove(0, desde);
    if (m_resto.size() > 64 * 1024)   // nunca llega el separador
        m_resto.clear();
}

bool Conexion::poner(const Orden &o)
{
    if (!conectado() || !m_sesion) {
        ponerError(QStringLiteral("No hay conexión"));
        return false;
    }
    if (m_sesion->poner(o))
        return true;
    ponerError(QStringLiteral("Hay demasiados datos esperando para salir"));
    return false;
}

bool Conexion::enviar(const QString &texto)
{
    return poner({Orden::Datos, texto.toUtf8(), {}});
}

bool Conexion::enviarLinea(const QString &texto)
{
    return enviar(texto + m_finDeLinea);
}

bool Conexion::aBytes(QVariant datos, QByteArray *bytes)
{
    if (datos.metaType() == QMetaType::fromType<QJSValue>())
        datos = datos.value<QJSValue>().toVariant();
    bool ok = true;
    if (datos.metaType() == QMetaType::fromType<QByteArray>()) {
        *bytes = datos.toByteArray();
    } else if (datos.metaType() == QMetaType::fromType<QString>()) {
        QByteArray t = datos.toString().toLatin1();
        t.replace(' ', "");
        *bytes = QByteArray::fromHex(t);
        ok = t.size() % 2 == 0 && bytes->size() * 2 == t.size();   // fromHex saltea lo que no entiende
    } else {
        const QVariantList lista = datos.toList();
        ok = !lista.isEmpty();
        for (const QVariant &v : lista) {
            bool numero = false;
            const int n = v.toInt(&numero);
            ok = ok && numero && n >= 0 && n <= 255;
            bytes->append(char(n));
        }
    }
    if (!ok)
        ponerError(QStringLiteral("Los datos tienen que ser números de 0 a 255, o texto como FF 01"));
    return ok;
}

bool Conexion::enviarBytes(const QVariant &datos)
{
    QByteArray b;
    return aBytes(datos, &b) && poner({Orden::Datos, b, {}});
}

bool Conexion::suscribir(const QString &caracteristica, bool si)
{
    return poner({Orden::Suscribir, {}, caracteristica, si});
}

bool Conexion::leer(const QString &caracteristica)
{
    return poner({Orden::Leer, {}, caracteristica});
}

bool Conexion::escribir(const QString &caracteristica, const QVariant &datos)
{
    QByteArray b;
    return aBytes(datos, &b) && poner({Orden::Escribir, b, caracteristica});
}

QString Conexion::aHex(const QByteArray &datos) const
{
    return QString::fromLatin1(datos.toHex(' ').toUpper());
}

QString Conexion::aTexto(const QByteArray &datos) const
{
    return QString::fromUtf8(datos);
}
