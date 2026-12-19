#ifndef CONEXION_CANAL_H
#define CONEXION_CANAL_H

#include "chips.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

#include <memory>

// Algo para hacer en el hilo que escribe
struct Orden
{
    enum Tipo { Datos, Lineas, Suscribir, Leer, Escribir };
    Tipo tipo = Datos;
    QByteArray datos;
    QString caracteristica;   // BLE
    bool a = false;           // Lineas: DTR. Suscribir: sí o no
    bool b = false;           // Lineas: RTS
};

// Algo que llegó del aparato. Vacío (sin bytes ni característica) = todavía nada.
struct Paquete
{
    QByteArray bytes;
    QString caracteristica;   // solo BLE, si no es un puerto serie
};

struct Opciones
{
    Chips::Formato formato;
    bool dtr = true;
    bool rts = true;
};

// Una forma de conectarse. abrir, leer y cerrar corren en el hilo de lectura, ejecutar en el de
// escritura y cortar en cualquiera.
class Canal
{
public:
    virtual ~Canal() = default;
    virtual QString abrir() = 0;                               // devuelve el error, o vacío
    virtual bool leer(Paquete *p, QString *error) = 0;         // falso: se terminó la conexión
    virtual bool ejecutar(const Orden &o, QString *error) = 0; // falso: se terminó la conexión. Con
                                                               // verdadero, error es solo un aviso
    virtual void cortar() = 0;                                 // destraba lo que esté esperando
    virtual void cerrar() = 0;
    virtual bool esSerie() const { return true; }
    virtual QStringList caracteristicas() const { return {}; }
};

std::unique_ptr<Canal> crearCanalUsb(const QString &clave, const Opciones &o);
std::unique_ptr<Canal> crearCanalBt(const QString &mac);
std::unique_ptr<Canal> crearCanalBle(const QString &mac);

#endif // CONEXION_CANAL_H
