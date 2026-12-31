# Plugin de conexión de datos por USB OTG y Bluetooth para Runik (se carga en tiempo de ejecución).
# Compilar con el mismo Qt que Runik (6.11.1). Ver README.md
TEMPLATE = lib
CONFIG += plugin c++17 hide_symbols release
CONFIG -= debug debug_and_release
QT = core gui qml
TARGET = runikconexion

HEADERS += src/aparatos.h src/canal.h src/chips.h src/conexion.h src/plugin.h src/sesion.h
SOURCES += src/conexion.cpp src/plugin.cpp src/sesion.cpp
android {
    HEADERS += src/android.h
    SOURCES += src/android.cpp src/aparatos.cpp src/canalble.cpp src/canalbt.cpp src/canalusb.cpp
} else {
    # Runik Linux: los puertos USB-serie del sistema. Sin Bluetooth
    HEADERS += src/puertos_linux.h
    SOURCES += src/aparatos_linux.cpp src/canal_linux.cpp
}
OTHER_FILES += plugin.json README.md compilar.sh main.qml

# Páginas de 16k (Android 15/16), igual que Runik
android: QMAKE_LFLAGS += -Wl,-z,max-page-size=16384 -Wl,-z,common-page-size=16384
