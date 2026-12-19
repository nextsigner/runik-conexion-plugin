#ifndef CONEXION_CONEXION_H
#define CONEXION_CONEXION_H

#include "sesion.h"

#include <QObject>
#include <QPointer>
#include <QVariant>

// Tipo QML "Conexion" (import runik.Conexion): manda y recibe datos de un aparato. Ver README.md
class Conexion : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString aparato READ aparato WRITE setAparato NOTIFY aparatoChanged)
    Q_PROPERTY(int baudios MEMBER m_baudios NOTIFY opcionesChanged)
    Q_PROPERTY(QString formato MEMBER m_formato NOTIFY opcionesChanged)
    Q_PROPERTY(bool dtr READ dtr WRITE setDtr NOTIFY opcionesChanged)
    Q_PROPERTY(bool rts READ rts WRITE setRts NOTIFY opcionesChanged)
    Q_PROPERTY(QString separador MEMBER m_separador NOTIFY opcionesChanged)
    Q_PROPERTY(QString finDeLinea MEMBER m_finDeLinea NOTIFY opcionesChanged)
    Q_PROPERTY(bool conectado READ conectado NOTIFY estadoChanged)
    Q_PROPERTY(bool conectando READ conectando NOTIFY estadoChanged)
    Q_PROPERTY(bool esSerie READ esSerie NOTIFY estadoChanged)
    Q_PROPERTY(QStringList caracteristicas READ caracteristicas NOTIFY estadoChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Conexion(QObject *parent = nullptr);
    ~Conexion() override;

    QString aparato() const { return m_aparato; }
    void setAparato(const QString &clave);
    bool dtr() const { return m_dtr; }
    void setDtr(bool v);
    bool rts() const { return m_rts; }
    void setRts(bool v);
    bool conectado() const { return m_estado == Conectado; }
    bool conectando() const { return m_estado == Conectando; }
    bool esSerie() const { return m_esSerie; }
    QStringList caracteristicas() const { return m_caracteristicas; }
    QString error() const { return m_error; }

    Q_INVOKABLE void conectar();
    Q_INVOKABLE void desconectar();
    Q_INVOKABLE bool enviar(const QString &texto);
    Q_INVOKABLE bool enviarLinea(const QString &texto);      // agrega finDeLinea
    Q_INVOKABLE bool enviarBytes(const QVariant &datos);     // [255, 1], ArrayBuffer o "FF 01"
    // BLE: la característica es "180D/2A37" o el texto completo que da caracteristicas
    Q_INVOKABLE bool suscribir(const QString &caracteristica, bool si = true);
    Q_INVOKABLE bool leer(const QString &caracteristica);
    Q_INVOKABLE bool escribir(const QString &caracteristica, const QVariant &datos);
    Q_INVOKABLE QString aHex(const QByteArray &datos) const;
    Q_INVOKABLE QString aTexto(const QByteArray &datos) const;

signals:
    void aparatoChanged();
    void opcionesChanged();
    void estadoChanged();
    void errorChanged();
    void abierta();
    void cerrada(const QString &error);      // error vacío si fue a pedido
    void fallo(const QString &error);        // algo no salió, pero sigue conectado
    void recibido(const QByteArray &datos);  // como llegó. En QML es un ArrayBuffer
    void linea(const QString &texto);        // texto hasta cada separador
    void valor(const QString &caracteristica, const QByteArray &datos);   // BLE

private:
    enum Estado { Desconectado, Conectando, Conectado };

    void empezar();
    void terminar(const QString &error);
    void recibir(const QByteArray &datos);
    bool poner(const Orden &o);
    bool aBytes(QVariant datos, QByteArray *bytes);
    void ponerError(const QString &e);

    QString m_aparato;
    int m_baudios = 115200;
    QString m_formato = QStringLiteral("8N1");
    bool m_dtr = true;
    bool m_rts = true;
    QString m_separador = QStringLiteral("\n");
    QString m_finDeLinea = QStringLiteral("\n");

    Estado m_estado = Desconectado;
    bool m_esSerie = false;
    int m_intento = 0;               // para no atender respuestas de una conexión anterior
    QStringList m_caracteristicas;
    QString m_error;
    QByteArray m_resto;              // línea a medio llegar
    QPointer<Sesion> m_sesion;
};

#endif // CONEXION_CONEXION_H
