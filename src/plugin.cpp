#include "plugin.h"
#include "aparatos.h"
#include "conexion.h"
#include <qqml.h>

bool RunikConexionPlugin::registrar()
{
    static const char modulo[] = "runik.Conexion";
    return qmlRegisterType<Aparatos>(modulo, 1, 0, "Aparatos") >= 0
           && qmlRegisterType<Conexion>(modulo, 1, 0, "Conexion") >= 0;
}
