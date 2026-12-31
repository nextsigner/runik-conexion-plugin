# runik-conexion-plugin

Plugin para [Runik](https://github.com/nextsigner/runik) que **manda y recibe datos de aparatos
electrónicos**, por cable USB (OTG) o por Bluetooth: placas Arduino y ESP32, robots, lectores OBD del auto,
impresoras de tickets, medidores de pulso, máquinas CNC y más.

Runik es una aplicación de Android que abre apps hechas en QML desde GitHub. Este plugin está escrito en
C++ y Runik lo descarga y lo carga mientras funciona: no va dentro de la APK.

## Probarlo

1. **Instalar Runik** desde [Runik Releases](https://github.com/nextsigner/runik/releases/latest):
   - `..._arm64-v8a.apk`: celulares de 64 bits, casi todos los actuales.
   - `..._armeabi-v7a.apk`: equipos de 32 bits, como algunas radios Android de auto.
2. Abrir Runik, escribir `https://github.com/nextsigner/runik-conexion-plugin` y tocar **Actualizar**.
3. Conectar un aparato y tocarlo en la lista.

**Bluetooth necesita Runik v1.12.19.0 o más nuevo.** El USB funciona también con versiones anteriores que
carguen plugins.

Para una prueba simple, cargar en un Arduino
[demo/prueba_arduino](demo/prueba_arduino/prueba_arduino.ino), conectarlo con un adaptador OTG a 9600 y
enviar `1` y `0`: prende y apaga el LED de la placa.

## A qué se conecta

| Conexión | Aparatos |
|---|---|
| **USB** | Arduino, Raspberry Pi Pico, ESP32 y todo lo que use CDC, CH340/CH341, CP210x o FTDI. Impresoras de tickets USB. |
| **Bluetooth clásico** (puerto serie, SPP) | ELM327, HC-05, HC-06, ESP32, impresoras de tickets. Primero hay que emparejarlos en Android. |
| **BLE** (bajo consumo) | HM-10, ESP32, micro:bit, ELM327 BLE, medidores de pulso, sensores. No hace falta emparejarlos. |

## Qué no hace

- Los chips PL2303 no están incluidos. En los FTDI de varios puertos se usa el primero.
- Una pulsera, cerradura o alarma puede conectar y no servir, si su fabricante no publica cómo hablarle.
- No es para pendrives, teclados, mouse ni auriculares: de esos se encarga Android.
- El teléfono tiene que admitir USB OTG. Los motores van con alimentación propia.

## Usarlo en una app

```qml
import QtQuick

Window {
    id: app
    visible: true
    property var aparatos: null
    property var con: null

    Component.onCompleted: {
        if (plugins.cargar("runik-conexion-plugin")) { crear(); return }
        plugins.instalado.connect(function (nombre, ok, error) {
            if (nombre !== "runik-conexion-plugin") return
            if (ok) crear(); else console.log(error)
        })
        plugins.instalar("runik-conexion-plugin")
    }
    function crear() {
        aparatos = Qt.createQmlObject("import runik.Conexion; Aparatos { }", app)
        con = Qt.createQmlObject("import runik.Conexion; Conexion { }", app)

        con.linea.connect(function (texto) { console.log("Llegó: " + texto) })
        con.abierta.connect(function () { con.enviarLinea("1") })
        con.cerrada.connect(function (error) { console.log("Cerrada. " + error) })

        // El primer aparato USB que sirva
        for (let a of aparatos.lista) {
            if (a.tipo !== "usb" || !a.compatible) continue
            con.aparato = a.clave
            con.baudios = 9600
            con.conectar()
            break
        }
    }
}
```

El `import` va dentro de `createQmlObject`, después de cargar el plugin: si está arriba del archivo,
la app no abre.

### `Aparatos`: a qué se puede conectar

| Miembro | Para qué |
|---|---|
| `lista` | `[{clave, tipo, nombre, texto, compatible}]`. `tipo`: `usb`, `bluetooth` o `ble`. Se actualiza sola cada 2 segundos. |
| `pedirBluetooth()` | Pide el permiso y agrega a la lista los aparatos emparejados. |
| `buscarBle(segundos)`, `pararBusqueda()`, `buscando` | Busca aparatos BLE cercanos y los agrega a la lista. |
| `abrirAjustesBluetooth()` | Abre los ajustes de Android, para emparejar. |
| `bluetoothDisponible` | Falso si el equipo no tiene Bluetooth o Runik es una versión anterior. |
| `revisar()`, `texto(clave)`, `error` | Actualizar ahora, nombre para mostrar, último error. |

La `clave` no cambia al desconectar y volver a conectar, así que se puede guardar en un `Settings`.
En Android 11 o anterior, buscar BLE necesita la ubicación prendida.

### `Conexion`: mandar y recibir

| Miembro | Para qué |
|---|---|
| `aparato` | La `clave` del aparato. |
| `conectar()`, `desconectar()` | Por USB, la primera vez Android pide permiso. |
| `conectado`, `conectando`, `error` | Estado. |
| `enviar(texto)`, `enviarLinea(texto)` | `enviarLinea` agrega `finDeLinea` (`"\n"`). Devuelven falso si no se pudo. |
| `enviarBytes(datos)` | `[255, 1]`, un `ArrayBuffer` o `"FF 01"`. |
| `linea(texto)` | Señal: llegó un renglón. Se corta en `separador` (`"\n"`; para ELM327 usar `">"`). |
| `recibido(datos)` | Señal: los datos como llegan, en un `ArrayBuffer`. |
| `aTexto(datos)`, `aHex(datos)` | Convierten un `ArrayBuffer`. |
| `abierta()`, `cerrada(error)`, `fallo(error)` | Señales. Con `fallo` la conexión sigue. |

Solo para USB, y se ponen antes de conectar: `baudios` (115200) y `formato` (`"8N1"`). `dtr` y `rts` también se
pueden cambiar estando conectado.

**BLE.** Si el aparato funciona como un puerto serie (`esSerie`), se usa igual que los demás. Si no:

| Miembro | Para qué |
|---|---|
| `caracteristicas` | Lo que ofrece: `"servicio/característica leer,escribir,suscribir"`. |
| `suscribir(c)`, `suscribir(c, false)` | Avisa cada cambio con la señal `valor`. |
| `leer(c)` | El resultado llega con `valor`. |
| `escribir(c, datos)` | Los datos, como en `enviarBytes`. |
| `valor(c, datos)` | Señal. |

`c` es un texto de `caracteristicas` o la forma corta. Un medidor de pulso: `con.suscribir("180D/2A37")`.

## Compilar

En la PC, con el mismo Qt que Runik (6.11.1):

```sh
sh compilar.sh        # 64 y 32 bits. Uno solo: sh compilar.sh 64
git add lib && git commit -m "Plugin compilado" && git push
```

Los controladores USB se pueden probar en la PC, sin teléfono:

```sh
g++ -std=c++17 pruebas/chips_prueba.cpp -o /tmp/prueba && /tmp/prueba
```

La parte de Android de BLE está en Runik (`android/src/org/unikode/runik/Ble.java`), porque un plugin no puede
traer clases Java.

## Runik Linux

También está compilado para Runik Linux (Alpine 3.24, `linux-x86_64`). Usa los puertos USB-serie del sistema (`/dev/ttyUSB0`, `/dev/ttyACM0`) y las impresoras USB. **No tiene Bluetooth ni BLE.** El usuario tiene que estar en el grupo `dialout`.

Se compila dentro de Alpine 3.24 con `sh compilar_linux.sh`. No sirve para Ubuntu ni otras distribuciones con glibc.
