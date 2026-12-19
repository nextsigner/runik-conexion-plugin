#include "sesion.h"

#include <QMutexLocker>

#include <thread>

Sesion::Sesion(std::unique_ptr<Canal> canal) : m_canal(std::move(canal))
{
}

bool Sesion::poner(const Orden &o)
{
    QMutexLocker l(&m_llave);
    if (m_cortar || m_fin || m_pendiente + o.datos.size() > 1024 * 1024)
        return false;
    m_pendiente += o.datos.size();
    m_ordenes.enqueue(o);
    m_hay.wakeOne();
    return true;
}

void Sesion::cortar()
{
    {
        QMutexLocker l(&m_llave);
        m_cortar = true;
        m_hay.wakeOne();
    }
    m_canal->cortar();
}

void Sesion::run()
{
    QString error = m_canal->abrir();
    if (error.isEmpty()) {
        emit abierta(m_canal->esSerie(), m_canal->caracteristicas());
        std::thread escritor([this] { escribir(); });
        for (;;) {
            {
                QMutexLocker l(&m_llave);
                if (m_cortar)
                    break;
                if (!m_errorEscritura.isEmpty()) {
                    error = m_errorEscritura;
                    break;
                }
            }
            Paquete p;
            if (!m_canal->leer(&p, &error))
                break;
            if (!p.bytes.isEmpty() || !p.caracteristica.isEmpty())
                emit llego(p.bytes, p.caracteristica);
        }
        {
            QMutexLocker l(&m_llave);
            m_fin = true;
            m_hay.wakeOne();
        }
        m_canal->cortar();
        escritor.join();
    }
    m_canal->cerrar();
    QMutexLocker l(&m_llave);
    m_fin = true;
    const bool pedido = m_cortar;
    l.unlock();
    emit terminada(pedido ? QString() : error);
}

void Sesion::escribir()
{
    for (;;) {
        Orden o;
        {
            QMutexLocker l(&m_llave);
            while (m_ordenes.isEmpty() && !m_cortar && !m_fin)
                m_hay.wait(&m_llave);
            if (m_cortar || m_fin)
                return;
            o = m_ordenes.dequeue();
            m_pendiente -= o.datos.size();
        }
        QString error;
        if (!m_canal->ejecutar(o, &error)) {
            {
                QMutexLocker l(&m_llave);
                m_errorEscritura = error;
            }
            m_canal->cortar();   // destraba al que lee
            return;
        }
        if (!error.isEmpty())
            emit aviso(error);
    }
}
