#ifndef CONEXION_APARATOS_H
#define CONEXION_APARATOS_H

#include <QElapsedTimer>
#include <QObject>
#include <QTimer>
#include <QVariantList>

#include <functional>

// Pide el permiso de Bluetooth si hace falta y llama a listo(error) en el hilo principal. error vacío = se puede.
void conPermisoBluetooth(QObject *dueno, std::function<void(const QString &)> listo);

// Tipo QML "Aparatos" (import runik.Conexion): a qué se puede conectar. Ver README.md
class Aparatos : public QObject
{
    Q_OBJECT
    // [{clave, tipo, nombre, texto, compatible}, ...]
    Q_PROPERTY(QVariantList lista READ lista NOTIFY listaChanged)
    Q_PROPERTY(bool buscando READ buscando NOTIFY buscandoChanged)
    Q_PROPERTY(bool bluetoothDisponible READ bluetoothDisponible CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)

public:
    explicit Aparatos(QObject *parent = nullptr);
    ~Aparatos() override;

    QVariantList lista() const { return m_lista; }
    bool buscando() const { return m_buscando; }
    bool bluetoothDisponible() const;
    QString error() const { return m_error; }

    Q_INVOKABLE void revisar();                        // USB y, si ya hay permiso, Bluetooth emparejados
    Q_INVOKABLE void pedirBluetooth();                 // pide el permiso y agrega los emparejados
    Q_INVOKABLE void buscarBle(int segundos = 10);
    Q_INVOKABLE void pararBusqueda();
    Q_INVOKABLE bool abrirAjustesBluetooth();          // para emparejar
    Q_INVOKABLE QString texto(const QString &clave) const;

signals:
    void listaChanged();
    void buscandoChanged();
    void errorChanged();

private:
    void ponerError(const QString &e);
    void leerBusqueda();

    QTimer m_reloj;
    QTimer m_relojBusqueda;
    QElapsedTimer m_desde;
    qint64 m_durar = 0;
    bool m_buscando = false;
    QVariantList m_lista;
    QVariantList m_ble;      // lo que encontró buscarBle
    QString m_error;
};

#endif // CONEXION_APARATOS_H
