#include <WiFi.h>
#include <WebServer.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SPI.h>
#include <MFRC522.h>
#include <Wire.h>
#include <RTClib.h>
#include <QRCode.h>
#include "GIAL_Tipos.h"

// ======================================================
// GIAL - SISTEMA DE CONTROL DE ACCESO E INVENTARIO
// ESP32 + RC522 + GM65 + DS3231 + ELECTROIMAN + LITTLEFS
// ======================================================

const char* SSID = "GIAL-LAB";
const char* PASSWORD = "gial1234";

const char* ADMIN_USER = "AdminLabMyF";
const char* ADMIN_PASS = "Admin@1234";

WebServer server(80);
Preferences preferencias;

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

// ---------------- SUBIDA DE FOTOS ----------------
const size_t MAX_FOTO_BYTES = 180 * 1024;
const char* FOTO_TEMP = "/temporal.jpg";
bool fotoValida = false;
String tipoFotoActual = "";
File archivoSubida;
size_t bytesFotoRecibidos = 0;

// ---------------- ALUMNOS ----------------
const String UID_ALEX   = "F3:BE:B5:14";
const String UID_JOHANA = "95:DA:3B:00";
const String UID_YAHIR  = "A3:75:58:AD";

Estudiante alex   = { "Alex Andrade",     "227O01974", UID_ALEX };
Estudiante johana = { "Johana Gutierrez", "247O00507", UID_JOHANA };
Estudiante yahir  = { "Yahir Marquez",    "227O03100", UID_YAHIR };

// ---------------- CLASES ----------------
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

// ---------------- INVENTARIO Y ARCHIVOS ----------------
const int NUM_HERRAMIENTAS = 4;
String herramientas[NUM_HERRAMIENTAS] = {
  "PLC",
  "Fuente de alimentacion",
  "Cable de programacion",
  "Multimetro"
};
int inventario[NUM_HERRAMIENTAS] = { 5, 5, 8, 6 };

const char* ARCH_PRESTAMOS         = "/prestamos.txt";
const char* ARCH_HISTORIAL         = "/historial.txt";
const char* ARCH_RESPONSABILIDADES = "/responsabilidades.txt";
const char* ARCH_SALIDAS           = "/salidas.txt";

// ======================================================
// UTILIDADES DE TEXTO Y ARCHIVOS
// ======================================================
String limpiarCampo(String s) {
  s.replace("|", "/");
  s.replace("\r", " ");
  s.replace("\n", " ");
  return s;
}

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

String leerArchivoTexto(const char* ruta) {
  File f = LittleFS.open(ruta, "r");
  if (!f) return "";
  String contenido = f.readString();
  f.close();
  return contenido;
}

void anexarLinea(const char* ruta, const String& linea) {
  File f = LittleFS.open(ruta, "a");
  if (!f) return;
  f.println(linea);
  f.close();
}

void inicializarArchivos() {
  const char* rutas[] = {
    ARCH_PRESTAMOS,
    ARCH_HISTORIAL,
    ARCH_RESPONSABILIDADES,
    ARCH_SALIDAS
  };
  for (int i = 0; i < 4; i++) {
    if (!LittleFS.exists(rutas[i])) {
      File f = LittleFS.open(rutas[i], "w");
      if (f) f.close();
    }
  }
}

void inicializarInventario() {
  preferencias.begin("inventario", false);
  for (int i = 0; i < NUM_HERRAMIENTAS; i++) {
    String clave = "h" + String(i);
    if (!preferencias.isKey(clave.c_str())) {
      preferencias.putInt(clave.c_str(), inventario[i]);
    }
    inventario[i] = preferencias.getInt(clave.c_str(), inventario[i]);
  }
  preferencias.end();
}

void guardarInventario() {
  preferencias.begin("inventario", false);
  for (int i = 0; i < NUM_HERRAMIENTAS; i++) {
    String clave = "h" + String(i);
    preferencias.putInt(clave.c_str(), inventario[i]);
  }
  preferencias.end();
}

