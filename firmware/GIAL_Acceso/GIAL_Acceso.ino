#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <RTClib.h>
#include <QRCode.h>
#include "GIAL_Tipos.h"

// ======================================================
// GIAL - SISTEMA DE CONTROL DE ACCESO
// ESP32 + RC522 + GM65 + DS3231 + ELECTROIMAN + LITTLEFS
// ======================================================

// ---------------- WIFI ----------------
const char* SSID = "GIAL-LAB";
const char* PASSWORD = "gial1234";

WebServer server(80);

// ---------------- RFID RC522 ----------------
#define SS_PIN   5
#define RST_PIN  27
#define SCK_PIN  18
#define MISO_PIN 19
#define MOSI_PIN 23

MFRC522 rfid(SS_PIN, RST_PIN);

// ---------------- RELOJ DS3231 ----------------
#define RTC_SDA 21
#define RTC_SCL 22

RTC_DS3231 rtc;
bool rtcDisponible = false;

// ---------------- LECTOR QR GM65 ----------------
HardwareSerial lectorQR(2);

#define QR_RX 16
#define QR_TX 17

String codigoQR = "";
unsigned long ultimoDatoQR = 0;
const unsigned long PAUSA_LECTURA_QR = 100;
const int MAX_BUFFER_QR = 200;

// ---------------- ELECTROIMAN ----------------
#define PIN_ELECTROIMAN 25

// HIGH = electroiman energizado
// LOW = electroiman desenergizado
const int ELECTROIMAN_ACTIVO = HIGH;
const int ELECTROIMAN_INACTIVO = LOW;

bool electroimanAbierto = false;
unsigned long tiempoApertura = 0;
const unsigned long DURACION_APERTURA = 5000;

// ---------------- CONTROL QR ----------------
String tokenQR = "";
bool esperandoQR = false;
bool qrValidado = false;
unsigned long vencimientoQR = 0;
const unsigned long VIGENCIA_QR = 60000;

// ---------------- ESTADOS ----------------
bool esperandoTarjeta = false;
bool tarjetaDetectada = false;
bool accesoAutorizado = false;
int claseSeleccionada = -1;
String uidDetectado = "";
String mensajeAcceso = "";
Estudiante* estudianteActual = nullptr;

// ======================================================
// ALUMNOS
// ======================================================
const String UID_ALEX   = "F3:BE:B5:14";
const String UID_JOHANA = "95:DA:3B:00";
const String UID_YAHIR  = "A3:75:58:AD";

Estudiante alex   = { "Alex Andrade",     "227O01974", UID_ALEX };
Estudiante johana = { "Johana Gutierrez", "247O00507", UID_JOHANA };
Estudiante yahir  = { "Yahir Marquez",    "227O03100", UID_YAHIR };

// ======================================================
// CLASES
// ======================================================
// dia = 0 significa todos los dias.
Clase clases[] = {
  { "Programación avanzada",                 "Aula / EALF", 0,  7, 0,  8, 0 },
  { "Microcontroladores",                    "Aula / EALF", 0,  8, 0,  9, 0 },
  { "control",                               "Aula / EALF", 0,  9, 0, 10, 0 },
  { "Álgebra lineal",                        "Aula / EALF", 0, 10, 0, 11, 0 },
  { "Ecuaciones diferenciales",              "Aula / EALF", 0, 11, 0, 12, 0 },
  { "Ciencias de los materiales",            "Aula / EALF", 0, 12, 0, 13, 0 },
  { "Ahorro y Uso Eficiente de Energia",     "Aula / EALF", 0, 13, 0, 14, 0 },
  { "Termodinamica",                         "Aula / EALF", 0, 14, 0, 15, 0 },
  { "Electronica digital",                   "Aula / EALF", 0, 15, 0, 16, 0 },
  { "Formulacion y Evaluacion de Proyectos", "Aula / EALF", 0, 16, 0, 17, 0 },
  { "Ahorro y Uso Eficiente de Energia",     "Aula / EALF", 0, 17, 0, 18, 0 },
  { "Topicos de la Industria",               "Aula / EALF", 0, 18, 0, 19, 0 },
  { "Dinamica de Sistemas",                  "Aula / EALF", 0, 19, 0, 20, 0 }
};

const int NUM_CLASES = sizeof(clases) / sizeof(clases[0]);

// ======================================================
// ELECTROIMAN
// ======================================================
void bloquearAcceso() {
  digitalWrite(PIN_ELECTROIMAN, ELECTROIMAN_ACTIVO);
  electroimanAbierto = false;
  Serial.println("Electroiman energizado. Acceso bloqueado.");
}

