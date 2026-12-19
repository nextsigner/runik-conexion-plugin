#ifndef CONEXION_ANDROID_H
#define CONEXION_ANDROID_H

#include "chips.h"

#include <QList>
#include <QString>

#include <jni.h>
#include <QJniEnvironment>
#include <QJniObject>

// Lo que el plugin le pide a Android, por JNI (un plugin no puede traer clases Java propias).

namespace Android {

// Clase de Runik con la parte de BLE. También indica que la APK ya trae los permisos de Bluetooth.
extern const char kClaseBle[];
bool hayBluetoothEnRunik();

// Motivo de la excepción pendiente, o vacío si no hay. La da por atendida.
QString motivo(JNIEnv *env);
QJniObject contexto();
QJniObject servicio(const char *nombre);
QJniObject texto(const QString &t);
QJniObject bytes(const QByteArray &datos);
QByteArray desdeBytes(const QJniObject &arreglo);
QList<QJniObject> elementos(const QJniObject &arreglo);   // de un Object[]

// Llamadas que, a diferencia de las de QJniObject, dejan saber si Java lanzó una excepción.
// *error queda vacío si salió bien.
inline jmethodID buscarMetodo(JNIEnv *env, const QJniObject &o, const char *metodo, const char *firma, QString *error)
{
    if (!o.isValid()) {
        *error = QStringLiteral("objeto de Android no válido");
        return nullptr;
    }
    jclass clase = env->GetObjectClass(o.object());
    jmethodID id = env->GetMethodID(clase, metodo, firma);
    env->DeleteLocalRef(clase);
    if (!id)
        *error = motivo(env);
    return id;
}

template <typename... A>
void llamar(QString *error, const QJniObject &o, const char *metodo, const char *firma, A... args)
{
    error->clear();
    QJniEnvironment e;
    JNIEnv *env = e.jniEnv();
    if (jmethodID id = buscarMetodo(env, o, metodo, firma, error)) {
        env->CallVoidMethod(o.object(), id, args...);
        *error = motivo(env);
    }
}

template <typename... A>
jint entero(QString *error, const QJniObject &o, const char *metodo, const char *firma, A... args)
{
    error->clear();
    QJniEnvironment e;
    JNIEnv *env = e.jniEnv();
    jmethodID id = buscarMetodo(env, o, metodo, firma, error);
    if (!id)
        return -1;
    const jint r = env->CallIntMethod(o.object(), id, args...);
    *error = motivo(env);
    return error->isEmpty() ? r : -1;
}

template <typename... A>
QJniObject objeto(QString *error, const QJniObject &o, const char *metodo, const char *firma, A... args)
{
    error->clear();
    QJniEnvironment e;
    JNIEnv *env = e.jniEnv();
    jmethodID id = buscarMetodo(env, o, metodo, firma, error);
    if (!id)
        return QJniObject();
    jobject r = env->CallObjectMethod(o.object(), id, args...);
    *error = motivo(env);
    if (!error->isEmpty() || !r)
        return QJniObject();
    return QJniObject::fromLocalRef(r);
}

// ----- USB -----
struct AparatoUsb
{
    QString clave;       // "usb:1a86:7523": no cambia al reconectar. Si hay dos iguales, el segundo lleva "#2"
    QString nombre;
    QString ruta;        // /dev/bus/usb/...: cambia al reconectar
    Chips::Chip chip = Chips::Ninguno;
    int vid = 0;
    int pid = 0;
    QJniObject aparato;  // android.hardware.usb.UsbDevice
};
QList<AparatoUsb> leerUsb();

// Extremo "bulk" de una interfaz USB (entrada o salida). No válido si no tiene.
QJniObject extremo(const QJniObject &interfaz, bool entrada);

// ----- Bluetooth -----
QJniObject adaptador();       // BluetoothAdapter, no válido si el equipo no tiene
bool bluetoothPrendido();

} // namespace Android

#endif // CONEXION_ANDROID_H