int siguienteIdPrestamo() {
  preferencias.begin("gial", false);
  int id = preferencias.getInt("ultimoId", 0) + 1;
  preferencias.putInt("ultimoId", id);
  preferencias.end();
  return id;
}

// Plazo de reposición entre 15 y 30 días naturales según el material
int plazoReposicionDias(int indice) {
  if (indice == 2) return 15; // Cable de programacion
  if (indice == 1) return 20; // Fuente de alimentacion
  return 30;                  // PLC y Multimetro
}

int indiceHerramienta(const String& nombre) {
  for (int i = 0; i < NUM_HERRAMIENTAS; i++) {
    if (herramientas[i] == nombre) return i;
  }
  return -1;
}

String serializarPrestamo(const Prestamo& p) {
  return String(p.id) + "|" + limpiarCampo(p.control) + "|" +
         limpiarCampo(p.alumno) + "|" + limpiarCampo(p.herramienta) + "|" +
         limpiarCampo(p.clase) + "|" + limpiarCampo(p.actividad) + "|" +
         p.fotoPrestamo + "|" + p.fotoDevolucion + "|" + p.estado + "|" +
         String(p.plazoDias) + "|" + limpiarCampo(p.descripcionDano);
}

bool separarPrestamo(String linea, Prestamo& p) {
  String campos[11];
  int inicio = 0;
  for (int i = 0; i < 10; i++) {
    int pos = linea.indexOf('|', inicio);
    if (pos < 0) return false;
    campos[i] = linea.substring(inicio, pos);
    inicio = pos + 1;
  }
  campos[10] = linea.substring(inicio);

  p.id = campos[0].toInt();
  p.control = campos[1];
  p.alumno = campos[2];
  p.herramienta = campos[3];
  p.clase = campos[4];
  p.actividad = campos[5];
  p.fotoPrestamo = campos[6];
  p.fotoDevolucion = campos[7];
  p.estado = campos[8];
  p.plazoDias = campos[9].toInt();
  p.descripcionDano = campos[10];
  return true;
}

bool buscarPrestamo(int id, Prestamo& resultado) {
  File f = LittleFS.open(ARCH_PRESTAMOS, "r");
  if (!f) return false;
  bool encontrado = false;
  while (f.available()) {
    String linea = f.readStringUntil('\n');
    linea.trim();
    Prestamo p;
    if (linea.length() && separarPrestamo(linea, p) && p.id == id) {
      resultado = p;
      encontrado = true;
      break;
    }
  }
  f.close();
  return encontrado;
}

bool actualizarPrestamo(const Prestamo& actualizado) {
  File entrada = LittleFS.open(ARCH_PRESTAMOS, "r");
  if (!entrada) return false;
  String contenido = "";
  bool encontrado = false;

  while (entrada.available()) {
    String linea = entrada.readStringUntil('\n');
    linea.trim();
    if (!linea.length()) continue;
    Prestamo p;
    if (separarPrestamo(linea, p) && p.id == actualizado.id) {
      contenido += serializarPrestamo(actualizado) + "\n";
      encontrado = true;
    } else {
      contenido += linea + "\n";
    }
  }
  entrada.close();
  if (!encontrado) return false;

  File salida = LittleFS.open(ARCH_PRESTAMOS, "w");
  if (!salida) return false;
  salida.print(contenido);
  salida.close();
  return true;
}

bool alumnoTienePrestamosActivos(const String& control) {
  File f = LittleFS.open(ARCH_PRESTAMOS, "r");
  if (!f) return false;
  bool activo = false;
  while (f.available()) {
    String linea = f.readStringUntil('\n');
    linea.trim();
    Prestamo p;
    if (linea.length() && separarPrestamo(linea, p) &&
        p.control == control && p.estado == "ACTIVO") {
      activo = true;
      break;
    }
  }
  f.close();
  return activo;
}

