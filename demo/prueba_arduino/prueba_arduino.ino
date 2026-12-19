// Prueba de runik-conexion-plugin con un Arduino (Uno, Nano, Mega, Leonardo...) a 9600 baudios.
// Cada 2 segundos manda un renglón. Si recibe "1" prende el LED de la placa y con "0" lo apaga.

unsigned long ultimo = 0;
int cuenta = 0;

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  Serial.begin(9600);
  Serial.println("Arduino listo");
}

void loop() {
  if (Serial.available()) {
    String orden = Serial.readStringUntil('\n');
    orden.trim();
    if (orden == "1") {
      digitalWrite(LED_BUILTIN, HIGH);
      Serial.println("LED prendido");
    } else if (orden == "0") {
      digitalWrite(LED_BUILTIN, LOW);
      Serial.println("LED apagado");
    } else {
      Serial.println("Recibido: " + orden);
    }
  }
  if (millis() - ultimo >= 2000) {
    ultimo = millis();
    Serial.println("Hola Runik " + String(++cuenta));
  }
}
