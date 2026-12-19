import QtQuick
import QtCore

// Prueba del plugin de conexión. Abrir este repositorio con Runik (Actualizar) descarga la última
// versión del plugin, lo carga y muestra los aparatos conectados. Al tocar uno se conecta y se ve lo que manda.
Window {
    id: app
    visible: true
    width: 540
    height: 960
    visibility: Qt.platform.os === 'android' ? Window.FullScreen : Window.Windowed
    title: "Conexión"
    color: 'black'

    readonly property string nombrePlugin: "runik-conexion-plugin"
    property int fs: Math.min(width, height) * 0.06
    property var aparatos: null
    property var con: null
    readonly property bool listo: aparatos !== null && con !== null
    readonly property bool enTerminal: listo && (con.conectado || con.conectando)
    property string estado: "Cargando..."

    readonly property var velocidades: [9600, 19200, 38400, 57600, 115200, 230400]
    readonly property var finales: [{ t: "\n", n: "LF" }, { t: "\r\n", n: "CR LF" }, { t: "\r", n: "CR" }, { t: "", n: "ninguno" }]

    property string recibido: ""     // lo que se ve
    property string nuevo: ""        // lo que llegó desde la última vez que se actualizó la pantalla
    property var colaElm: []

    Settings {
        id: cfg
        category: 'runik_conexion'
        property int baudios: 9600
        property int fin: 0
    }

    Component.onCompleted: Qt.callLater(cargar)

    function cargar() {
        if (typeof plugins === 'undefined') {
            estado = "Esta versión de Runik no carga plugins. Hay que instalar la APK nueva."
            return
        }
        if (!plugins.cargar(nombrePlugin)) {
            estado = plugins.error
            return
        }
        try {
            aparatos = Qt.createQmlObject('import runik.Conexion; Aparatos { }', app, 'aparatos')
            con = Qt.createQmlObject('import runik.Conexion; Conexion { }', app, 'conexion')
        } catch (e) {
            estado = "No se pudo iniciar el plugin: " + e
            return
        }
        con.recibido.connect(function (datos) { nuevo += con.aTexto(datos) })
        con.linea.connect(respondioElm)
        con.valor.connect(llegoValor)
        con.abierta.connect(function () { avisar("Conectado") })
        con.fallo.connect(avisar)
        con.cerrada.connect(function (error) { avisar(error === "" ? "Desconectado" : error) })
        estado = "Conectá un aparato por USB o buscá uno por Bluetooth"
        if (aparatos.bluetoothDisponible) aparatos.pedirBluetooth()
    }

    function avisar(texto) {
        estado = texto
        if (typeof accesibilidad !== 'undefined') accesibilidad.anunciar(texto)
    }
    function anotar(texto) { nuevo += (recibido + nuevo === "" || (recibido + nuevo).endsWith("\n") ? "" : "\n") + texto + "\n" }

    function conectar(aparato) {
        aparatos.pararBusqueda()
        recibido = ""
        nuevo = ""
        colaElm = []
        con.aparato = aparato.clave
        con.baudios = cfg.baudios
        con.separador = "\n"
        con.finDeLinea = finales[cfg.fin].t
        estado = "Conectando con " + aparato.texto + "..."
        con.conectar()
    }
    function enviar() {
        if (!con.conectado || !con.esSerie) return
        con.finDeLinea = finales[cfg.fin].t
        if (con.enviarLinea(entrada.text)) {
            anotar("> " + entrada.text)
            entrada.text = ""
        } else avisar(con.error)
    }

    // ELM327: cada respuesta termina en ">". Se manda una orden, se espera la respuesta y va la siguiente.
    function probarElm() {
        con.separador = ">"
        colaElm = ["ATE0", "ATSP0", "0100", "010C", "0105"]
        anotar("Consultando al auto...")
        con.enviar("ATZ\r")
    }
    function respondioElm(texto) {
        if (con.separador !== ">") return
        const t = texto.replace(/[^0-9A-Fa-f]/g, '').toUpperCase()
        let m = t.match(/410C([0-9A-F]{4})/)
        if (m) anotar("Motor: " + Math.round(parseInt(m[1], 16) / 4) + " vueltas por minuto")
        m = t.match(/4105([0-9A-F]{2})/)
        if (m) anotar("Refrigerante: " + (parseInt(m[1], 16) - 40) + " grados")
        if (colaElm.length > 0) con.enviar(colaElm.shift() + "\r")
        else con.separador = "\n"
    }

    // BLE
    function corto(c) {
        const base = /0000([0-9a-f]{4})-0000-1000-8000-00805f9b34fb/g
        return c.split(' ')[0].replace(base, '$1').toUpperCase()
    }
    function tocarCaracteristica(c) {
        if (c.indexOf("suscribir") >= 0) {
            if (con.suscribir(c)) anotar("Suscripto a " + corto(c))
        } else if (c.indexOf("leer") >= 0) con.leer(c)
        else avisar("Esta característica solo recibe órdenes")
    }
    function llegoValor(c, datos) {
        const d = new Uint8Array(datos)
        if (corto(c) === "180D/2A37" && d.length >= 2)       // medidor de pulso
            anotar("Pulso: " + (d[0] & 1 && d.length >= 3 ? d[1] + d[2] * 256 : d[1]))
        else if (corto(c) === "180F/2A19" && d.length >= 1)  // batería
            anotar("Batería: " + d[0] + " %")
        else
            anotar(corto(c) + ": " + con.aHex(datos))
    }

    Timer {
        interval: 150
        repeat: true
        running: app.listo
        onTriggered: {
            if (app.nuevo === "") return
            app.recibido = (app.recibido + app.nuevo.replace(/\r\n?/g, "\n")).slice(-3000)
            app.nuevo = ""
            zonaTexto.contentY = Math.max(0, zonaTexto.contentHeight - zonaTexto.height)
        }
    }

    component Texto: Text {
        width: parent ? parent.width : 100
        color: 'white'
        font.pixelSize: app.fs
        font.bold: true
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
        Accessible.role: Accessible.StaticText
        Accessible.name: text
    }
    component Boton: Rectangle {
        id: boton
        property string texto: ""
        signal tocado()
        width: parent ? parent.width : 100
        height: Math.max(app.fs * 2.6, rotulo.contentHeight + app.fs)
        radius: app.fs * 0.3
        color: zona.pressed ? 'white' : 'black'
        border.color: 'white'
        border.width: 2
        opacity: enabled ? 1 : 0.4
        Text {
            id: rotulo
            anchors.centerIn: parent
            width: parent.width - app.fs
            text: boton.texto
            color: zona.pressed ? 'black' : 'white'
            font.pixelSize: app.fs
            font.bold: true
            wrapMode: Text.Wrap
            horizontalAlignment: Text.AlignHCenter
            Accessible.ignored: true
        }
        MouseArea {
            id: zona
            anchors.fill: parent
            onClicked: boton.tocado()
        }
        Accessible.role: Accessible.Button
        Accessible.name: texto
        Accessible.focusable: true
        Accessible.onPressAction: if (boton.enabled) boton.tocado()
    }

    // ---------- Lista de aparatos ----------
    Flickable {
        visible: !app.enTerminal
        anchors.fill: parent
        anchors.margins: app.fs
        contentWidth: width
        contentHeight: colLista.height
        clip: true
        Column {
            id: colLista
            width: parent.width
            spacing: app.fs * 0.6

            Texto { text: "Conexión"; font.pixelSize: app.fs * 1.5 }
            Texto { text: app.estado }
            Texto {
                visible: text !== ""
                text: app.listo ? app.aparatos.error : ""
            }
            Repeater {
                model: app.listo ? app.aparatos.lista : []
                Boton {
                    required property var modelData
                    enabled: modelData.compatible
                    texto: modelData.texto
                    onTocado: app.conectar(modelData)
                }
            }
            Boton {
                enabled: app.listo
                texto: "Velocidad USB: " + cfg.baudios
                onTocado: cfg.baudios = app.velocidades[(app.velocidades.indexOf(cfg.baudios) + 1) % app.velocidades.length]
            }
            Boton {
                enabled: app.listo && app.aparatos.bluetoothDisponible
                texto: app.listo && app.aparatos.buscando ? "PARAR BÚSQUEDA" : "BUSCAR BLE"
                onTocado: app.aparatos.buscando ? app.aparatos.pararBusqueda() : app.aparatos.buscarBle(15)
            }
            Boton {
                enabled: app.listo && app.aparatos.bluetoothDisponible
                texto: "Emparejar un aparato Bluetooth"
                onTocado: app.aparatos.abrirAjustesBluetooth()
            }
            Texto {
                visible: app.listo && !app.aparatos.bluetoothDisponible
                text: "Sin Bluetooth: hay que instalar la APK nueva de Runik. El USB funciona igual."
            }
            Boton {
                texto: "CERRAR"
                onTocado: Qt.quit()
            }
        }
    }

    // ---------- Conectado ----------
    Column {
        id: arriba
        visible: app.enTerminal
        x: app.fs
        y: app.fs
        width: parent.width - app.fs * 2
        spacing: app.fs * 0.5
        Texto { text: app.estado }
        Boton {
            texto: app.listo && app.con.conectando ? "CANCELAR" : "DESCONECTAR"
            onTocado: app.con.desconectar()
        }
    }
    Rectangle {
        visible: app.enTerminal
        anchors { left: parent.left; right: parent.right; top: arriba.bottom; bottom: abajo.top; margins: app.fs * 0.5 }
        color: 'black'
        border.color: 'white'
        border.width: 1
        Flickable {
            id: zonaTexto
            anchors.fill: parent
            anchors.margins: app.fs * 0.4
            contentWidth: width
            contentHeight: textoRecibido.height
            clip: true
            Texto {
                id: textoRecibido
                horizontalAlignment: Text.AlignLeft
                wrapMode: Text.Wrap
                textFormat: Text.PlainText
                text: app.recibido
            }
        }
    }
    Column {
        id: abajo
        visible: app.enTerminal
        x: app.fs
        width: parent.width - app.fs * 2
        // El teclado en pantalla no tiene que tapar lo que se escribe
        y: parent.height - height - app.fs
           - (Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle.height / Screen.devicePixelRatio : 0)
        spacing: app.fs * 0.5

        // Aparato BLE que no es un puerto serie: una fila por característica
        ListView {
            visible: app.listo && app.con.conectado && !app.con.esSerie
            width: parent.width
            height: visible ? app.height * 0.4 : 0
            clip: true
            spacing: app.fs * 0.4
            model: app.listo ? app.con.caracteristicas : []
            delegate: Boton {
                required property string modelData
                width: ListView.view.width
                texto: app.corto(modelData) + " " + modelData.split(' ').slice(1).join(' ')
                onTocado: app.tocarCaracteristica(modelData)
            }
        }

        Rectangle {
            visible: app.listo && app.con.esSerie
            width: parent.width
            height: app.fs * 2.6
            color: 'black'
            border.color: 'white'
            border.width: 2
            TextInput {
                id: entrada
                anchors.fill: parent
                anchors.margins: app.fs * 0.5
                verticalAlignment: TextInput.AlignVCenter
                color: 'white'
                font.pixelSize: app.fs
                font.bold: true
                clip: true
                inputMethodHints: Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
                onAccepted: app.enviar()
                Accessible.role: Accessible.EditableText
                Accessible.name: "Texto para enviar"
            }
        }
        Boton {
            visible: app.listo && app.con.esSerie
            texto: "ENVIAR"
            onTocado: app.enviar()
        }
        Row {
            visible: app.listo && app.con.esSerie
            width: parent.width
            spacing: app.fs * 0.5
            Boton {
                width: (parent.width - parent.spacing) / 2
                texto: "Fin: " + app.finales[cfg.fin].n
                onTocado: cfg.fin = (cfg.fin + 1) % app.finales.length
            }
            Boton {
                width: (parent.width - parent.spacing) / 2
                texto: "ELM327"
                Accessible.name: "Probar ELM327: lee vueltas y temperatura del auto"
                onTocado: app.probarElm()
            }
        }
    }
}