bool alumnoTieneHerramientaActiva(const String& control, const String& herramienta) {
  File f = LittleFS.open(ARCH_PRESTAMOS, "r");
  if (!f) return false;
  bool existe = false;
  while (f.available()) {
    String linea = f.readStringUntil('\n');
    linea.trim();
    Prestamo p;
    if (linea.length() && separarPrestamo(linea, p) &&
        p.control == control && p.herramienta == herramienta &&
        (p.estado == "ACTIVO" || p.estado == "RESPONSABILIDAD")) {
      existe = true;
      break;
    }
  }
  f.close();
  return existe;
}

// ======================================================
// MANEJO DE FOTOGRAFIAS EN LITTLEFS
// ======================================================
String rutaFotoPrestamo(int id) {
  return "/foto_prestamo_" + String(id) + ".jpg";
}

String rutaFotoDevolucion(int id) {
  return "/foto_devolucion_" + String(id) + ".jpg";
}

void limpiarFotoTemporal() {
  if (archivoSubida) archivoSubida.close();
  if (LittleFS.exists(FOTO_TEMP)) LittleFS.remove(FOTO_TEMP);
  fotoValida = false;
  tipoFotoActual = "";
  bytesFotoRecibidos = 0;
}

void manejarCargaFoto() {
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    limpiarFotoTemporal();
    tipoFotoActual = (server.uri() == "/fotoPrestamo") ? "prestamo" : "devolucion";
    archivoSubida = LittleFS.open(FOTO_TEMP, "w");
    if (!archivoSubida) {
      tipoFotoActual = "";
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (tipoFotoActual.length() && archivoSubida) {
      bytesFotoRecibidos += upload.currentSize;
      if (bytesFotoRecibidos <= MAX_FOTO_BYTES) {
        size_t escritos = archivoSubida.write(upload.buf, upload.currentSize);
        if (escritos != upload.currentSize) tipoFotoActual = "";
      } else {
        tipoFotoActual = "";
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (archivoSubida) archivoSubida.close();
    fotoValida = (tipoFotoActual.length() > 0) &&
                 (bytesFotoRecibidos > 0) &&
                 (bytesFotoRecibidos <= MAX_FOTO_BYTES) &&
                 LittleFS.exists(FOTO_TEMP);
    if (!fotoValida && LittleFS.exists(FOTO_TEMP)) {
      LittleFS.remove(FOTO_TEMP);
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    limpiarFotoTemporal();
  }
}

bool moverFotoTemporalA(const String& destino) {
  if (!fotoValida || !LittleFS.exists(FOTO_TEMP)) return false;
  if (LittleFS.exists(destino)) LittleFS.remove(destino);
  bool ok = LittleFS.rename(FOTO_TEMP, destino);
  fotoValida = false;
  tipoFotoActual = "";
  bytesFotoRecibidos = 0;
  return ok;
}

void servirFoto() {
  if (!server.hasArg("f")) {
    server.send(400, "text/plain", "Falta parametro f");
    return;
  }
  String ruta = server.arg("f");
  if (!ruta.startsWith("/foto_") || ruta.indexOf("..") >= 0 || !ruta.endsWith(".jpg")) {
    server.send(400, "text/plain", "Ruta de foto no valida");
    return;
  }
  if (!LittleFS.exists(ruta)) {
    server.send(404, "text/plain", "Foto no encontrada");
    return;
  }
  File f = LittleFS.open(ruta, "r");
  server.streamFile(f, "image/jpeg");
  f.close();
}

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
// QR Y DS3231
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
// IDENTIFICACION RFID Y LECTURA QR GM65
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
    return;
  }

  estudianteActual = candidato;

  if (!rtcDisponible) {
    mensajeAcceso = "Error: DS3231 no disponible.";
    esperandoTarjeta = false;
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
    return;
  }

  tokenQR = generarTokenQR();
  esperandoQR = true;
  qrValidado = false;
  esperandoTarjeta = false;
  vencimientoQR = millis() + VIGENCIA_QR;
  mensajeAcceso = "RFID validado. Escanea el QR con el GM65.";
}

void revisarRFID() {
  if (!esperandoTarjeta) return;
  if (!rfid.PICC_IsNewCardPresent()) return;
  if (!rfid.PICC_ReadCardSerial()) return;
  procesarTarjeta();
  rfid.PICC_HaltA();
  rfid.PCD_StopCrypto1();
}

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
    anexarLinea(ARCH_HISTORIAL, "INGRESO|" + estudianteActual->nombre + "|" +
                estudianteActual->control + "|" + clases[claseSeleccionada].nombre + "|Acceso autorizado");
  } else {
    mensajeAcceso = "QR incorrecto. Intenta nuevamente.";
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
// ARCHIVOS ESTÁTICOS LITTLEFS
// ======================================================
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
// ENDPOINTS ALUMNO: CLASES, ESTADO, ABRIR PUERTA, FOTOS, RESPONSIVA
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

  String invJson = "[";
  for (int i = 0; i < NUM_HERRAMIENTAS; i++) {
    if (i > 0) invJson += ",";
    invJson += "{\"id\":" + String(i) + ",";
    invJson += "\"nombre\":\"" + escaparJSON(herramientas[i]) + "\",";
    invJson += "\"cantidad\":" + String(inventario[i]) + "}";
  }
  invJson += "]";

  String prestamosAlumnoJson = "[";
  if (accesoAutorizado && estudianteActual != nullptr) {
    File f = LittleFS.open(ARCH_PRESTAMOS, "r");
    bool primero = true;
    if (f) {
      while (f.available()) {
        String linea = f.readStringUntil('\n');
        linea.trim();
        Prestamo p;
        if (linea.length() && separarPrestamo(linea, p) && p.control == estudianteActual->control) {
          if (!primero) prestamosAlumnoJson += ",";
          primero = false;
          prestamosAlumnoJson += "{\"id\":" + String(p.id) + ",";
          prestamosAlumnoJson += "\"herramienta\":\"" + escaparJSON(p.herramienta) + "\",";
          prestamosAlumnoJson += "\"actividad\":\"" + escaparJSON(p.actividad) + "\",";
          prestamosAlumnoJson += "\"estado\":\"" + escaparJSON(p.estado) + "\",";
          prestamosAlumnoJson += "\"plazoDias\":" + String(p.plazoDias) + ",";
          prestamosAlumnoJson += "\"fotoPrestamo\":\"" + escaparJSON(p.fotoPrestamo) + "\",";
          prestamosAlumnoJson += "\"fotoDevolucion\":\"" + escaparJSON(p.fotoDevolucion) + "\"}";
        }
      }
      f.close();
    }
  }
  prestamosAlumnoJson += "]";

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
  json += "\"mensaje\":\"" + escaparJSON(mensajeAcceso) + "\",";
  json += "\"inventario\":" + invJson + ",";
  json += "\"misPrestamos\":" + prestamosAlumnoJson;
  json += "}";

  server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
  server.send(200, "application/json; charset=utf-8", json);
}