void abrirAcceso() {
  digitalWrite(PIN_ELECTROIMAN, ELECTROIMAN_INACTIVO);
  electroimanAbierto = true;
  tiempoApertura = millis();
  Serial.println("ACCESO AUTORIZADO. Electroiman desenergizado.");
}

void actualizarElectroiman() {
  if (electroimanAbierto && millis() - tiempoApertura >= DURACION_APERTURA) {
    bloquearAcceso();
    Serial.println("Tiempo de apertura terminado. Acceso nuevamente bloqueado.");
  }
}

// ======================================================
// GENERACION DEL TOKEN Y SVG QR
// ======================================================
String generarTokenQR() {
  char token[25];
  snprintf(token, sizeof(token), "%08lX%08lX", (unsigned long)esp_random(), (unsigned long)esp_random());
  return String(token);
}

String generarSVGQR(const String& contenido) {
  const uint8_t versionQR = 3;
  uint8_t datosQR[qrcode_getBufferSize(versionQR)];
  QRCode qr;
  qrcode_initText(&qr, datosQR, versionQR, ECC_LOW, contenido.c_str());

  const int margen = 4;
  const int lado = qr.size + margen * 2;
  String svg;
  svg.reserve(6000);

  svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 " + String(lado) + " " + String(lado) + "' width='400' height='400' shape-rendering='crispEdges'>";
  svg += "<rect width='100%' height='100%' fill='white'/>";
  svg += "<path fill='black' d='";

  for (uint8_t y = 0; y < qr.size; y++) {
    for (uint8_t x = 0; x < qr.size; x++) {
      if (qrcode_getModule(&qr, x, y)) {
        svg += "M" + String(x + margen) + "," + String(y + margen) + "h1v1h-1z";
      }
    }
  }
  svg += "'/></svg>";
  return svg;
}

void servirQR() {
  if (!esperandoQR || tokenQR.length() == 0) {
    server.send(404, "text/plain", "No hay codigo QR activo.");
    return;
  }
  String svg = generarSVGQR(tokenQR);
  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.sendHeader("Pragma", "no-cache");
  server.send(200, "image/svg+xml", svg);
}

// ======================================================
// HORARIO DEL DS3231
// ======================================================
bool estaEnHorario(int indice) {
  if (!rtcDisponible || indice < 0 || indice >= NUM_CLASES) return false;

  DateTime ahora = rtc.now();
  Clase c = clases[indice];

  if (c.dia != 0) {
    int diaSemana = ahora.dayOfTheWeek();
    int diaActual = diaSemana == 0 ? 7 : diaSemana;
    if (diaActual != c.dia) return false;
  }

  int minutosActuales = ahora.hour() * 60 + ahora.minute();
  int minutosInicio = c.horaInicio * 60 + c.minutoInicio;
  int minutosFin = c.horaFin * 60 + c.minutoFin;

  return (minutosActuales >= minutosInicio && minutosActuales < minutosFin);
}

String formatearHora(int hora, int minuto) {
  String resultado = hora < 10 ? "0" : "";
  resultado += String(hora) + ":";
  if (minuto < 10) resultado += "0";
  resultado += String(minuto);
  return resultado;
}

// ======================================================
// IDENTIFICACION DEL ALUMNO Y PROCESO RFID
// ======================================================
Estudiante* identificarAlumno(String uid) {
  uid.trim();
  uid.toUpperCase();
  if (uid == UID_ALEX)   return &alex;
  if (uid == UID_JOHANA) return &johana;
  if (uid == UID_YAHIR)  return &yahir;
  return nullptr;
}

