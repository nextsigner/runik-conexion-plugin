#ifndef CONEXION_SESION_H
#define CONEXION_SESION_H

#include "canal.h"

#include <QMutex>
#include <QQueue>
#include <QThread>
#include <QWaitCondition>

// Una conexión en marcha: este hilo abre el canal y lee, y otro, adentro, escribe.
class Sesion : public QThread
{
    Q_OBJECT

public:
    explicit Sesion(std::unique_ptr<Canal> canal);

    bool poner(const Orden &o);   // falso si hay demasiado sin mandar
    void cortar();                // no espera: avisa con finished()

signals:
    void abierta(bool esSerie, const QStringList &caracteristicas);
    void llego(const QByteArray &bytes, const QString &caracteristica);
    void aviso(const QString &texto);       // algo falló, la conexión sigue
    void terminada(const QString &error);   // vacío si se cortó a pedido

protected:
    void run() override;

private:
    void escribir();

    std::unique_ptr<Canal> m_canal;
    QMutex m_llave;
    QWaitCondition m_hay;
    QQueue<Orden> m_ordenes;
    qsizetype m_pendiente = 0;
    bool m_cortar = false;        // lo pidió la app
    bool m_fin = false;           // se termina el hilo que escribe
    QString m_errorEscritura;
};

#endif // CONEXION_SESION_H