void handleAbrirPuerta() {
  if (!accesoAutorizado || estudianteActual == nullptr || claseSeleccionada < 0) {
    server.send(403, "text/plain; charset=utf-8", "Debes tener un acceso autorizado para abrir la puerta.");
    return;
  }

  abrirAcceso();
  String claseNombre = clases[claseSeleccionada].nombre;
  String registro = "APERTURA_PUERTA|" + estudianteActual->nombre + "|" +
                    estudianteActual->control + "|" + claseNombre +
                    "|Salida temporal / baño vinculada al ingreso";

  anexarLinea(ARCH_SALIDAS, registro);
  anexarLinea(ARCH_HISTORIAL, registro);

  server.send(200, "text/plain; charset=utf-8",
              "Puerta abierta para " + estudianteActual->nombre + " (" + claseNombre + ").");
}

void completarPrestamoConFoto() {
  if (!accesoAutorizado || estudianteActual == nullptr || claseSeleccionada < 0 ||
      !server.hasArg("indice") || !server.hasArg("actividad") ||
      !fotoValida || tipoFotoActual != "prestamo") {
    limpiarFotoTemporal();
    server.send(400, "text/plain; charset=utf-8", "Solicitud incompleta. Adjunta la foto del material.");
    return;
  }

  int indice = server.arg("indice").toInt();
  int actIdx = server.arg("actividad").toInt();

  if (indice < 0 || indice >= NUM_HERRAMIENTAS || inventario[indice] <= 0) {
    limpiarFotoTemporal();
    server.send(409, "text/plain; charset=utf-8", "Sin existencias disponibles.");
    return;
  }
  if (alumnoTieneHerramientaActiva(estudianteActual->control, herramientas[indice])) {
    limpiarFotoTemporal();
    server.send(409, "text/plain; charset=utf-8", "Ya tienes un préstamo activo o responsiva de este material.");
    return;
  }

  const char* nombres[4][4] = {
    { "Identificar entradas y salidas", "Enclavamiento de motor", "Secuencia con temporizador", "" },
    { "Medicion de tension", "Verificacion de salida", "Regulacion de voltaje", "" },
    { "Prueba de continuidad", "Identificacion de conductores", "Comunicacion PLC-PC", "" },
    { "Medir voltaje DC", "Prueba de continuidad", "Medir resistencia", "Identificar componentes" }
  };
  int maxAct = (indice == 3) ? 4 : 3;
  if (actIdx < 0 || actIdx >= maxAct) actIdx = 0;

  int id = siguienteIdPrestamo();
  String rutaFoto = rutaFotoPrestamo(id);
  if (!moverFotoTemporalA(rutaFoto)) {
    server.send(500, "text/plain; charset=utf-8", "No se pudo guardar la fotografía de préstamo.");
    return;
  }

  Prestamo p;
  p.id = id;
  p.control = estudianteActual->control;
  p.alumno = estudianteActual->nombre;
  p.herramienta = herramientas[indice];
  p.clase = clases[claseSeleccionada].nombre;
  p.actividad = String(nombres[indice][actIdx]);
  p.fotoPrestamo = rutaFoto;
  p.fotoDevolucion = "-";
  p.estado = "ACTIVO";
  p.plazoDias = 0;
  p.descripcionDano = "Foto de préstamo verificada";

  anexarLinea(ARCH_PRESTAMOS, serializarPrestamo(p));
  inventario[indice]--;
  guardarInventario();
  anexarLinea(ARCH_HISTORIAL, "PRESTAMO|" + p.alumno + "|" + p.control + "|" +
              p.herramienta + "|" + p.clase + "|ID " + String(p.id) + " (" + p.fotoPrestamo + ")");

  server.send(200, "text/plain; charset=utf-8", "Préstamo y fotografía registrados.");
}

