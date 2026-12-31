#ifndef CONEXION_PUERTOS_LINUX_H
#define CONEXION_PUERTOS_LINUX_H

#include <QList>
#include <QString>

// Un puerto USB-serie de Linux. El chip lo maneja el sistema.
struct Puerto
{
    QString clave;      // "usb:1a86:7523", igual que en Android
    QString nombre;
    QString ruta;       // /dev/ttyUSB0
    QString chip;
    bool serie = true;  // falso: impresora
};
QList<Puerto> leerPuertos();

#endif // CONEXION_PUERTOS_LINUX_H