void procesarTarjeta() {
  String uid = "";
  for (byte i = 0; i < rfid.uid.size; i++) {
    if (rfid.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(rfid.uid.uidByte[i], HEX);
    if (i < rfid.uid.size - 1) uid += ":";
  }
  uid.toUpperCase();
  uidDetectado = uid;
  tarjetaDetectada = true;
  accesoAutorizado = false;

  Serial.println("\n============================\nTARJETA DETECTADA: " + uid);

  if (claseSeleccionada < 0) {
    mensajeAcceso = "Selecciona una clase.";
    esperandoTarjeta = false;
    return;
  }

  Estudiante* candidato = identificarAlumno(uid);
  if (candidato == nullptr) {
    mensajeAcceso = "Tarjeta no registrada.";
    esperandoTarjeta = false;
    estudianteActual = nullptr;
    Serial.println(mensajeAcceso);
    return;
  }

  estudianteActual = candidato;
  Serial.println("ALUMNO: " + estudianteActual->nombre + " | CONTROL: " + estudianteActual->control);

  if (!rtcDisponible) {
    mensajeAcceso = "Error: DS3231 no disponible.";
    esperandoTarjeta = false;
    Serial.println(mensajeAcceso);
    return;
  }

  if (!estaEnHorario(claseSeleccionada)) {
    DateTime ahora = rtc.now();
    Clase clase = clases[claseSeleccionada];
    mensajeAcceso = "Fuera de horario. Reloj DS3231: " +
                    formatearHora(ahora.hour(), ahora.minute()) +
                    "; horario de la clase: " +
                    formatearHora(clase.horaInicio, clase.minutoInicio) + "-" +
                    formatearHora(clase.horaFin, clase.minutoFin) + ".";
    esperandoTarjeta = false;
    Serial.println(mensajeAcceso);
    return;
  }

  tokenQR = generarTokenQR();
  esperandoQR = true;
  qrValidado = false;
  esperandoTarjeta = false;
  vencimientoQR = millis() + VIGENCIA_QR;
  mensajeAcceso = "RFID validado. Escanea el QR con el GM65.";

  Serial.println("RFID CORRECTO. QR TEMPORAL: " + tokenQR);
}

void revisarRFID() {
  if (!esperandoTarjeta) return;
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;

  procesarTarjeta();
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

// ======================================================
// LECTURA Y VALIDACION GM65
// ======================================================
String normalizarQR(String lectura) {
  lectura.trim();
  lectura.toUpperCase();
  String resultado = "";
  for (unsigned int i = 0; i < lectura.length(); i++) {
    char c = lectura.charAt(i);
    if (c >= 33 && c <= 126) resultado += c;
  }
  return resultado;
}

void procesarLecturaQR(String lectura) {
  String codigoLeido = normalizarQR(lectura);
  if (codigoLeido.length() == 0 || !esperandoQR) return;

  if ((long)(millis() - vencimientoQR) >= 0) {
    esperandoQR = false;
    tokenQR = "";
    esperandoTarjeta = true;
    tarjetaDetectada = false;
    estudianteActual = nullptr;
    mensajeAcceso = "QR vencido. Presenta nuevamente tu RFID.";
    Serial.println("QR VENCIDO.");
    return;
  }

  String tokenEsperado = tokenQR;
  tokenEsperado.toUpperCase();

  if (codigoLeido == tokenEsperado &&
      estudianteActual != nullptr &&
      claseSeleccionada >= 0 &&
      claseSeleccionada < NUM_CLASES &&
      estaEnHorario(claseSeleccionada)) {
    esperandoQR = false;
    qrValidado = true;
    tokenQR = "";
    accesoAutorizado = true;
    mensajeAcceso = "Acceso autorizado correctamente.";
    abrirAcceso();
  } else {
    mensajeAcceso = "QR incorrecto. Intenta nuevamente.";
    Serial.println("QR INCORRECTO.");
  }
}

void revisarLectorQR() {
  while (lectorQR.available() > 0) {
    char dato = (char)lectorQR.read();
    ultimoDatoQR = millis();

    if (dato == '\n') {
      if (codigoQR.length() > 0) {
        String lectura = codigoQR;
        codigoQR = "";
        procesarLecturaQR(lectura);
      }
    } else if (dato != '\r') {
      if (codigoQR.length() < MAX_BUFFER_QR) {
        codigoQR += dato;
      } else {
        Serial.println("ERROR: BUFFER QR LLENO.");
        codigoQR = "";
      }
    }
  }

  if (codigoQR.length() > 0 && millis() - ultimoDatoQR >= PAUSA_LECTURA_QR) {
    String lectura = codigoQR;
    codigoQR = "";
    procesarLecturaQR(lectura);
  }
}

// ======================================================
// UTILIDADES JSON Y ARCHIVOS ESTÁTICOS (LITTLEFS)
// ======================================================
String escaparJSON(String texto) {
  String resultado = "";
  for (unsigned int i = 0; i < texto.length(); i++) {
    char c = texto.charAt(i);
    if (c == '"' || c == '\\') {
      resultado += '\\';
      resultado += c;
    } else if (c == '\n') {
      resultado += "\\n";
    } else if (c == '\r') {
      resultado += "\\r";
    } else if ((uint8_t)c >= 32) {
      resultado += c;
    }
  }
  return resultado;
}

void servirArchivo(const char* ruta, const char* tipoMime) {
  File archivo = LittleFS.open(ruta, "r");
  if (!archivo) {
    server.send(404, "text/plain", "Archivo no encontrado en LittleFS.");
    return;
  }
  server.streamFile(archivo, tipoMime);
  archivo.close();
}

// ======================================================
// ENDPOINTS API WEB
// ======================================================
void handleClases() {
  String json = "[";
  for (int i = 0; i < NUM_CLASES; i++) {
    if (i > 0) json += ",";
    String horario = formatearHora(clases[i].horaInicio, clases[i].minutoInicio) + "-" +
                     formatearHora(clases[i].horaFin, clases[i].minutoFin);
    json += "{\"id\":" + String(i) + ",";
    json += "\"nombre\":\"" + escaparJSON(clases[i].nombre) + "\",";
    json += "\"horario\":\"" + horario + "\"}";
  }
  json += "]";
  server.send(200, "application/json; charset=utf-8", json);
}

void handleEstado() {
  String nombreClase = (claseSeleccionada >= 0 && claseSeleccionada < NUM_CLASES)
                         ? clases[claseSeleccionada].nombre : "";
  String nombreAlumno = estudianteActual ? estudianteActual->nombre : "";
  String numControl   = estudianteActual ? estudianteActual->control : "";

  String json = "{";
  json += "\"claseSeleccionada\":" + String(claseSeleccionada) + ",";
  json += "\"claseNombre\":\"" + escaparJSON(nombreClase) + "\",";
  json += "\"esperandoTarjeta\":" + String(esperandoTarjeta ? "true" : "false") + ",";
  json += "\"esperandoQR\":" + String(esperandoQR ? "true" : "false") + ",";
  json += "\"autorizado\":" + String(accesoAutorizado ? "true" : "false") + ",";
  json += "\"electroimanAbierto\":" + String(electroimanAbierto ? "true" : "false") + ",";
  json += "\"tarjetaDetectada\":" + String(tarjetaDetectada ? "true" : "false") + ",";
  json += "\"alumno\":\"" + escaparJSON(nombreAlumno) + "\",";
  json += "\"control\":\"" + escaparJSON(numControl) + "\",";
  json += "\"tokenQR\":\"" + escaparJSON(tokenQR) + "\",";
  json += "\"mensaje\":\"" + escaparJSON(mensajeAcceso) + "\"";
  json += "}";

  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.send(200, "application/json; charset=utf-8", json);
}

void seleccionarClase() {
  if (!server.hasArg("clase")) {
    server.send(400, "text/plain", "Falta parametro clase.");
    return;
  }

  int nueva = server.arg("clase").toInt();
  if (nueva < 0 || nueva >= NUM_CLASES) {
    server.send(400, "text/plain", "Clase invalida.");
    return;
  }

  if (electroimanAbierto) {
    server.send(409, "text/plain", "Espera a que la puerta vuelva a bloquearse.");
    return;
  }

  claseSeleccionada = nueva;
  estudianteActual = nullptr;
  tarjetaDetectada = false;
  accesoAutorizado = false;
  esperandoQR = false;
  qrValidado = false;
  tokenQR = "";
  uidDetectado = "";
  codigoQR = "";
  esperandoTarjeta = true;
  mensajeAcceso = "";

  server.send(200, "text/plain", "OK");
}

void ajustarRelojDesdeCliente() {
  if (!rtcDisponible) {
    server.send(503, "text/plain; charset=utf-8", "DS3231 no disponible. Revisa las conexiones I2C.");
    return;
  }
  if (!server.hasArg("epoch")) {
    server.send(400, "text/plain; charset=utf-8", "Falta la hora del dispositivo.");
    return;
  }

  String valorEpoch = server.arg("epoch");
  char* fin = nullptr;
  unsigned long epoch = strtoul(valorEpoch.c_str(), &fin, 10);

  if (valorEpoch.length() == 0 || fin == valorEpoch.c_str() || *fin != '\0' ||
      epoch < 1609459200UL || epoch > 4102444799UL) {
    server.send(400, "text/plain; charset=utf-8", "La hora recibida no es valida.");
    return;
  }

  rtc.adjust(DateTime((uint32_t)epoch));
  DateTime ahora = rtc.now();

  char fechaHora[24];
  snprintf(fechaHora, sizeof(fechaHora), "%04d-%02d-%02d %02d:%02d:%02d",
           ahora.year(), ahora.month(), ahora.day(), ahora.hour(), ahora.minute(), ahora.second());

  Serial.println("RTC sincronizado: " + String(fechaHora));
  server.send(200, "text/plain; charset=utf-8", String("Reloj sincronizado: ") + fechaHora);
}

void resetearEstado() {
  if (electroimanAbierto) {
    server.send(409, "text/plain", "Espera a que termine la apertura.");
    return;
  }

  claseSeleccionada = -1;
  estudianteActual = nullptr;
  esperandoTarjeta = false;
  tarjetaDetectada = false;
  accesoAutorizado = false;
  esperandoQR = false;
  qrValidado = false;
  tokenQR = "";
  uidDetectado = "";
  mensajeAcceso = "";
  codigoQR = "";

  server.send(200, "text/plain", "OK");
}

// ======================================================
// CONFIGURACION
// ======================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n====================================\nGIAL INICIANDO\n====================================");

  // ---------------- LITTLEFS ----------------
  if (!LittleFS.begin(true)) {
    Serial.println("ERROR: No se pudo montar LittleFS.");
  } else {
    Serial.println("LittleFS montado correctamente.");
  }

  // ---------------- ELECTROIMAN ----------------
  pinMode(PIN_ELECTROIMAN, OUTPUT);
  bloquearAcceso();

  // ---------------- RELOJ DS3231 ----------------
  Wire.begin(RTC_SDA, RTC_SCL);
  rtcDisponible = rtc.begin();
  if (!rtcDisponible) {
    Serial.println("ERROR: DS3231 no detectado.");
  } else {
    if (rtc.lostPower()) {
      rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
      Serial.println("Reloj ajustado a fecha de compilacion.");
    }
    DateTime ahora = rtc.now();
    Serial.printf("RTC: %04d-%02d-%02d %02d:%02d:%02d\n",
                  ahora.year(), ahora.month(), ahora.day(), ahora.hour(), ahora.minute(), ahora.second());
  }

  // ---------------- GM65 ----------------
  lectorQR.begin(9600, SERIAL_8N1, QR_RX, QR_TX);
  codigoQR = "";
  while (lectorQR.available()) lectorQR.read();
  Serial.println("GM65 iniciado en UART2 (9600 baudios, RX:16, TX:17).");

  // ---------------- RFID RC522 ----------------
  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(100);
  Serial.println("RC522 iniciado.");

  // ---------------- WIFI ----------------
  WiFi.mode(WIFI_AP);
  WiFi.softAP(SSID, PASSWORD);
  Serial.println("Red WiFi: GIAL-LAB | IP: " + WiFi.softAPIP().toString());

  // ---------------- RUTAS ESTÁTICAS (LITTLEFS) ----------------
  server.on("/",          HTTP_GET, []() { servirArchivo("/index.html", "text/html; charset=utf-8"); });
  server.on("/style.css", HTTP_GET, []() { servirArchivo("/style.css",  "text/css; charset=utf-8"); });
  server.on("/app.js",    HTTP_GET, []() { servirArchivo("/app.js",     "application/javascript; charset=utf-8"); });

  // ---------------- RUTAS API ----------------
  server.on("/clases",         HTTP_GET, handleClases);
  server.on("/estado",         HTTP_GET, handleEstado);
  server.on("/qr.svg",         HTTP_GET, servirQR);
  server.on("/ajustar-reloj",  HTTP_GET, ajustarRelojDesdeCliente);
  server.on("/seleccionar",    HTTP_GET, seleccionarClase);
  server.on("/cancelar",       HTTP_GET, resetearEstado);
  server.on("/reiniciar",      HTTP_GET, resetearEstado);

  server.begin();
  Serial.println("Servidor web iniciado en http://192.168.4.1");
}

// ======================================================
// BUCLE PRINCIPAL
// ======================================================
void loop() {
  server.handleClient();
  revisarRFID();
  revisarLectorQR();
  actualizarElectroiman();

  if (esperandoQR && (long)(millis() - vencimientoQR) >= 0) {
    esperandoQR = false;
    tokenQR = "";
    esperandoTarjeta = true;
    tarjetaDetectada = false;
    estudianteActual = nullptr;
    codigoQR = "";
    mensajeAcceso = "QR vencido. Presenta nuevamente tu tarjeta.";
    Serial.println("QR VENCIDO. Presenta nuevamente tu RFID.");
  }

  delay(5);
}