void completarDevolucionConFoto() {
  if (!accesoAutorizado || estudianteActual == nullptr ||
      !server.hasArg("id") || !server.hasArg("condicion") ||
      !fotoValida || tipoFotoActual != "devolucion") {
    limpiarFotoTemporal();
    server.send(400, "text/plain; charset=utf-8", "Faltan datos o fotografía de devolución.");
    return;
  }

  int id = server.arg("id").toInt();
  String condicion = server.arg("condicion");
  String descripcion = server.arg("descripcion");
  Prestamo p;

  if (!buscarPrestamo(id, p) || p.control != estudianteActual->control || p.estado != "ACTIVO") {
    limpiarFotoTemporal();
    server.send(404, "text/plain; charset=utf-8", "Préstamo activo no encontrado.");
    return;
  }

  String rutaFoto = rutaFotoDevolucion(id);
  if (!moverFotoTemporalA(rutaFoto)) {
    server.send(500, "text/plain; charset=utf-8", "No se pudo guardar la fotografía de devolución.");
    return;
  }

  p.fotoDevolucion = rutaFoto;
  int idx = indiceHerramienta(p.herramienta);

  if (condicion == "bueno") {
    p.estado = "DEVUELTO";
    p.descripcionDano = "Devuelto en buen estado";
    if (!actualizarPrestamo(p)) {
      server.send(500, "text/plain; charset=utf-8", "Error al actualizar préstamo.");
      return;
    }
    if (idx >= 0) {
      inventario[idx]++;
      guardarInventario();
    }
    anexarLinea(ARCH_HISTORIAL, "DEVOLUCION_OK|" + p.alumno + "|" + p.control + "|" +
                p.herramienta + "|" + p.clase + "|ID " + String(p.id));
  } else if (condicion == "danado") {
    descripcion.trim();
    String acepta = server.hasArg("acepto") ? server.arg("acepto") : "";
    String nombreResp = server.hasArg("nombreResponsiva") ? limpiarCampo(server.arg("nombreResponsiva")) : p.alumno;
    String controlResp = server.hasArg("controlResponsiva") ? limpiarCampo(server.arg("controlResponsiva")) : p.control;

    if (acepta != "si" || descripcion.length() < 5) {
      server.send(400, "text/plain; charset=utf-8",
                  "Completa la descripción del daño (mín. 5 caracteres) y acepta la responsiva.");
      return;
    }

    int plazo = plazoReposicionDias(idx);
    if (server.hasArg("plazoDias")) {
      int plazoSolicitado = server.arg("plazoDias").toInt();
      if (plazoSolicitado >= 15 && plazoSolicitado <= 30) {
        plazo = plazoSolicitado;
      }
    }

    p.estado = "RESPONSABILIDAD";
    p.plazoDias = plazo;
    p.descripcionDano = limpiarCampo(descripcion);

    if (!actualizarPrestamo(p)) {
      server.send(500, "text/plain; charset=utf-8", "Error al actualizar préstamo.");
      return;
    }

    String lineaResp = "ID " + String(p.id) + " | Responsiva: " + nombreResp +
                       " (" + controlResp + ") | Material: " + p.herramienta +
                       " | Daño: " + p.descripcionDano +
                       " | Compromiso de reposición: " + String(plazo) + " días naturales (15-30 días)" +
                       " | Foto: " + rutaFoto;

    anexarLinea(ARCH_RESPONSABILIDADES, lineaResp);
    anexarLinea(ARCH_HISTORIAL, "RESPONSIVA_DANO|" + nombreResp + "|" + controlResp + "|" +
                p.herramienta + "|" + p.clase + "|Plazo " + String(plazo) + " días: " + p.descripcionDano);
  } else {
    server.send(400, "text/plain; charset=utf-8", "Condición no válida.");
    return;
  }

  server.send(200, "text/plain; charset=utf-8", "Devolución registrada correctamente.");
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
  if (estudianteActual != nullptr && alumnoTienePrestamosActivos(estudianteActual->control)) {
    server.send(409, "text/plain; charset=utf-8", "Devuelve primero tus préstamos activos.");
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

  server.send(200, "text/plain; charset=utf-8", String("Reloj sincronizado: ") + fechaHora);
}

void resetearEstado() {
  if (electroimanAbierto) {
    server.send(409, "text/plain", "Espera a que termine la apertura.");
    return;
  }
  if (estudianteActual != nullptr && alumnoTienePrestamosActivos(estudianteActual->control)) {
    server.send(409, "text/plain; charset=utf-8", "No puedes cerrar sesión con préstamos activos.");
    return;
  }

  if (accesoAutorizado && estudianteActual != nullptr) {
    String claseNombre = (claseSeleccionada >= 0 && claseSeleccionada < NUM_CLASES)
                           ? clases[claseSeleccionada].nombre : "Sin clase";
    String finSesion = "SALIDA_SESION|" + estudianteActual->nombre + "|" +
                       estudianteActual->control + "|" + claseNombre + "|Cierre de sesión";
    anexarLinea(ARCH_SALIDAS, finSesion);
    anexarLinea(ARCH_HISTORIAL, finSesion);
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
// ENDPOINTS ADMINISTRADOR
// ======================================================
bool validarCredencialesAdmin() {
  String u = server.hasArg("usuario") ? server.arg("usuario") : "";
  String p = server.hasArg("password") ? server.arg("password") : "";
  return (u == String(ADMIN_USER) && p == String(ADMIN_PASS));
}

void handleAdminLogin() {
  if (!validarCredencialesAdmin()) {
    server.send(401, "text/plain; charset=utf-8", "No autorizado");
    return;
  }
  server.send(200, "text/plain; charset=utf-8", "OK");
}

void handleAdminDatos() {
  if (!validarCredencialesAdmin()) {
    server.send(401, "text/plain; charset=utf-8", "No autorizado");
    return;
  }

  String prestamosJson = "[";
  File fp = LittleFS.open(ARCH_PRESTAMOS, "r");
  bool primeroP = true;
  if (fp) {
    while (fp.available()) {
      String linea = fp.readStringUntil('\n');
      linea.trim();
      Prestamo p;
      if (linea.length() && separarPrestamo(linea, p)) {
        if (!primeroP) prestamosJson += ",";
        primeroP = false;
        prestamosJson += "{\"id\":" + String(p.id) + ",";
        prestamosJson += "\"alumno\":\"" + escaparJSON(p.alumno) + "\",";
        prestamosJson += "\"control\":\"" + escaparJSON(p.control) + "\",";
        prestamosJson += "\"herramienta\":\"" + escaparJSON(p.herramienta) + "\",";
        prestamosJson += "\"clase\":\"" + escaparJSON(p.clase) + "\",";
        prestamosJson += "\"actividad\":\"" + escaparJSON(p.actividad) + "\",";
        prestamosJson += "\"estado\":\"" + escaparJSON(p.estado) + "\",";
        prestamosJson += "\"plazoDias\":" + String(p.plazoDias) + ",";
        prestamosJson += "\"descripcionDano\":\"" + escaparJSON(p.descripcionDano) + "\",";
        prestamosJson += "\"fotoPrestamo\":\"" + escaparJSON(p.fotoPrestamo) + "\",";
        prestamosJson += "\"fotoDevolucion\":\"" + escaparJSON(p.fotoDevolucion) + "\"}";
      }
    }
    fp.close();
  }
  prestamosJson += "]";

  String salidasJson = "[";
  File fs = LittleFS.open(ARCH_SALIDAS, "r");
  bool primeroS = true;
  if (fs) {
    while (fs.available()) {
      String linea = fs.readStringUntil('\n');
      linea.trim();
      if (!linea.length()) continue;
      int p1 = linea.indexOf('|');
      int p2 = p1 >= 0 ? linea.indexOf('|', p1 + 1) : -1;
      int p3 = p2 >= 0 ? linea.indexOf('|', p2 + 1) : -1;
      int p4 = p3 >= 0 ? linea.indexOf('|', p3 + 1) : -1;
      if (p1 > 0 && p2 > p1 && p3 > p2 && p4 > p3) {
        if (!primeroS) salidasJson += ",";
        primeroS = false;
        salidasJson += "{\"tipo\":\"" + escaparJSON(linea.substring(0, p1)) + "\",";
        salidasJson += "\"alumno\":\"" + escaparJSON(linea.substring(p1 + 1, p2)) + "\",";
        salidasJson += "\"control\":\"" + escaparJSON(linea.substring(p2 + 1, p3)) + "\",";
        salidasJson += "\"clase\":\"" + escaparJSON(linea.substring(p3 + 1, p4)) + "\",";
        salidasJson += "\"detalle\":\"" + escaparJSON(linea.substring(p4 + 1)) + "\"}";
      }
    }
    fs.close();
  }
  salidasJson += "]";

  String json = "{";
  json += "\"prestamos\":" + prestamosJson + ",";
  json += "\"salidas\":" + salidasJson + ",";
  json += "\"responsabilidades\":\"" + escaparJSON(leerArchivoTexto(ARCH_RESPONSABILIDADES)) + "\",";
  json += "\"historial\":\"" + escaparJSON(leerArchivoTexto(ARCH_HISTORIAL)) + "\"";
  json += "}";

  server.send(200, "application/json; charset=utf-8", json);
}

// ======================================================
// SETUP Y LOOP
// ======================================================
void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n====================================\nGIAL INICIANDO\n====================================");

  if (!LittleFS.begin(true)) {
    Serial.println("ERROR: No se pudo montar LittleFS.");
  } else {
    Serial.println("LittleFS montado correctamente.");
    inicializarArchivos();
    inicializarInventario();
  }

  pinMode(PIN_ELECTROIMAN, OUTPUT);
  bloquearAcceso();

  Wire.begin(RTC_SDA, RTC_SCL);
  rtcDisponible = rtc.begin();
  if (!rtcDisponible) {
    Serial.println("ERROR: DS3231 no detectado.");
  } else if (rtc.lostPower()) {
    rtc.adjust(DateTime(F(__DATE__), F(__TIME__)));
  }

  lectorQR.begin(9600, SERIAL_8N1, QR_RX, QR_TX);
  codigoQR = "";
  while (lectorQR.available()) lectorQR.read();

  SPI.begin(SCK_PIN, MISO_PIN, MOSI_PIN, SS_PIN);
  rfid.PCD_Init();
  delay(100);

  WiFi.mode(WIFI_AP);
  WiFi.softAP(SSID, PASSWORD);
  Serial.println("Red WiFi: " + String(SSID) + " | IP: " + WiFi.softAPIP().toString());

  server.on("/",                  HTTP_GET,  []() { servirArchivo("/index.html", "text/html; charset=utf-8"); });
  server.on("/style.css",         HTTP_GET,  []() { servirArchivo("/style.css",  "text/css; charset=utf-8"); });
  server.on("/app.js",            HTTP_GET,  []() { servirArchivo("/app.js",     "application/javascript; charset=utf-8"); });
  server.on("/clases",            HTTP_GET,  handleClases);
  server.on("/estado",            HTTP_GET,  handleEstado);
  server.on("/qr.svg",            HTTP_GET,  servirQR);
  server.on("/foto",              HTTP_GET,  servirFoto);
  server.on("/ajustar-reloj",     HTTP_GET,  ajustarRelojDesdeCliente);
  server.on("/seleccionar",       HTTP_GET,  seleccionarClase);
  server.on("/cancelar",          HTTP_GET,  resetearEstado);
  server.on("/reiniciar",         HTTP_GET,  resetearEstado);
  server.on("/abrir-puerta",      HTTP_POST, handleAbrirPuerta);
  server.on("/fotoPrestamo",      HTTP_POST, completarPrestamoConFoto, manejarCargaFoto);
  server.on("/fotoDevolucion",    HTTP_POST, completarDevolucionConFoto, manejarCargaFoto);
  server.on("/admin/login",       HTTP_POST, handleAdminLogin);
  server.on("/admin/datos",       HTTP_GET,  handleAdminDatos);

  server.begin();
  Serial.println("Servidor web iniciado en http://192.168.4.1");
}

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
  }

  delay(5);
}
