/*
  =====================================================================
   ZOMBILASER AI  -  Cazador de zombies con ESP32-CAM
   "Detecta al zombie, protege a los demas."
   Autor: Programador Novato
  =====================================================================

   QUE HACE
   - La ESP32-CAM AI Thinker (OV2640) crea su red Wi-Fi "ZombiLaserAI".
     En http://192.168.4.1/ hay una aplicacion web con:
       * video en vivo con las figuras marcadas,
       * buscador de redes Wi-Fi para conectarse al internet de casa,
       * configuracion de la IA, contadores y controles.
   - Reconocimiento REAL con inteligencia artificial:
       * Por defecto: modelo de vision de DeepSeek en la nube (requiere
         internet y una clave de API de DeepSeek).
       * Opcional: modelo FOMO de Edge Impulse dentro del chip
         (poner USAR_EDGE_IMPULSE en 1).
   - El campo "Objetivo" de la pagina (por defecto "zombie") dice que se
     va a eliminar; todo lo demas queda protegido.
   - Sigue cada figura con un ID (seguimiento por centroides) y cuenta
     zombies y protegidos una sola vez por figura.
   - Mantiene encendido el laser KY-008 (directo en GPIO 13) mientras vea un
     zombie en la mira.

   SEGURIDAD (LEER)
   - El laser KY-008 arranca siempre DESARMADO; se arma desde la pagina.
     Se enciende mientras la IA vea un zombie en la mira (centro) y nunca si
     hay algo protegido en ella. Las personas y animales reales
     (aunque esten disfrazados) siempre son "protegido": usa figuras,
     munecos o imagenes impresas como zombies. Nunca apuntes a los ojos. Requiere una cubierta que contenga
     el haz (ver README.md).
   - El laser NUNCA se usa para quemar ni danar nada.
   - El laser permanece APAGADO al arrancar, al reiniciar y ante cualquier
     error. Un vigilante independiente lo apaga si la IA o el programa
     dejan de funcionar.

   CONFIGURACION EN ARDUINO IDE
   - Placa: "AI Thinker ESP32-CAM"   - PSRAM: Enabled
   - Partition Scheme: "Huge APP (3MB No OTA/1MB SPIFFS)"
   - Modo DeepSeek: core esp32 1.0.6 o 2.x.
   - Modo Edge Impulse: core esp32 2.x + libreria .zip del modelo.
  =====================================================================
*/

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <ESPmDNS.h>
#include "esp_camera.h"
#include "esp_http_server.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "driver/gpio.h"
#include "mbedtls/base64.h"
#include "lwip/dns.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#if __has_include("esp_arduino_version.h")
  #include "esp_arduino_version.h"
#endif
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 2)
  #define CORE_ESP32_NUEVO 1
#else
  #define CORE_ESP32_NUEVO 0
#endif

// =====================================================================
// MOTOR DE INTELIGENCIA ARTIFICIAL
//   0 = DeepSeek en la nube (por defecto)
//   1 = Edge Impulse FOMO dentro del chip (necesita la libreria .zip)
// =====================================================================
#define USAR_EDGE_IMPULSE 0

#if USAR_EDGE_IMPULSE
  #if !CORE_ESP32_NUEVO
    #error "Edge Impulse necesita el core esp32 2.x o superior."
  #endif
  #include "img_converters.h"
  #if __has_include(<ZombiLaserAI_inferencing.h>)
    #include <ZombiLaserAI_inferencing.h>
    #include "edge-impulse-sdk/dsp/image/image.hpp"
    #if !defined(EI_CLASSIFIER_OBJECT_DETECTION) || (EI_CLASSIFIER_OBJECT_DETECTION != 1)
      #error "El modelo debe ser de DETECCION DE OBJETOS (FOMO), no de clasificacion."
    #endif
  #else
    #error "Falta la libreria de Edge Impulse. Instala el .zip o pon USAR_EDGE_IMPULSE en 0 para usar DeepSeek."
    #include <ZombiLaserAI_inferencing.h>   // detiene la compilacion aqui
  #endif
#endif

#include "pagina_web.h"
#include "filtro_http.h"   // evita "Header fields are too long" al recargar

// =====================================================================
// CONFIGURACION GENERAL
// =====================================================================

// Red Wi-Fi propia (siempre activa). Entrar a http://192.168.4.1/
const char* AP_SSID     = "ZombiLaserAI";
const char* AP_PASSWORD = "12345678";     // minimo 8 caracteres. Cambiala.
// En la red de casa tambien responde en http://zombilaser.local/
const char* NOMBRE_LOCAL = "zombilaser";
// Nombre del espacio en la memoria (NVS) donde se guardan la red de casa y la
// clave de API. Se deja el nombre del proyecto original para no perderlas.
const char* NVS_NOMBRE   = "agrolaser";

// IA en la nube. Proveedores compatibles:
//   "deepseek"   -> clave de platform.deepseek.com  (empieza con "sk-")
//   "openrouter" -> clave de openrouter.ai          (empieza con "sk-or-")
// La clave puede ponerse aqui o (mejor) desde la pagina web. Si la clave
// empieza con "sk-or-" se elige OpenRouter automaticamente.
const char* CLAVE_API_CODIGO          = "";
const char* PROVEEDOR_DEFECTO         = "deepseek";
const char* MODELO_DEEPSEEK_DEFECTO   = "deepseek-flash";
const char* MODELO_OPENROUTER_DEFECTO = "deepseek/deepseek-v4.1-flash";
const char* URL_DEEPSEEK              = "https://api.deepseek.com/chat/completions";
const char* URL_OPENROUTER            = "https://openrouter.ai/api/v1/chat/completions";
const char* OBJETIVO_DEFECTO           = "zombie";   // OBJETIVO a eliminar (lo demas se protege)
const uint32_t INTERVALO_IA_MS      = 1500;   // pausa minima entre consultas (controla el gasto)
const uint16_t ESPERA_IA_MS         = 25000;  // tiempo maximo esperando la respuesta del modelo
const int32_t  CONEXION_IA_MS       = 10000;  // tiempo maximo para conectar (TLS)
// Pide al modelo responder sin "pensar" (mas rapido y no gasta tokens razonando).
//   DeepSeek:   "thinking":{"type":"disabled"}
//   OpenRouter: "reasoning":{"enabled":false}
// Si el modelo rechaza la opcion (error 400), el programa deja de enviarla solo.
const bool     DESACTIVAR_RAZONAMIENTO = true;
const int      MAX_TOKENS_IA        = 2000;   // limite de la respuesta (incluye lo que "piense")

const int PIN_FLASH = 4;                  // LED blanco integrado: siempre apagado

// LASER KY-008 (650 nm, 5 mW) conectado DIRECTO a GPIO 13: S -> IO13, - -> GND,
// pin del medio sin conectar, y una resistencia de 10 kOhm entre IO13 y GND que
// lo mantiene apagado mientras la placa arranca. No usar GPIO 12 (pin de
// arranque) ni la tarjeta SD. El pin da ~20 mA a 3,3 V: el laser brilla algo
// menos que a 5 V; si la placa se reinicia al disparar, usa un rele o transistor.
// Reglas: encendido mientras la IA vea un zombie en la mira y nada protegido en
// ella; se apaga en cuanto deja de verlo o ante cualquier error.
const int      PIN_LASER            = 13;
// false = laser directo (o rele/transistor que se activa con senal ALTA): HIGH enciende.
// true  = modulo de rele que se activa con senal BAJA: LOW enciende.
const bool     LASER_ACTIVO_EN_BAJO = false;
const int      LASER_NIVEL_ON       = LASER_ACTIVO_EN_BAJO ? LOW : HIGH;
const int      LASER_NIVEL_OFF      = LASER_ACTIVO_EN_BAJO ? HIGH : LOW;
const uint32_t LASER_PRUEBA_MS      = 500;            // boton "Probar laser" (para alinear)
const uint32_t LASER_ARMADO_MAX_MS  = 10UL * 60000UL; // se desarma solo a los 10 min
// true: "Armar laser" viene marcado por defecto. Se arma al iniciar (si la camara
// esta lista) y otra vez cada vez que se activa el analisis IA. Aun armado,
// solo dispara con la IA activa y un zombie en la mira.
const bool     LASER_ARMADO_POR_DEFECTO = true;

// Etiquetas (las mismas que en Edge Impulse / las que devuelve DeepSeek)
// Internamente CLASE_ZOMBIE = objetivo (zombie) y CLASE_PROTEGIDO = protegido.
const char* ETIQUETA_ZOMBIE  = "objetivo";
const char* ETIQUETA_PROTEGIDO = "protegido";

#if USAR_EDGE_IMPULSE
float umbralConfianza = 0.60f;
const uint8_t  FRAMES_CONFIRMAR     = 3;
const uint8_t  FRAMES_PERDIDA       = 6;
const float    DIST_MAX_SEGUIMIENTO = 45;
const uint32_t VIGILANCIA_MS        = 1500;
#else
float umbralConfianza = 0.50f;
const uint8_t  FRAMES_CONFIRMAR     = 2;   // 2 respuestas seguidas para confirmar
const uint8_t  FRAMES_PERDIDA       = 2;
const float    DIST_MAX_SEGUIMIENTO = 60;
const uint32_t VIGILANCIA_MS        = 8000;  // sin resultado nuevo en 8 s -> laser apagado
#endif
const uint32_t INTERVALO_CAPTURA_MS = 80;  // video en vivo (~10 fps)

// Orientacion de la camara: se cambian desde la pagina (Controles) y se guardan
// en memoria NVS. Si la camara esta de cabeza, activa los dos (= girar 180 grados).
// La IA recibe la imagen ya girada, asi que la mira sigue siendo el centro.
bool voltearVertical  = false;
bool espejoHorizontal = false;

// Certificados raiz para HTTPS. Verifican que realmente hablamos con el
// proveedor de IA: protegen la clave de API.
//   api.deepseek.com -> Amazon Root CA 1 / Starfield Services Root G2
//   openrouter.ai    -> GTS Root R1 / GTS Root R4 / GlobalSign Root CA
static const char CA_NUBE[] = R"CERT(
-----BEGIN CERTIFICATE-----
MIIDQTCCAimgAwIBAgITBmyfz5m/jAo54vB4ikPmljZbyjANBgkqhkiG9w0BAQsF
ADA5MQswCQYDVQQGEwJVUzEPMA0GA1UEChMGQW1hem9uMRkwFwYDVQQDExBBbWF6
b24gUm9vdCBDQSAxMB4XDTE1MDUyNjAwMDAwMFoXDTM4MDExNzAwMDAwMFowOTEL
MAkGA1UEBhMCVVMxDzANBgNVBAoTBkFtYXpvbjEZMBcGA1UEAxMQQW1hem9uIFJv
b3QgQ0EgMTCCASIwDQYJKoZIhvcNAQEBBQADggEPADCCAQoCggEBALJ4gHHKeNXj
ca9HgFB0fW7Y14h29Jlo91ghYPl0hAEvrAIthtOgQ3pOsqTQNroBvo3bSMgHFzZM
9O6II8c+6zf1tRn4SWiw3te5djgdYZ6k/oI2peVKVuRF4fn9tBb6dNqcmzU5L/qw
IFAGbHrQgLKm+a/sRxmPUDgH3KKHOVj4utWp+UhnMJbulHheb4mjUcAwhmahRWa6
VOujw5H5SNz/0egwLX0tdHA114gk957EWW67c4cX8jJGKLhD+rcdqsq08p8kDi1L
93FcXmn/6pUCyziKrlA4b9v7LWIbxcceVOF34GfID5yHI9Y/QCB/IIDEgEw+OyQm
jgSubJrIqg0CAwEAAaNCMEAwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC
AYYwHQYDVR0OBBYEFIQYzIU07LwMlJQuCFmcx7IQTgoIMA0GCSqGSIb3DQEBCwUA
A4IBAQCY8jdaQZChGsV2USggNiMOruYou6r4lK5IpDB/G/wkjUu0yKGX9rbxenDI
U5PMCCjjmCXPI6T53iHTfIUJrU6adTrCC2qJeHZERxhlbI1Bjjt/msv0tadQ1wUs
N+gDS63pYaACbvXy8MWy7Vu33PqUXHeeE6V/Uq2V8viTO96LXFvKWlJbYK8U90vv
o/ufQJVtMVT8QtPHRh8jrdkPSHCa2XV4cdFyQzR1bldZwgJcJmApzyMZFo6IQ6XU
5MsI+yMRQ+hDKXJioaldXgjUkK642M4UwtBV8ob2xJNDd2ZhwLnoQdeXeGADbkpy
rqXRfboQnoZsG4q5WTP468SQvvG5
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIID7zCCAtegAwIBAgIBADANBgkqhkiG9w0BAQsFADCBmDELMAkGA1UEBhMCVVMx
EDAOBgNVBAgTB0FyaXpvbmExEzARBgNVBAcTClNjb3R0c2RhbGUxJTAjBgNVBAoT
HFN0YXJmaWVsZCBUZWNobm9sb2dpZXMsIEluYy4xOzA5BgNVBAMTMlN0YXJmaWVs
ZCBTZXJ2aWNlcyBSb290IENlcnRpZmljYXRlIEF1dGhvcml0eSAtIEcyMB4XDTA5
MDkwMTAwMDAwMFoXDTM3MTIzMTIzNTk1OVowgZgxCzAJBgNVBAYTAlVTMRAwDgYD
VQQIEwdBcml6b25hMRMwEQYDVQQHEwpTY290dHNkYWxlMSUwIwYDVQQKExxTdGFy
ZmllbGQgVGVjaG5vbG9naWVzLCBJbmMuMTswOQYDVQQDEzJTdGFyZmllbGQgU2Vy
dmljZXMgUm9vdCBDZXJ0aWZpY2F0ZSBBdXRob3JpdHkgLSBHMjCCASIwDQYJKoZI
hvcNAQEBBQADggEPADCCAQoCggEBANUMOsQq+U7i9b4Zl1+OiFOxHz/Lz58gE20p
OsgPfTz3a3Y4Y9k2YKibXlwAgLIvWX/2h/klQ4bnaRtSmpDhcePYLQ1Ob/bISdm2
8xpWriu2dBTrz/sm4xq6HZYuajtYlIlHVv8loJNwU4PahHQUw2eeBGg6345AWh1K
Ts9DkTvnVtYAcMtS7nt9rjrnvDH5RfbCYM8TWQIrgMw0R9+53pBlbQLPLJGmpufe
hRhJfGZOozptqbXuNC66DQO4M99H67FrjSXZm86B0UVGMpZwh94CDklDhbZsc7tk
6mFBrMnUVN+HL8cisibMn1lUaJ/8viovxFUcdUBgF4UCVTmLfwUCAwEAAaNCMEAw
DwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAQYwHQYDVR0OBBYEFJxfAN+q
AdcwKziIorhtSpzyEZGDMA0GCSqGSIb3DQEBCwUAA4IBAQBLNqaEd2ndOxmfZyMI
bw5hyf2E3F/YNoHN2BtBLZ9g3ccaaNnRbobhiCPPE95Dz+I0swSdHynVv/heyNXB
ve6SbzJ08pGCL72CQnqtKrcgfU28elUSwhXqvfdqlS5sdJ/PHLTyxQGjhdByPq1z
qwubdQxtRbeOlKyWN7Wg0I8VRw7j6IPdj/3vQQF3zCepYoUz8jcI73HPdwbeyBkd
iEDPfUYd/x7H4c7/I9vG+o1VTqkC50cRRj70/b17KSa7qWFiNyi2LSr2EIZkyXCn
0q23KXB56jzaYyWf/Wi3MOxw+3WKt21gZ7IeyLnp2KhvAotnDU0mV3HaIPzBSlCN
sSi6
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIDdTCCAl2gAwIBAgILBAAAAAABFUtaw5QwDQYJKoZIhvcNAQEFBQAwVzELMAkG
A1UEBhMCQkUxGTAXBgNVBAoTEEdsb2JhbFNpZ24gbnYtc2ExEDAOBgNVBAsTB1Jv
b3QgQ0ExGzAZBgNVBAMTEkdsb2JhbFNpZ24gUm9vdCBDQTAeFw05ODA5MDExMjAw
MDBaFw0yODAxMjgxMjAwMDBaMFcxCzAJBgNVBAYTAkJFMRkwFwYDVQQKExBHbG9i
YWxTaWduIG52LXNhMRAwDgYDVQQLEwdSb290IENBMRswGQYDVQQDExJHbG9iYWxT
aWduIFJvb3QgQ0EwggEiMA0GCSqGSIb3DQEBAQUAA4IBDwAwggEKAoIBAQDaDuaZ
jc6j40+Kfvvxi4Mla+pIH/EqsLmVEQS98GPR4mdmzxzdzxtIK+6NiY6arymAZavp
xy0Sy6scTHAHoT0KMM0VjU/43dSMUBUc71DuxC73/OlS8pF94G3VNTCOXkNz8kHp
1Wrjsok6Vjk4bwY8iGlbKk3Fp1S4bInMm/k8yuX9ifUSPJJ4ltbcdG6TRGHRjcdG
snUOhugZitVtbNV4FpWi6cgKOOvyJBNPc1STE4U6G7weNLWLBYy5d4ux2x8gkasJ
U26Qzns3dLlwR5EiUWMWea6xrkEmCMgZK9FGqkjWZCrXgzT/LCrBbBlDSgeF59N8
9iFo7+ryUp9/k5DPAgMBAAGjQjBAMA4GA1UdDwEB/wQEAwIBBjAPBgNVHRMBAf8E
BTADAQH/MB0GA1UdDgQWBBRge2YaRQ2XyolQL30EzTSo//z9SzANBgkqhkiG9w0B
AQUFAAOCAQEA1nPnfE920I2/7LqivjTFKDK1fPxsnCwrvQmeU79rXqoRSLblCKOz
yj1hTdNGCbM+w6DjY1Ub8rrvrTnhQ7k4o+YviiY776BQVvnGCv04zcQLcFGUl5gE
38NflNUVyRRBnMRddWQVDf9VMOyGj/8N7yy5Y0b2qvzfvGn9LhJIZJrglfCm7ymP
AbEVtQwdpf5pLGkkeB6zpxxxYu7KyJesF12KwvhHhm4qxFYxldBniYUr+WymXUad
DKqC5JlR3XC321Y9YeRq4VzW9v493kHMB65jUr9TU/Qr6cf9tveCX4XSQRjbgbME
HMUfpIBvFSDJ3gyICh3WZlXi/EjJKSZp4A==
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
)CERT";

// =====================================================================
// PINES DE CAMARA - ESP32-CAM AI THINKER
// =====================================================================
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

#define CAM_ANCHO 320
#define CAM_ALTO  240

// =====================================================================
// TIPOS (antes de cualquier funcion por el preprocesador de Arduino)
// =====================================================================
enum ClaseFigura : uint8_t { CLASE_ZOMBIE = 0, CLASE_PROTEGIDO = 1, CLASE_OTRA = 2 };

struct Deteccion {
  int16_t x, y, w, h;     // en coordenadas de la imagen 320x240
  float conf;
  uint8_t clase;
  uint16_t id;
  bool confirmada;
  bool enCentro;          // su torso esta dentro del circulo de mira
  char etiqueta[20];
};

struct Pista {
  bool activa;
  uint16_t id;
  uint8_t clase;
  float x, y;
  uint16_t visto;
  uint8_t perdido;
  bool confirmada;
  bool blancoContado;     // ya se conto como "zombie alcanzado en la mira"
  char nombre[20];        // que es segun la IA (zombie, persona...)
};

#define MAX_DET    24
#define MAX_PISTAS 32
#define JPEG_MAX   (64 * 1024)
#define CUERPO_MAX ((JPEG_MAX / 3 + 1) * 4 + 8192)

// =====================================================================
// ESTADO GLOBAL
// =====================================================================
SemaphoreHandle_t mutexEstado = NULL;
SemaphoreHandle_t mutexJpeg   = NULL;
Preferences prefs;

Deteccion detecciones[MAX_DET];
int numDetecciones = 0;
Pista pistas[MAX_PISTAS];
uint16_t siguienteId = 1;

uint32_t totalZombie = 0, totalProtegido = 0, totalInferencias = 0;
int zombieEnVista = 0, protegidoEnVista = 0;
float fps = 0;
int msInferencia = 0;
int recorteX = 0, recorteY = 0, recorteW = CAM_ANCHO, recorteH = CAM_ALTO;
bool pedidoReinicio = false;

// PUNTO DE MIRA = centro exacto de la imagen (hacia donde apuntaria el laser).
// El indicador "dispara" en cuanto un zombie tiene su torso dentro
// del circulo de mira, la IA confirma que en el centro hay un zombie y NADA
// protegido ocupa la mira (protege a los demas).
float toleranciaCentro = 0.07f;      // radio del circulo: fraccion del ancho (0.07 x 320 = 22 px)
bool soloCentro = true;              // ignorar todo lo que este fuera de la mira
volatile bool enElBlanco = false;    // hay un zombie en la mira y se puede "disparar"
bool centroBloqueado = false;        // hay algo protegido en la mira: no se dispara
uint16_t idEnBlanco = 0;             // ID del zombie que esta en la mira
char centroSegunIA[12] = "?";        // lo que la IA dice que hay en el centro exacto
char nombreEnMira[20] = "";          // que hay en la mira (zombie, persona...)
uint32_t totalEnBlanco = 0;          // zombies distintos que llegaron a la mira

// Estado del laser (nunca se guarda: al arrancar siempre esta desarmado)
volatile bool laserArmado = false;
volatile bool laserEncendido = false;
volatile bool laserPorPrueba = false;
volatile uint32_t laserDesdeMs = 0;
uint32_t laserArmadoDesdeMs = 0;
uint32_t pruebaLaserHasta = 0;
uint32_t totalDisparos = 0;

// Errores: cualquiera de los dos apaga el laser
volatile bool errorSistema = true;   // camara/memoria (arranca en error hasta estar listo)
volatile bool errorIA = false;       // fallo de la ultima consulta de IA
char mensajeError[96] = "Iniciando...";
char estadoIA[96] = "Iniciando...";

bool camaraLista = false;
uint32_t fallosSeguidos = 0;
uint32_t ultimoIntentoCamara = 0;

uint8_t *bufJpeg = NULL;             // ultimo JPEG (video + IA)
size_t   lenJpeg = 0;
volatile uint32_t secuenciaJpeg = 0;
#if USAR_EDGE_IMPULSE
uint8_t *bufRgb = NULL;
#else
char *bufCuerpo = NULL;              // peticion HTTPS a la IA
#define RESP_MAX (24 * 1024)
char *bufResp = NULL;                // respuesta de la IA
#endif

volatile uint32_t ultimaInferenciaOkMs = 0;
volatile uint32_t ultimoLatidoLoop = 0;
volatile uint32_t ultimoZombieMs = 0;

// Configuracion de IA (guardada en memoria NVS)
bool iaActiva = false;               // apagado por defecto: no gasta saldo hasta activarlo
char proveedorIA[16] = "";           // "deepseek" u "openrouter"
char claveApi[200] = "";
char modeloIA[48] = "";
char objetivoIA[48] = "";
uint32_t consultasIA = 0;

// Progreso del envio a la IA (se muestra en la pagina)
char faseIA[80] = "Inactiva";
volatile uint32_t faseDesdeMs = 0;
char ultimoResultadoIA[120] = "Todavia no hay consultas";
volatile uint32_t ultimoResultadoMs = 0;
int ultimoCodigoHttp = 0;
int ultimoKbFoto = 0;

// Wi-Fi de casa
char wifiSsid[33] = "";
char wifiPass[65] = "";
volatile bool pedidoConectar = false;
bool intentandoWifi = false;
uint32_t inicioIntentoWifi = 0, ultimoFalloWifi = 0;
bool mdnsIniciado = false;
char estadoWifi[64] = "Sin red guardada";

// Historial (bitacora) circular en PSRAM: se ve en la pagina y se puede copiar
#define LOG_LINEAS 300
#define LOG_ANCHO  170
char *bufLog = NULL;
volatile uint32_t secuenciaLog = 0;      // total de lineas escritas desde el arranque
uint32_t numeroConsulta = 0;
SemaphoreHandle_t mutexLog = NULL;

httpd_handle_t servidorWeb = NULL;
httpd_handle_t servidorVideo = NULL;
esp_timer_handle_t temporizadorVigilante = NULL;

// Prototipos explicitos
void escribirLaser(bool encender);
void errorDeSistema(const char *msg);
bool iniciarCamara();
bool capturarCuadro();
void actualizarSeguimiento();
void actualizarLaser();
void iniciarServidores();
void manejarWifi();
void tareaIA(void *arg);
int  analizarImagen(const uint8_t *jpg, size_t len, Deteccion *det, char *msg, size_t nmsg);

// =====================================================================
// UTILIDADES
// =====================================================================
static void copiarTexto(char *dst, const char *src, size_t n) {
  strncpy(dst, src ? src : "", n - 1);
  dst[n - 1] = 0;
}

// Escribe una linea en el Monitor Serie y en el historial de la pagina.
// Formato: hh:mm:ss.mmm (tiempo desde que se encendio la placa) + texto.
// NUNCA registrar la clave API ni contrasenas.
void registrarLog(const char *fmt, ...) {
  char t[LOG_ANCHO];
  uint32_t ms = millis();
  int k = snprintf(t, sizeof(t), "%02lu:%02lu:%02lu.%03lu ",
                   (unsigned long)(ms / 3600000UL), (unsigned long)(ms / 60000UL % 60),
                   (unsigned long)(ms / 1000UL % 60), (unsigned long)(ms % 1000));
  va_list a;
  va_start(a, fmt);
  vsnprintf(t + k, sizeof(t) - k, fmt, a);
  va_end(a);
  for (char *c = t; *c; c++) if (*c == '\n' || *c == '\r') *c = ' ';
  Serial.println(t);
  if (bufLog && mutexLog && xSemaphoreTake(mutexLog, pdMS_TO_TICKS(100)) == pdTRUE) {
    strncpy(bufLog + (secuenciaLog % LOG_LINEAS) * LOG_ANCHO, t, LOG_ANCHO - 1);
    bufLog[(secuenciaLog % LOG_LINEAS) * LOG_ANCHO + LOG_ANCHO - 1] = 0;
    secuenciaLog++;
    xSemaphoreGive(mutexLog);
  }
}

// Registra un texto largo (por ejemplo la respuesta de la IA) en varias lineas.
void registrarLargo(const char *prefijo, const char *texto, size_t maximo) {
  size_t n = strlen(texto);
  if (n > maximo) n = maximo;
  const size_t trozo = 120;
  if (n == 0) { registrarLog("%s (vacio)", prefijo); return; }
  for (size_t i = 0; i < n; i += trozo) {
    char parte[trozo + 1];
    size_t L = (n - i < trozo) ? n - i : trozo;
    memcpy(parte, texto + i, L);
    parte[L] = 0;
    registrarLog("%s %s%s", prefijo, parte, (i + L >= n && strlen(texto) > maximo) ? " ...(recortado)" : "");
  }
}

// Agrega texto con formato a un buffer sin desbordarlo.
static size_t agregar(char *b, size_t n, size_t k, const char *fmt, ...) {
  if (k >= n - 1) return k;
  va_list a;
  va_start(a, fmt);
  int r = vsnprintf(b + k, n - k, fmt, a);
  va_end(a);
  if (r < 0) return k;
  return (k + r < n) ? k + r : n - 1;
}

// Agrega una cadena escapada para JSON (sin comillas exteriores).
static size_t agregarJson(char *b, size_t n, size_t k, const char *s) {
  for (; s && *s && k < n - 7; s++) {
    unsigned char c = (unsigned char)*s;
    if (c == '"' || c == '\\') { b[k++] = '\\'; b[k++] = c; }
    else if (c == '\n') { b[k++] = '\\'; b[k++] = 'n'; }
    else if (c < 0x20) { k += snprintf(b + k, n - k, "\\u%04x", c); }
    else b[k++] = c;
  }
  b[k] = 0;
  return k;
}

// Decodifica %XX y '+' de un formulario web.
static void decodificarUrl(char *s) {
  char *o = s;
  for (; *s; s++) {
    if (*s == '+') *o++ = ' ';
    else if (*s == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
      char h[3] = { s[1], s[2], 0 };
      *o++ = (char)strtol(h, NULL, 16);
      s += 2;
    } else *o++ = *s;
  }
  *o = 0;
}

static bool esOpenRouter(const char *prov) { return strcmp(prov, "openrouter") == 0; }
static const char *nombreProveedor(const char *prov) { return esOpenRouter(prov) ? "OpenRouter" : "DeepSeek"; }
static const char *modeloDefecto(const char *prov) {
  return esOpenRouter(prov) ? MODELO_OPENROUTER_DEFECTO : MODELO_DEEPSEEK_DEFECTO;
}
// Las claves de OpenRouter empiezan con "sk-or-".
static const char *proveedorDeClave(const char *clave) {
  return strncmp(clave, "sk-or-", 6) == 0 ? "openrouter" : "deepseek";
}

// En OpenRouter los modelos llevan "/" (deepseek/...); en DeepSeek directo no.
// Si el modelo no corresponde al proveedor, se usa el predeterminado.
static void ajustarModelo(const char *prov, char *modelo, size_t n) {
  bool tieneBarra = strchr(modelo, '/') != NULL;
  if (!modelo[0] || tieneBarra != esOpenRouter(prov)) copiarTexto(modelo, modeloDefecto(prov), n);
}

static uint8_t claseDeEtiqueta(const char *e) {
  if (strcasecmp(e, ETIQUETA_ZOMBIE) == 0)  return CLASE_ZOMBIE;
  if (strcasecmp(e, ETIQUETA_PROTEGIDO) == 0) return CLASE_PROTEGIDO;
  return CLASE_OTRA;
}

// =====================================================================
// LASER Y SEGURIDAD
// =====================================================================
void escribirLaser(bool encender) {
  if (encender) laserDesdeMs = millis();
  laserEncendido = encender;
  digitalWrite(PIN_LASER, encender ? LASER_NIVEL_ON : LASER_NIVEL_OFF);
}

// Arma el laser (reinicia la cuenta de 10 min). Se llama con mutexEstado tomado o en setup.
bool armarLaser(const char *origen) {
  if (errorSistema || !camaraLista) {
    registrarLog("[LASER] No se puede armar (%s): hay un error del sistema o la camara no esta lista", origen);
    return false;
  }
  laserArmado = true;
  laserArmadoDesdeMs = millis();
  registrarLog("[LASER] ARMADO (%s). Se desarma solo en 10 min. Encendido mientras haya un zombie en la mira", origen);
  return true;
}

void desarmarLaser(const char *motivo) {
  escribirLaser(false);
  laserPorPrueba = false;
  pruebaLaserHasta = 0;
  if (laserArmado) {
    laserArmado = false;
    registrarLog("[LASER] DESARMADO: %s", motivo);
  }
}

#if CORE_ESP32_NUEVO
// Se ejecuta antes de cualquier reinicio por software: laser apagado.
void apagarLaserAlReiniciar() {
  gpio_set_level((gpio_num_t)PIN_LASER, LASER_NIVEL_OFF);
}
#endif

// Vigilante independiente (cada 200 ms): apaga el laser si no esta armado,
// hay error, el programa se traba, la prueba dura de mas o la IA dejo de
// dar resultados.
void vigilanteLaser(void *arg) {
  uint32_t ahora = millis();
  bool apagarLaser = !laserArmado || errorSistema || errorIA || (ahora - ultimoLatidoLoop > 1000) ||
                     (laserEncendido && laserPorPrueba && ahora - laserDesdeMs > LASER_PRUEBA_MS + 300) ||
                     (!laserPorPrueba && ahora - ultimaInferenciaOkMs > VIGILANCIA_MS);
  if (apagarLaser) {
    gpio_set_level((gpio_num_t)PIN_LASER, LASER_NIVEL_OFF);
    if (laserEncendido) {
      laserEncendido = false;
      registrarLog("[SEGURIDAD] Vigilante apago el LASER (%s)",
                   errorSistema ? "error de sistema" : errorIA ? "error de IA" :
                   (ahora - ultimoLatidoLoop > 1000) ? "programa trabado" :
                   !laserArmado ? "desarmado" : "IA sin resultados recientes o prueba larga");
    }
  }
}

void errorDeSistema(const char *msg) {
  desarmarLaser("error del sistema");
  errorSistema = true;
  copiarTexto(mensajeError, msg, sizeof(mensajeError));
  registrarLog("[ERROR] %s", msg);
}

// Guarda el paso actual del envio a la IA (se muestra en la pagina).
// Ultimo paso conocido, guardado en memoria RTC (sobrevive a reinicios que
// no sean por corte de corriente) para saber donde estaba si la placa se reinicia.
#define MAGIA_PASO 0x41474C41UL
RTC_NOINIT_ATTR uint32_t magiaPasoRtc;
RTC_NOINIT_ATTR char pasoRtc[80];

void marcarPaso(const char *t) {
  strncpy(pasoRtc, t, sizeof(pasoRtc) - 1);
  pasoRtc[sizeof(pasoRtc) - 1] = 0;
  magiaPasoRtc = MAGIA_PASO;
}

const char *textoMotivoReinicio(int r) {
  switch (r) {
    case ESP_RST_POWERON:   return "encendido normal";
    case ESP_RST_EXT:       return "boton de reset";
    case ESP_RST_SW:        return "reinicio por software";
    case ESP_RST_PANIC:     return "FALLO del programa (panic)";
    case ESP_RST_INT_WDT:   return "vigilante de interrupciones";
    case ESP_RST_TASK_WDT:  return "vigilante de tareas (algo se quedo trabado)";
    case ESP_RST_WDT:       return "vigilante del sistema";
    case ESP_RST_DEEPSLEEP: return "salida de sueno profundo";
    case ESP_RST_BROWNOUT:  return "BAJO VOLTAJE (revisa la fuente de 5 V 2 A)";
    default:                return "desconocido";
  }
}

void ponerFase(const char *fmt, ...) {
  char t[80];
  va_list a;
  va_start(a, fmt);
  vsnprintf(t, sizeof(t), fmt, a);
  va_end(a);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  copiarTexto(faseIA, t, sizeof(faseIA));
  faseDesdeMs = millis();
  xSemaphoreGive(mutexEstado);
  marcarPaso(t);
  registrarLog("[IA] %s", t);
}

// Decide el laser. Se llama desde loop() con mutexEstado tomado.
// Encendido mientras haya un zombie EN LA MIRA (centro); apagado en cuanto no lo haya.
// No importa si es el mismo zombie o uno nuevo: siempre se le dispara.
void actualizarLaser() {
  uint32_t ahora = millis();
  bool resultadoReciente = ultimaInferenciaOkMs != 0 &&
                           (ahora - ultimaInferenciaOkMs < VIGILANCIA_MS);
  bool hayError = errorSistema || errorIA;
  if (laserArmado && ahora - laserArmadoDesdeMs > LASER_ARMADO_MAX_MS)
    desarmarLaser("pasaron 10 min armado");
  bool pruebaL = pruebaLaserHasta != 0 && (int32_t)(pruebaLaserHasta - ahora) > 0;
  bool objetivo = laserArmado && !hayError && resultadoReciente && enElBlanco && idEnBlanco != 0;
  if (laserEncendido) {
    const char *motivo = NULL;
    if (!laserArmado) motivo = "desarmado";
    else if (hayError) motivo = "hay un error";
    else if (laserPorPrueba) { if (!pruebaL) motivo = "fin de la prueba"; }
    else if (!objetivo) motivo = "el zombie ya no esta en la mira";
    if (motivo) {
      escribirLaser(false);
      if (laserPorPrueba) pruebaLaserHasta = 0;
      laserPorPrueba = false;
      registrarLog("[LASER] apagado (%s)", motivo);
    }
  } else if (laserArmado && !hayError) {
    if (pruebaL) {
      laserPorPrueba = true;
      escribirLaser(true);
      registrarLog("[LASER] Prueba de alineacion (%lu ms)", (unsigned long)LASER_PRUEBA_MS);
    } else if (objetivo) {
      laserPorPrueba = false;
      totalDisparos++;
      escribirLaser(true);
      registrarLog("[LASER] DISPARO #%lu a zombie #%u (%s) en el centro", (unsigned long)totalDisparos,
                   idEnBlanco, nombreEnMira[0] ? nombreEnMira : "?");
    }
  }
}

// =====================================================================
// CAMARA
// =====================================================================
bool iniciarCamara() {
  camera_config_t c = {};
  c.ledc_channel = LEDC_CHANNEL_0;
  c.ledc_timer   = LEDC_TIMER_0;
  c.pin_d0 = Y2_GPIO_NUM;  c.pin_d1 = Y3_GPIO_NUM;
  c.pin_d2 = Y4_GPIO_NUM;  c.pin_d3 = Y5_GPIO_NUM;
  c.pin_d4 = Y6_GPIO_NUM;  c.pin_d5 = Y7_GPIO_NUM;
  c.pin_d6 = Y8_GPIO_NUM;  c.pin_d7 = Y9_GPIO_NUM;
  c.pin_xclk = XCLK_GPIO_NUM;
  c.pin_pclk = PCLK_GPIO_NUM;
  c.pin_vsync = VSYNC_GPIO_NUM;
  c.pin_href = HREF_GPIO_NUM;
#if CORE_ESP32_NUEVO
  c.pin_sccb_sda = SIOD_GPIO_NUM;
  c.pin_sccb_scl = SIOC_GPIO_NUM;
  c.fb_location = CAMERA_FB_IN_PSRAM;
  c.grab_mode = CAMERA_GRAB_LATEST;
#else
  c.pin_sscb_sda = SIOD_GPIO_NUM;
  c.pin_sscb_scl = SIOC_GPIO_NUM;
#endif
  c.pin_pwdn = PWDN_GPIO_NUM;
  c.pin_reset = RESET_GPIO_NUM;
  c.xclk_freq_hz = 20000000;
  c.pixel_format = PIXFORMAT_JPEG;
  c.frame_size = FRAMESIZE_QVGA;      // 320x240
  c.jpeg_quality = 12;
  c.fb_count = 2;

  esp_err_t e = esp_camera_init(&c);
  if (e != ESP_OK) {
    char m[48];
    snprintf(m, sizeof(m), "Camara no inicia (0x%x)", e);
    errorDeSistema(m);
    return false;
  }
  sensor_t *s = esp_camera_sensor_get();
  if (s) {
    s->set_vflip(s, voltearVertical ? 1 : 0);
    s->set_hmirror(s, espejoHorizontal ? 1 : 0);
  }
  registrarLog("[CAMARA] OV2640 lista (320x240 JPEG)");
  return true;
}

// Captura un cuadro y lo deja disponible para el video y la IA.
bool capturarCuadro() {
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) return false;
  bool ok = (fb->format == PIXFORMAT_JPEG && fb->len <= JPEG_MAX);
  if (ok && xSemaphoreTake(mutexJpeg, pdMS_TO_TICKS(50)) == pdTRUE) {
    memcpy(bufJpeg, fb->buf, fb->len);
    lenJpeg = fb->len;
    secuenciaJpeg++;
    xSemaphoreGive(mutexJpeg);
  }
  esp_camera_fb_return(fb);
  return ok;
}

// =====================================================================
// MOTOR IA 1: EDGE IMPULSE FOMO (dentro del chip)
// =====================================================================
#if USAR_EDGE_IMPULSE
static int obtenerDatosEI(size_t offset, size_t length, float *out) {
  size_t px = offset * 3;
  for (size_t i = 0; i < length; i++) {
    out[i] = (bufRgb[px + 2] << 16) + (bufRgb[px + 1] << 8) + bufRgb[px];  // BGR -> RGB
    px += 3;
  }
  return 0;
}

// Devuelve el numero de detecciones o -1 si hubo error.
int analizarImagen(const uint8_t *jpg, size_t len, Deteccion *det, char *msg, size_t nmsg) {
  if (!fmt2rgb888(jpg, len, PIXFORMAT_JPEG, bufRgb)) {
    snprintf(msg, nmsg, "Error al convertir JPEG a RGB");
    return -1;
  }
  ei::image::processing::crop_and_interpolate_rgb888(
      bufRgb, CAM_ANCHO, CAM_ALTO, bufRgb,
      EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);

  float relSrc = (float)CAM_ANCHO / CAM_ALTO;
  float relDst = (float)EI_CLASSIFIER_INPUT_WIDTH / EI_CLASSIFIER_INPUT_HEIGHT;
  int cw, ch;
  if (relSrc > relDst) { ch = CAM_ALTO; cw = (int)(CAM_ALTO * relDst); }
  else                 { cw = CAM_ANCHO; ch = (int)(CAM_ANCHO / relDst); }
  int cx = (CAM_ANCHO - cw) / 2, cy = (CAM_ALTO - ch) / 2;
  float escala = (float)cw / EI_CLASSIFIER_INPUT_WIDTH;

  ei::signal_t senal;
  senal.total_length = EI_CLASSIFIER_INPUT_WIDTH * EI_CLASSIFIER_INPUT_HEIGHT;
  senal.get_data = &obtenerDatosEI;
  static ei_impulse_result_t r;
  memset(&r, 0, sizeof(r));
  EI_IMPULSE_ERROR err = run_classifier(&senal, &r, false);
  if (err != EI_IMPULSE_OK) {
    snprintf(msg, nmsg, "Fallo del modelo Edge Impulse (%d)", (int)err);
    return -1;
  }

  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  recorteX = cx; recorteY = cy; recorteW = cw; recorteH = ch;
  float umbral = umbralConfianza;
  xSemaphoreGive(mutexEstado);

  int n = 0;
  for (size_t i = 0; i < r.bounding_boxes_count && n < MAX_DET; i++) {
    ei_impulse_result_bounding_box_t &bb = r.bounding_boxes[i];
    if (bb.value <= 0 || bb.value < umbral) continue;
    Deteccion &d = det[n++];
    d.x = cx + (int)(bb.x * escala);
    d.y = cy + (int)(bb.y * escala);
    d.w = (int)(bb.width * escala);
    d.h = (int)(bb.height * escala);
    d.conf = bb.value;
    d.clase = claseDeEtiqueta(bb.label);
    copiarTexto(d.etiqueta, bb.label, sizeof(d.etiqueta));
  }
  return n;
}

#else
// =====================================================================
// MOTOR IA 2: DEEPSEEK VISION (en la nube)
// =====================================================================
static const char PROMPT_FMT[] =
  "Eres el sistema de vision de un juego de laser contra zombies. La foto viene de una camara fija. "
  "El OBJETIVO a eliminar es: %s. Localiza cada figura individual visible (personajes, figuras, munecos, "
  "dibujos o fotos impresas) y clasificala como \\\"objetivo\\\" si es un %s, o \\\"protegido\\\" si es "
  "cualquier otra cosa. REGLA DE SEGURIDAD: cualquier persona real y viva (aunque este disfrazada o maquillada "
  "de zombie), y cualquier animal real, SIEMPRE es \\\"protegido\\\". "
  "Ignora el fondo, paredes, piso, sombras y objetos sin forma de personaje. "
  "Para cada figura, x,y debe ser el punto EXACTO del centro de su torso (pecho), nunca la cabeza, "
  "porque ahi se apunta: se lo mas preciso posible. w,h son el ancho y alto de toda la figura. "
  "Ademas, en \\\"centro\\\" indica que hay exactamente en el punto central de la imagen (x=0.5, y=0.5): "
  "\\\"objetivo\\\", \\\"protegido\\\" o \\\"nada\\\". "
  "En \\\"n\\\" escribe en espanol que es cada figura, en minusculas y sin acentos "
  "(por ejemplo zombie, persona, perro, muneco, robot); "
  "si no lo reconoces escribe \\\"desconocido\\\". "
  "Responde SOLO con JSON valido, sin texto adicional, con este formato exacto: "
  "{\\\"centro\\\":\\\"nada\\\",\\\"figuras\\\":[{\\\"t\\\":\\\"objetivo\\\",\\\"n\\\":\\\"zombie\\\",\\\"x\\\":0.50,\\\"y\\\":0.40,\\\"w\\\":0.10,\\\"h\\\":0.12,\\\"p\\\":0.90}]} "
  "con x,y,w,h normalizados de 0 a 1 respecto a la imagen (0,0 es la esquina superior izquierda) "
  "y p tu confianza de 0 a 1. Si no hay figuras responde {\\\"centro\\\":\\\"nada\\\",\\\"figuras\\\":[]}. "
  "Maximo 20 figuras.";

// strcasestr sencillo (no existe en todas las versiones del core).
static const char *strcasestr_simple(const char *h, const char *n) {
  size_t ln = strlen(n);
  for (; *h; h++) if (strncasecmp(h, n, ln) == 0) return h;
  return NULL;
}

// Convierte en el mismo buffer un cuerpo "Transfer-Encoding: chunked" en texto normal.
static void desarmarChunked(char *b) {
  char *leer = b, *escribir = b;
  while (*leer) {
    char *fin;
    long n = strtol(leer, &fin, 16);
    if (fin == leer) break;
    char *datos = strstr(fin, "\r\n");
    if (!datos || n <= 0) break;
    datos += 2;
    if ((long)strlen(datos) < n) n = strlen(datos);
    memmove(escribir, datos, n);
    escribir += n;
    leer = datos + n;
    if (leer[0] == '\r' && leer[1] == '\n') leer += 2;
  }
  *escribir = 0;
}

// Busca "clave": "texto" en un JSON y decodifica el texto.
static bool extraerCadena(const char *json, const char *clave, char *out, size_t n) {
  char patron[32];
  snprintf(patron, sizeof(patron), "\"%s\"", clave);
  const char *p = json;
  while ((p = strstr(p, patron)) != NULL) {
    const char *q = p + strlen(patron);
    while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
    if (*q != ':') { p = q; continue; }
    q++;
    while (*q == ' ' || *q == '\n' || *q == '\r' || *q == '\t') q++;
    if (*q != '"') { p = q; continue; }   // por ejemplo "content": null
    q++;
    size_t k = 0;
    while (*q && *q != '"' && k < n - 1) {
      if (*q == '\\' && q[1]) {
        q++;
        switch (*q) {
          case 'n': out[k++] = '\n'; break;
          case 't': out[k++] = ' '; break;
          case 'r': break;
          case 'u': out[k++] = '?'; for (int i = 0; i < 4 && q[1]; i++) q++; break;
          default:  out[k++] = *q; break;   // \" \\ \/
        }
        q++;
      } else out[k++] = *q++;
    }
    out[k] = 0;
    return true;
  }
  return false;
}

static bool leerNumero(const char *obj, const char *clave, float *v) {
  char patron[16];
  snprintf(patron, sizeof(patron), "\"%s\"", clave);
  const char *p = strstr(obj, patron);
  if (!p) return false;
  p = strchr(p + strlen(patron), ':');
  if (!p) return false;
  p++;
  while (*p == ' ' || *p == '"') p++;
  char *fin;
  float x = strtof(p, &fin);
  if (fin == p) return false;
  *v = x;
  return true;
}

// Convierte la respuesta {"figuras":[...]} en detecciones.
static int parsearFiguras(const char *txt, Deteccion *det, float umbral) {
  const char *p = strstr(txt, "\"figuras\"");
  p = p ? strchr(p, '[') : strchr(txt, '[');
  if (!p) return -1;
  p++;
  int n = 0;
  while (n < MAX_DET) {
    const char *a = strchr(p, '{');
    const char *cierre = strchr(p, ']');
    if (!a || (cierre && cierre < a)) break;
    const char *b = strchr(a, '}');
    if (!b) break;
    char obj[256];
    size_t L = b - a + 1;
    if (L >= sizeof(obj)) L = sizeof(obj) - 1;
    memcpy(obj, a, L);
    obj[L] = 0;
    p = b + 1;

    char tipo[20] = "";
    if (!extraerCadena(obj, "t", tipo, sizeof(tipo))) extraerCadena(obj, "tipo", tipo, sizeof(tipo));
    float x, y, w = 0.1f, h = 0.1f, conf = 0.8f;
    if (!leerNumero(obj, "x", &x) || !leerNumero(obj, "y", &y)) continue;
    leerNumero(obj, "w", &w);
    leerNumero(obj, "h", &h);
    leerNumero(obj, "p", &conf);
    if (conf > 1.0f) conf /= 100.0f;          // por si responde en porcentaje
    if (conf < umbral) continue;

    // Normalizado 0-1 (pedido). Si llega en pixeles o en escala 0-1000, se adapta.
    float sx = CAM_ANCHO, sy = CAM_ALTO;
    if (x > 1.5f || y > 1.5f || w > 1.5f || h > 1.5f) {
      if (x > CAM_ANCHO || y > CAM_ALTO || w > CAM_ANCHO || h > CAM_ALTO) {
        sx = CAM_ANCHO / 1000.0f; sy = CAM_ALTO / 1000.0f;
      } else { sx = 1; sy = 1; }
    }
    float cx = x * sx, cy = y * sy, ww = w * sx, hh = h * sy;
    if (ww < 6) ww = 6;
    if (hh < 6) hh = 6;
    if (cx < 0 || cy < 0 || cx > CAM_ANCHO || cy > CAM_ALTO) continue;

    Deteccion &d = det[n++];
    d.x = (int16_t)(cx - ww / 2);
    d.y = (int16_t)(cy - hh / 2);
    d.w = (int16_t)ww;
    d.h = (int16_t)hh;
    d.conf = conf;
    d.clase = claseDeEtiqueta(tipo);
    char queEs[20] = "";
    if (!extraerCadena(obj, "n", queEs, sizeof(queEs))) extraerCadena(obj, "nombre", queEs, sizeof(queEs));
    for (char *c = queEs; *c; c++) *c = tolower((unsigned char)*c);
    // etiqueta = que es (zombie, persona...); si no la dio, la clase (objetivo/protegido)
    copiarTexto(d.etiqueta, queEs[0] ? queEs : (tipo[0] ? tipo : "?"), sizeof(d.etiqueta));
  }
  return n;
}

// Envia la foto al proveedor de IA y devuelve el numero de figuras o -1 si fallo.
// Cada paso queda en faseIA para que la pagina muestre el progreso.
int analizarImagen(const uint8_t *jpg, size_t len, Deteccion *det, char *msg, size_t nmsg) {
  static WiFiClientSecure cliente;   // conexion nueva en cada consulta
  static bool preparado = false;
  if (!preparado) {
    cliente.setCACert(CA_NUBE);
    preparado = true;
  }

  // Copia de la configuracion
  char clave[200], modelo[48], objetivo[48], prov[16];
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  copiarTexto(prov, proveedorIA, sizeof(prov));
  copiarTexto(clave, claveApi, sizeof(clave));
  copiarTexto(modelo, modeloIA, sizeof(modelo));
  copiarTexto(objetivo, objetivoIA, sizeof(objetivo));
  float umbral = umbralConfianza;
  ultimoKbFoto = (int)((len + 1023) / 1024);
  xSemaphoreGive(mutexEstado);
  const char *nombre = nombreProveedor(prov);
  const bool openrouter = esOpenRouter(prov);

  // 1) Preparar la peticion: instrucciones + imagen en base64
  ponerFase("1/4 Preparando foto (%u KB)", (unsigned)((len + 1023) / 1024));
  char objetivoEsc[100] = "", modeloEsc[100] = "";
  agregarJson(objetivoEsc, sizeof(objetivoEsc), 0, objetivo);
  agregarJson(modeloEsc, sizeof(modeloEsc), 0, modelo);
  // Opcion "no pensar" (se deja de enviar si el proveedor/modelo la rechaza)
  static bool sinPensarRechazado[2] = { false, false };
  const char *sinPensar = "";
  if (DESACTIVAR_RAZONAMIENTO && !sinPensarRechazado[openrouter ? 1 : 0])
    sinPensar = openrouter ? "\"reasoning\":{\"enabled\":false}," : "\"thinking\":{\"type\":\"disabled\"},";
  size_t k = 0;
  k = agregar(bufCuerpo, CUERPO_MAX, k,
      "{\"model\":\"%s\",\"temperature\":0,\"max_tokens\":%d,\"stream\":false,%s"
      "\"messages\":[{\"role\":\"system\",\"content\":\"", modeloEsc, MAX_TOKENS_IA, sinPensar);
  k = agregar(bufCuerpo, CUERPO_MAX, k, PROMPT_FMT, objetivoEsc, objetivoEsc);
  k = agregar(bufCuerpo, CUERPO_MAX, k,
      "\"},{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":"
      "\"Analiza esta imagen y responde solo con el JSON.\"},"
      "{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,");
  size_t b64 = 0;
  if (mbedtls_base64_encode((unsigned char *)bufCuerpo + k, CUERPO_MAX - k - 32, &b64, jpg, len) != 0) {
    snprintf(msg, nmsg, "Imagen demasiado grande");
    return -1;
  }
  k += b64;
  k = agregar(bufCuerpo, CUERPO_MAX, k, "\"}}]}]}");

  // 2) Conexion segura (TLS) con el servidor
  const char *host = openrouter ? "openrouter.ai" : "api.deepseek.com";
  size_t libre = heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  size_t bloque = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
  ponerFase("2/4 Conectando con %s", host);
  registrarLog("[IA] Conectando con %s (RAM interna libre %u KB, bloque mayor %u KB)",
                host, (unsigned)(libre / 1024), (unsigned)(bloque / 1024));
  uint32_t t0 = millis();
  cliente.stop();

  // a) Buscar la direccion del servidor (DNS). Si el DNS del router falla
  //    (pasa a veces con la red propia y la de casa a la vez), usar DNS publicos.
  IPAddress ipServidor;
  if (!WiFi.hostByName(host, ipServidor) || ipServidor == IPAddress(0, 0, 0, 0)) {
    registrarLog("[IA] No se encontro %s con el DNS del router (%s). Probando DNS publicos 8.8.8.8 y 1.1.1.1",
                 host, WiFi.dnsIP().toString().c_str());
    ip_addr_t d;
    IP_ADDR4(&d, 8, 8, 8, 8);
    dns_setserver(0, &d);
    IP_ADDR4(&d, 1, 1, 1, 1);
    dns_setserver(1, &d);
    if (!WiFi.hostByName(host, ipServidor) || ipServidor == IPAddress(0, 0, 0, 0)) {
      snprintf(msg, nmsg, "No se encuentra %s (DNS): la red de casa no tiene internet?", host);
      return -1;
    }
  }
  registrarLog("[IA] %s = %s (senal Wi-Fi %d dBm)", host, ipServidor.toString().c_str(), (int)WiFi.RSSI());

  // b) Conexion segura (TLS)
  char paso[80];
  snprintf(paso, sizeof(paso), "2/4 Conexion segura (TLS) con %s", host);
  marcarPaso(paso);
  bool conectado = cliente.connect(host, 443, CONEXION_IA_MS);
  if (!conectado && millis() - t0 < 1000) {
    registrarLog("[IA] Fallo instantaneo al conectar (posible falta de conexiones libres): reintento en 0,5 s");
    cliente.stop();
    vTaskDelay(pdMS_TO_TICKS(500));
    t0 = millis();
    conectado = cliente.connect(host, 443, CONEXION_IA_MS);
  }
  if (!conectado) {
    char err[64] = "";
    cliente.lastError(err, sizeof(err));
    uint32_t tarda = millis() - t0;
    snprintf(msg, nmsg, "No conecta con %s (%s) en %lu ms: %s (RAM %u KB)", host,
             ipServidor.toString().c_str(), (unsigned long)tarda, err[0] ? err : "sin respuesta",
             (unsigned)(libre / 1024));
    return -1;
  }
  registrarLog("[IA] Conexion segura lista en %lu ms", (unsigned long)(millis() - t0));

  // 3) Enviar la peticion HTTP escrita a mano.
  // Se usa HTTP/1.0 para que el servidor no responda "por partes" (chunked):
  // el HTTPClient del core 1.0.6 solo espera 1 s entre partes y DeepSeek
  // manda lineas vacias mientras el modelo piensa, asi que llegaba vacio.
  const char *ruta = openrouter ? "/api/v1/chat/completions" : "/chat/completions";
  ponerFase("3/4 Enviando %u KB y esperando a la IA (%s)", (unsigned)(k / 1024), modelo);
  char cab[420];
  int nc = snprintf(cab, sizeof(cab),
      "POST %s HTTP/1.0\r\nHost: %s\r\nUser-Agent: ZombiLaserAI\r\nAccept: application/json\r\n"
      "Content-Type: application/json\r\nContent-Length: %u\r\nConnection: close\r\n%s",
      ruta, host, (unsigned)k, openrouter ? "X-Title: ZombiLaser AI\r\n" : "");
  bool envioOk = cliente.write((const uint8_t *)cab, nc) == (size_t)nc;
  envioOk = envioOk && cliente.print("Authorization: Bearer ") > 0;
  envioOk = envioOk && cliente.write((const uint8_t *)clave, strlen(clave)) == strlen(clave);
  envioOk = envioOk && cliente.print("\r\n\r\n") > 0;
  for (size_t enviado = 0; envioOk && enviado < k; ) {
    size_t trozo = (k - enviado > 4096) ? 4096 : k - enviado;
    size_t w = cliente.write((const uint8_t *)bufCuerpo + enviado, trozo);
    if (w == 0) envioOk = false;
    enviado += w;
  }
  if (!envioOk) {
    cliente.stop();
    snprintf(msg, nmsg, "Se corto la conexion al enviar la foto a %s", nombre);
    return -1;
  }

  // 4) Leer la respuesta completa con nuestro propio tiempo limite
  uint32_t t1 = millis(), primerByte = 0;
  size_t lr = 0;
  long largoEsperado = -1;           // Content-Length, si viene
  char *cuerpo = NULL;
  while (millis() - t1 < ESPERA_IA_MS) {
    int disp = cliente.available();
    if (disp > 0) {
      if (!primerByte) { primerByte = millis(); ponerFase("4/4 Recibiendo respuesta"); }
      if (lr >= RESP_MAX - 1) break;
      int r = cliente.read((uint8_t *)bufResp + lr, (RESP_MAX - 1 - lr < (size_t)disp) ? RESP_MAX - 1 - lr : disp);
      if (r > 0) lr += r;
      bufResp[lr] = 0;
      if (!cuerpo) {
        char *sep = strstr(bufResp, "\r\n\r\n");
        if (sep) {
          cuerpo = sep + 4;
          const char *cl = strcasestr_simple(bufResp, "\r\ncontent-length:");
          if (cl && cl < sep) largoEsperado = strtol(cl + 17, NULL, 10);
        }
      }
      if (cuerpo && largoEsperado >= 0 && (long)(bufResp + lr - cuerpo) >= largoEsperado) break;  // completa
    } else if (!cliente.connected()) {
      break;                         // el servidor termino y cerro
    } else {
      vTaskDelay(pdMS_TO_TICKS(10));
    }
  }
  bool agotado = (millis() - t1 >= ESPERA_IA_MS);
  cliente.stop();
  bufResp[lr] = 0;

  int codigo = 0;
  if (lr > 12 && strncmp(bufResp, "HTTP/1.", 7) == 0) codigo = atoi(bufResp + 9);
  if (cuerpo && strcasestr_simple(bufResp, "\r\ntransfer-encoding: chunked") &&
      strcasestr_simple(bufResp, "\r\ntransfer-encoding: chunked") < cuerpo) {
    desarmarChunked(cuerpo);         // por si el servidor igual respondio por partes
  }
  const char *body = cuerpo ? cuerpo : "";
  while (*body == '\r' || *body == '\n' || *body == ' ' || *body == '\t') body++;   // lineas de "sigo vivo"
  registrarLog("[IA] Respuesta HTTP %d: primer byte a %lu ms, total %lu ms, %u bytes de datos%s",
               codigo, primerByte ? (unsigned long)(primerByte - t1) : 0UL,
               (unsigned long)(millis() - t1), (unsigned)strlen(body), agotado ? " (TIEMPO AGOTADO)" : "");
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  ultimoCodigoHttp = codigo;
  xSemaphoreGive(mutexEstado);
  String resp(body);

  if (codigo <= 0) {
    if (agotado && !primerByte)
      snprintf(msg, nmsg, "%s no respondio en %u s (modelo lento o saturado)", nombre, ESPERA_IA_MS / 1000);
    else
      snprintf(msg, nmsg, "Respuesta incompleta de %s (%u bytes)", nombre, (unsigned)lr);
    return -1;
  }
  if (codigo == 200 && agotado && largoEsperado >= 0) {
    snprintf(msg, nmsg, "%s tardo mas de %u s en terminar la respuesta", nombre, ESPERA_IA_MS / 1000);
    return -1;
  }
  if (codigo != 200) {
    char detalle[64] = "";
    extraerCadena(resp.c_str(), "message", detalle, sizeof(detalle));
    if (codigo == 401) {
      // Pista si la clave parece de otro proveedor
      if (strcmp(proveedorDeClave(clave), prov) != 0)
        snprintf(msg, nmsg, "%s rechazo la clave (401): parece de %s, cambia el proveedor",
                 nombre, nombreProveedor(proveedorDeClave(clave)));
      else
        snprintf(msg, nmsg, "%s rechazo la clave API (401)", nombre);
    }
    else if (codigo == 402) snprintf(msg, nmsg, "Sin saldo en %s (402)", nombre);
    else if (codigo == 429) snprintf(msg, nmsg, "%s: demasiadas consultas (429), espera", nombre);
    else if (codigo == 400 && sinPensar[0] &&
             (strcasestr_simple(resp.c_str(), "thinking") || strcasestr_simple(resp.c_str(), "reasoning"))) {
      sinPensarRechazado[openrouter ? 1 : 0] = true;   // el siguiente intento va sin esa opcion
      snprintf(msg, nmsg, "El modelo no acepta 'no pensar'; se reintenta sin esa opcion");
    }
    else snprintf(msg, nmsg, "%s HTTP %d: %s", nombre, codigo, detalle);
    registrarLargo("[IA] Cuerpo del error:", resp.c_str(), 360);
    return -1;
  }

  // Por que termino el modelo y cuantos tokens uso (diagnostico y costo)
  char motivoFin[24] = "?";
  extraerCadena(resp.c_str(), "finish_reason", motivoFin, sizeof(motivoFin));
  float tokEntrada = 0, tokSalida = 0, tokPensando = 0;
  leerNumero(resp.c_str(), "prompt_tokens", &tokEntrada);
  leerNumero(resp.c_str(), "completion_tokens", &tokSalida);
  leerNumero(resp.c_str(), "reasoning_tokens", &tokPensando);
  bool penso = strcasestr_simple(resp.c_str(), "\"reasoning_content\"") != NULL || tokPensando > 0;
  registrarLog("[IA] Fin: %s | tokens entrada %d, salida %d (pensando %d)%s", motivoFin,
               (int)tokEntrada, (int)tokSalida, (int)tokPensando,
               sinPensar[0] ? " | se pidio no pensar" : "");

  static char contenido[3072];
  bool hayContenido = extraerCadena(resp.c_str(), "content", contenido, sizeof(contenido));
  char *texto = contenido;
  while (*texto == ' ' || *texto == '\n' || *texto == '\t') texto++;
  if (!hayContenido || !texto[0]) {
    if (!strcmp(motivoFin, "length"))
      snprintf(msg, nmsg, "El modelo se quedo sin tokens%s antes de responder", penso ? " pensando" : "");
    else
      snprintf(msg, nmsg, "%s devolvio el texto vacio (fin: %s%s)", nombre, motivoFin, penso ? ", estuvo pensando" : "");
    registrarLargo("[IA] Inicio de la respuesta:", resp.c_str(), 600);
    return -1;
  }
  int n = parsearFiguras(texto, det, umbral);
  if (n < 0) {
    snprintf(msg, nmsg, "%s no respondio en JSON", nombre);
    registrarLargo("[IA] Texto no valido:", texto, 480);
    return -1;
  }
  registrarLargo("[IA] Texto del modelo:", texto, 480);

  // Lo que la IA dice que hay en el centro exacto (segunda confirmacion para la mira)
  char centro[12] = "?";
  if (!extraerCadena(texto, "centro", centro, sizeof(centro))) copiarTexto(centro, "?", sizeof(centro));
  for (char *c = centro; *c; c++) *c = tolower((unsigned char)*c);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  copiarTexto(centroSegunIA, centro, sizeof(centroSegunIA));
  xSemaphoreGive(mutexEstado);
  return n;
}
#endif

// =====================================================================
// SEGUIMIENTO DE FIGURAS (se llama con mutexEstado tomado)
// =====================================================================
// Une cada deteccion con la pista mas cercana de la MISMA clase. Una
// figura se cuenta una sola vez, al confirmarse tras FRAMES_CONFIRMAR.
void actualizarSeguimiento() {
  bool pistaUsada[MAX_PISTAS] = {0};
  bool detUsada[MAX_DET] = {0};

  while (true) {
    int mejorP = -1, mejorD = -1;
    float mejorDist = DIST_MAX_SEGUIMIENTO;
    for (int p = 0; p < MAX_PISTAS; p++) {
      if (!pistas[p].activa || pistaUsada[p]) continue;
      for (int i = 0; i < numDetecciones; i++) {
        if (detUsada[i] || detecciones[i].clase != pistas[p].clase) continue;
        float dx = (detecciones[i].x + detecciones[i].w / 2.0f) - pistas[p].x;
        float dy = (detecciones[i].y + detecciones[i].h / 2.0f) - pistas[p].y;
        float dist = sqrtf(dx * dx + dy * dy);
        if (dist < mejorDist) { mejorDist = dist; mejorP = p; mejorD = i; }
      }
    }
    if (mejorP < 0) break;
    Pista &pt = pistas[mejorP];
    Deteccion &d = detecciones[mejorD];
    pt.x = pt.x * 0.4f + (d.x + d.w / 2.0f) * 0.6f;
    pt.y = pt.y * 0.4f + (d.y + d.h / 2.0f) * 0.6f;
    pt.visto++;
    pt.perdido = 0;
    copiarTexto(pt.nombre, d.etiqueta, sizeof(pt.nombre));
    if (!pt.confirmada && pt.visto >= FRAMES_CONFIRMAR) {
      pt.confirmada = true;
      if (pt.clase == CLASE_ZOMBIE)  { totalZombie++;  registrarLog("[SEGUIMIENTO] Zombie #%u confirmado: %s (total %lu)", pt.id, pt.nombre, (unsigned long)totalZombie); }
      if (pt.clase == CLASE_PROTEGIDO) { totalProtegido++; registrarLog("[SEGUIMIENTO] Protegido #%u confirmado: %s (total %lu)", pt.id, pt.nombre, (unsigned long)totalProtegido); }
    }
    d.id = pt.id;
    d.confirmada = pt.confirmada;
    pistaUsada[mejorP] = true;
    detUsada[mejorD] = true;
  }

  for (int p = 0; p < MAX_PISTAS; p++) {
    if (pistas[p].activa && !pistaUsada[p]) {
      if (++pistas[p].perdido > FRAMES_PERDIDA) pistas[p].activa = false;
    }
  }

  for (int i = 0; i < numDetecciones; i++) {
    if (detUsada[i]) continue;
    int libre = -1, peor = 0;
    for (int p = 0; p < MAX_PISTAS; p++) {
      if (!pistas[p].activa) { libre = p; break; }
      if (pistas[p].perdido > pistas[peor].perdido) peor = p;
    }
    if (libre < 0) libre = peor;
    Pista &pt = pistas[libre];
    pt.activa = true;
    pt.id = siguienteId++;
    if (siguienteId == 0) siguienteId = 1;
    pt.clase = detecciones[i].clase;
    pt.x = detecciones[i].x + detecciones[i].w / 2.0f;
    pt.y = detecciones[i].y + detecciones[i].h / 2.0f;
    pt.visto = 1;
    pt.perdido = 0;
    pt.blancoContado = false;
    copiarTexto(pt.nombre, detecciones[i].etiqueta, sizeof(pt.nombre));
    pt.confirmada = (FRAMES_CONFIRMAR <= 1);
    if (pt.confirmada) {
      if (pt.clase == CLASE_ZOMBIE)  totalZombie++;
      if (pt.clase == CLASE_PROTEGIDO) totalProtegido++;
    }
    detecciones[i].id = pt.id;
    detecciones[i].confirmada = pt.confirmada;
  }

  zombieEnVista = protegidoEnVista = 0;
  for (int p = 0; p < MAX_PISTAS; p++) {
    if (!pistas[p].activa || !pistas[p].confirmada || pistas[p].perdido) continue;
    if (pistas[p].clase == CLASE_ZOMBIE)  zombieEnVista++;
    if (pistas[p].clase == CLASE_PROTEGIDO) protegidoEnVista++;
  }
}

static void limpiarDetecciones() {
  numDetecciones = 0;
  zombieEnVista = protegidoEnVista = 0;
  if (enElBlanco) registrarLog("[MIRA] Sin datos de IA: se cancela el blanco");
  enElBlanco = false;
  centroBloqueado = false;
  idEnBlanco = 0;
  nombreEnMira[0] = 0;
}

// Copia las detecciones nuevas marcando cuales estan en la mira (centro).
// Con soloCentro activo se descarta todo lo que este fuera de la mira,
// salvo algo protegido que cubra el centro (se muestra como proteccion).
// Se llama con mutexEstado tomado.
static void prepararDeteccionesMira(const Deteccion *nuevas, int n) {
  const float cxm = CAM_ANCHO / 2.0f, cym = CAM_ALTO / 2.0f;
  const float radio = toleranciaCentro * CAM_ANCHO;
  int m = 0;
  for (int i = 0; i < n && m < MAX_DET; i++) {
    Deteccion d = nuevas[i];
    float dx = d.x + d.w / 2.0f - cxm, dy = d.y + d.h / 2.0f - cym;
    d.enCentro = sqrtf(dx * dx + dy * dy) <= radio;
    bool cubreCentro = cxm >= d.x && cxm <= d.x + d.w && cym >= d.y && cym <= d.y + d.h;
    if (soloCentro && !d.enCentro && !(d.clase == CLASE_PROTEGIDO && cubreCentro)) continue;
    d.id = 0;
    d.confirmada = false;
    detecciones[m++] = d;
  }
  numDetecciones = m;
}

// Decide si hay un zombie en el blanco despues del seguimiento.
// Se llama con mutexEstado tomado.
static void decidirMira() {
  static int motivoAnterior = -1;
  bool iaDiceProtegido = strcmp(centroSegunIA, ETIQUETA_PROTEGIDO) == 0;
  bool iaCoincide = strcmp(centroSegunIA, "?") == 0 || strcmp(centroSegunIA, ETIQUETA_ZOMBIE) == 0;
  uint16_t id = 0;
  bool hayProtegido = iaDiceProtegido;
  char nomProtegido[20] = "", nomZombie[20] = "";
  for (int i = 0; i < numDetecciones; i++) {
    const Deteccion &d = detecciones[i];
    if (!d.enCentro) continue;
    if (d.clase == CLASE_PROTEGIDO) {
      hayProtegido = true;
      if (!nomProtegido[0]) copiarTexto(nomProtegido, d.etiqueta, sizeof(nomProtegido));
    }
    if (d.clase == CLASE_ZOMBIE && !id) {   // sin esperar confirmacion: dispara al que vea
      id = d.id;
      copiarTexto(nomZombie, d.etiqueta, sizeof(nomZombie));
    }
  }
  if (hayProtegido && !nomProtegido[0]) copiarTexto(nomProtegido, "protegido", sizeof(nomProtegido));
  copiarTexto(nombreEnMira, hayProtegido ? nomProtegido : nomZombie, sizeof(nombreEnMira));
  bool antes = enElBlanco;
  centroBloqueado = hayProtegido;
  idEnBlanco = id;
  enElBlanco = id && !hayProtegido && iaCoincide;

  if (enElBlanco) {
    ultimoZombieMs = millis();
    for (int p = 0; p < MAX_PISTAS; p++) {
      if (pistas[p].activa && pistas[p].id == id && !pistas[p].blancoContado) {
        pistas[p].blancoContado = true;
        totalEnBlanco++;
      }
    }
  }

  // Historial: solo cuando cambia la situacion
  int motivo = enElBlanco ? 1 : (id && hayProtegido) ? 2 : (id && !iaCoincide) ? 3 : hayProtegido ? 4 : 0;
  if (motivo != motivoAnterior) {
    switch (motivo) {
      case 1: registrarLog("[MIRA] EN EL BLANCO: zombie #%u (%s) en el centro (IA dice: %s)", id, nomZombie, centroSegunIA); break;
      case 2: registrarLog("[MIRA] Bloqueado: hay zombie #%u (%s) pero tambien algo protegido (%s) en la mira", id, nomZombie, nomProtegido); break;
      case 3: registrarLog("[MIRA] Zombie #%u en la mira, pero la IA dice que en el centro hay '%s': no se dispara", id, centroSegunIA); break;
      case 4: registrarLog("[MIRA] %s en la mira: protegido", nomProtegido); break;
      default: if (antes || motivoAnterior > 0) registrarLog("[MIRA] Mira libre (nada que senalar en el centro)"); break;
    }
    motivoAnterior = motivo;
  }
}

// =====================================================================
// TAREA DE IA (separada del video para que este no se congele)
// =====================================================================
void tareaIA(void *arg) {
  uint8_t *jpg = (uint8_t *)ps_malloc(JPEG_MAX);
  static Deteccion nuevas[MAX_DET];
  uint32_t ultimaSec = 0, ultimoInicio = 0;
  uint32_t fallosIA = 0, pausaHasta = 0;   // pausa creciente tras errores (cada consulta se cobra)
  char msg[96];

  for (;;) {
    if (!jpg || !camaraLista || secuenciaJpeg == ultimaSec ||
        millis() - ultimoInicio < INTERVALO_IA_MS || (int32_t)(pausaHasta - millis()) > 0) {
      vTaskDelay(pdMS_TO_TICKS(20));
      continue;
    }

#if !USAR_EDGE_IMPULSE
    // Condiciones para consultar a DeepSeek
    const char *espera = NULL;
    xSemaphoreTake(mutexEstado, portMAX_DELAY);
    if (!iaActiva) espera = "Pausada";
    else if (!claveApi[0]) espera = "Falta la clave API";
    else if (WiFi.status() != WL_CONNECTED) espera = "Sin internet: conecta la Wi-Fi de casa";
    if (espera) {
      copiarTexto(estadoIA, espera, sizeof(estadoIA));
      if (strcmp(faseIA, espera) != 0) {
        copiarTexto(faseIA, espera, sizeof(faseIA));
        faseDesdeMs = millis();
        registrarLog("[IA] En espera: %s", espera);
      }
      errorIA = false;
      limpiarDetecciones();
    }
    xSemaphoreGive(mutexEstado);
    if (espera) { fallosIA = 0; pausaHasta = 0; vTaskDelay(pdMS_TO_TICKS(300)); continue; }
#endif

    size_t len = 0;
    xSemaphoreTake(mutexJpeg, portMAX_DELAY);
    len = lenJpeg;
    if (len) memcpy(jpg, bufJpeg, len);
    ultimaSec = secuenciaJpeg;
    xSemaphoreGive(mutexJpeg);
    if (!len) continue;

    ultimoInicio = millis();
#if USAR_EDGE_IMPULSE
    ponerFase("Analizando en el chip (Edge Impulse)");
#else
    xSemaphoreTake(mutexEstado, portMAX_DELAY);
    snprintf(estadoIA, sizeof(estadoIA), "Enviando foto a %s...", nombreProveedor(proveedorIA));
    xSemaphoreGive(mutexEstado);
#endif
    int n = analizarImagen(jpg, len, nuevas, msg, sizeof(msg));
    uint32_t duracion = millis() - ultimoInicio;

    xSemaphoreTake(mutexEstado, portMAX_DELAY);
#if !USAR_EDGE_IMPULSE
    consultasIA++;
#endif
    if (n < 0) {
      errorIA = true;
      escribirLaser(false);
      limpiarDetecciones();
      snprintf(estadoIA, sizeof(estadoIA), "Error: %s", msg);
      snprintf(ultimoResultadoIA, sizeof(ultimoResultadoIA), "Error tras %.1f s: %s", duracion / 1000.0f, msg);
      registrarLog("[IA] ERROR: %s", msg);
    } else {
      errorIA = false;
      prepararDeteccionesMira(nuevas, n);
      if (pedidoReinicio) {
        memset(pistas, 0, sizeof(pistas));
        totalZombie = totalProtegido = totalInferencias = 0;
        totalEnBlanco = 0;
        totalDisparos = 0;
#if !USAR_EDGE_IMPULSE
        consultasIA = 0;
#endif
        siguienteId = 1;
        pedidoReinicio = false;
      }
      actualizarSeguimiento();
      decidirMira();
      totalInferencias++;
      msInferencia = duracion;
      uint32_t ciclo = millis() - ultimoInicio;
      if (ciclo < INTERVALO_IA_MS) ciclo = INTERVALO_IA_MS;
      float actual = 1000.0f / ciclo;
      fps = (fps == 0) ? actual : fps * 0.7f + actual * 0.3f;
      int nm = 0, nc = 0;
      for (int i = 0; i < n; i++) { if (nuevas[i].clase == CLASE_ZOMBIE) nm++; else if (nuevas[i].clase == CLASE_PROTEGIDO) nc++; }
      snprintf(estadoIA, sizeof(estadoIA), "Analizando (%d figuras en la ultima imagen)", n);
      snprintf(ultimoResultadoIA, sizeof(ultimoResultadoIA),
               "OK en %.1f s: %d zombie, %d protegido, %d otras", duracion / 1000.0f, nm, nc, n - nm - nc);
      ultimaInferenciaOkMs = millis();
    }
    ultimoResultadoMs = millis();
    registrarLog("[IA] Consulta #%lu -> %s", (unsigned long)(++numeroConsulta), ultimoResultadoIA);
    if (n < 0) {
      fallosIA++;
      uint32_t pausa = 5000UL * fallosIA;
      if (pausa > 60000UL) pausa = 60000UL;
      pausaHasta = millis() + pausa;
      snprintf(faseIA, sizeof(faseIA), "Fallo #%lu: nuevo intento en %lu s", (unsigned long)fallosIA, (unsigned long)(pausa / 1000));
    } else {
      fallosIA = 0;
      pausaHasta = 0;
      copiarTexto(faseIA, "Esperando la siguiente foto", sizeof(faseIA));
    }
    faseDesdeMs = millis();
    xSemaphoreGive(mutexEstado);
    if (n < 0) registrarLog("[IA] %s", faseIA);
  }
}

// =====================================================================
// WI-FI DE CASA (modo AP + estacion)
// =====================================================================
void cargarConfiguracion() {
  prefs.begin(NVS_NOMBRE, true);
  copiarTexto(wifiSsid, prefs.getString("ssid", "").c_str(), sizeof(wifiSsid));
  copiarTexto(wifiPass, prefs.getString("pass", "").c_str(), sizeof(wifiPass));
  copiarTexto(claveApi, prefs.getString("clave", CLAVE_API_CODIGO).c_str(), sizeof(claveApi));
  if (!claveApi[0]) copiarTexto(claveApi, CLAVE_API_CODIGO, sizeof(claveApi));
  const char *provInicial = claveApi[0] ? proveedorDeClave(claveApi) : PROVEEDOR_DEFECTO;
  copiarTexto(proveedorIA, prefs.getString("prov", provInicial).c_str(), sizeof(proveedorIA));
  if (!esOpenRouter(proveedorIA)) copiarTexto(proveedorIA, "deepseek", sizeof(proveedorIA));
  copiarTexto(modeloIA, prefs.getString("modelo", modeloDefecto(proveedorIA)).c_str(), sizeof(modeloIA));
  copiarTexto(objetivoIA, prefs.getString("objetivo", OBJETIVO_DEFECTO).c_str(), sizeof(objetivoIA));
  voltearVertical  = prefs.getBool("vflip", false);
  espejoHorizontal = prefs.getBool("hmirror", false);
  prefs.end();
  ajustarModelo(proveedorIA, modeloIA, sizeof(modeloIA));
}

void manejarWifi() {
  if (pedidoConectar) {
    pedidoConectar = false;
    WiFi.disconnect();
    delay(50);
    if (wifiSsid[0]) {
      WiFi.begin(wifiSsid, wifiPass[0] ? wifiPass : NULL);
      intentandoWifi = true;
      inicioIntentoWifi = millis();
      snprintf(estadoWifi, sizeof(estadoWifi), "Conectando a %s...", wifiSsid);
      registrarLog("[WIFI] Conectando a %s", wifiSsid);
    } else {
      intentandoWifi = false;
      copiarTexto(estadoWifi, "Sin red guardada", sizeof(estadoWifi));
    }
    return;
  }

  // (los primeros 2 s tras pedir conexion el estado puede ser el de la red anterior)
  bool recienPedido = intentandoWifi && millis() - inicioIntentoWifi < 2000;
  if (WiFi.status() == WL_CONNECTED && !recienPedido) {
    if (intentandoWifi || strncmp(estadoWifi, "Conectado", 9) != 0) {
      intentandoWifi = false;
      snprintf(estadoWifi, sizeof(estadoWifi), "Conectado a %s", wifiSsid);
      registrarLog("[WIFI] Conectado a %s. IP en casa: http://%s/  (senal %d dBm)", wifiSsid,
                   WiFi.localIP().toString().c_str(), WiFi.RSSI());
      if (!mdnsIniciado && MDNS.begin(NOMBRE_LOCAL)) {
        MDNS.addService("http", "tcp", 80);
        mdnsIniciado = true;
      }
    }
    return;
  }
  if (recienPedido) return;

  // Si no conecta en 20 s se deja de intentar (reintentar sin parar
  // molesta a la red propia ZombiLaserAI). Nuevo intento cada 60 s.
  if (intentandoWifi && millis() - inicioIntentoWifi > 20000) {
    WiFi.disconnect();
    intentandoWifi = false;
    ultimoFalloWifi = millis();
    snprintf(estadoWifi, sizeof(estadoWifi), "No se pudo conectar a %s", wifiSsid);
    registrarLog("[WIFI] No se pudo conectar a %s (reintento en 60 s)", wifiSsid);
  } else if (!intentandoWifi && wifiSsid[0] && millis() - ultimoFalloWifi > 60000) {
    pedidoConectar = true;
  } else if (!intentandoWifi && wifiSsid[0] && strncmp(estadoWifi, "Conectado", 9) == 0) {
    snprintf(estadoWifi, sizeof(estadoWifi), "Se perdio la conexion con %s", wifiSsid);
    registrarLog("[WIFI] Se perdio la conexion con %s", wifiSsid);
    ultimoFalloWifi = millis() - 50000;   // reintenta en ~10 s
  }
}

// =====================================================================
// SERVIDOR WEB
// =====================================================================
static esp_err_t enviarTexto(httpd_req_t *req, const char *tipo, const char *txt) {
  httpd_resp_set_type(req, tipo);
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  return httpd_resp_send(req, txt, strlen(txt));
}

static esp_err_t manejarPagina(httpd_req_t *req) {
  return enviarTexto(req, "text/html; charset=utf-8", PAGINA_HTML);
}

static esp_err_t manejarEstado(httpd_req_t *req) {
  const size_t N = 6144;
  char *b = (char *)malloc(N);
  if (!b) return httpd_resp_send_500(req);
  size_t k = 0;

  bool staOk = WiFi.status() == WL_CONNECTED;
  String ipCasa = staOk ? WiFi.localIP().toString() : String("");
  int rssi = staOk ? WiFi.RSSI() : 0;

  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  bool ok = !errorSistema && !errorIA;
  k = agregar(b, N, k, "{\"ok\":%s,\"error\":\"", ok ? "true" : "false");
  k = agregarJson(b, N, k, errorSistema ? mensajeError : (errorIA ? estadoIA : ""));
  k = agregar(b, N, k,
    "\",\"ancho\":%d,\"alto\":%d,\"recorte\":[%d,%d,%d,%d],"
    "\"fps\":%.2f,\"msInferencia\":%d,\"inferencias\":%lu,"
    "\"zombieTotal\":%lu,\"protegidoTotal\":%lu,\"zombieAhora\":%d,\"protegidoAhora\":%d,"
    "\"umbral\":%.2f,"
    "\"laser\":{\"armado\":%s,\"on\":%s,\"disparos\":%lu,\"resta\":%lu},\"uptime\":%lu,",
    CAM_ANCHO, CAM_ALTO, recorteX, recorteY, recorteW, recorteH,
    fps, msInferencia, (unsigned long)totalInferencias,
    (unsigned long)totalZombie, (unsigned long)totalProtegido, zombieEnVista, protegidoEnVista,
    umbralConfianza,
    laserArmado ? "true" : "false", laserEncendido ? "true" : "false", (unsigned long)totalDisparos,
    laserArmado ? (unsigned long)((LASER_ARMADO_MAX_MS - (millis() - laserArmadoDesdeMs)) / 1000) : 0UL,
    (unsigned long)(millis() / 1000));

  // Punto de mira (centro)
  k = agregar(b, N, k, "\"mira\":{\"r\":%d,\"tol\":%.2f,\"solo\":%s,\"vf\":%s,\"hm\":%s,\"blanco\":%s,\"bloq\":%s,\"id\":%u,\"total\":%lu,\"ia\":\"",
              (int)(toleranciaCentro * CAM_ANCHO + 0.5f), toleranciaCentro, soloCentro ? "true" : "false",
              voltearVertical ? "true" : "false", espejoHorizontal ? "true" : "false",
              enElBlanco ? "true" : "false", centroBloqueado ? "true" : "false", idEnBlanco,
              (unsigned long)totalEnBlanco);
  k = agregarJson(b, N, k, centroSegunIA);
  k = agregar(b, N, k, "\",\"nom\":\"");
  k = agregarJson(b, N, k, nombreEnMira);
  k = agregar(b, N, k, "\"},");

  // Wi-Fi
  k = agregar(b, N, k, "\"wifi\":{\"ap\":\"%s\",\"apIp\":\"%s\",\"sta\":%s,\"ssid\":\"",
              AP_SSID, WiFi.softAPIP().toString().c_str(), staOk ? "true" : "false");
  k = agregarJson(b, N, k, wifiSsid);
  k = agregar(b, N, k, "\",\"ip\":\"%s\",\"rssi\":%d,\"local\":\"%s.local\",\"estado\":\"",
              ipCasa.c_str(), rssi, NOMBRE_LOCAL);
  k = agregarJson(b, N, k, estadoWifi);
  k = agregar(b, N, k, "\"},");

  // IA
#if USAR_EDGE_IMPULSE
  k = agregar(b, N, k, "\"ia\":{\"motor\":\"Edge Impulse FOMO %dx%d\",\"nube\":false,\"estado\":\"",
              EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);
  k = agregarJson(b, N, k, estadoIA);
  k = agregar(b, N, k, "\"},");
#else
  k = agregar(b, N, k, "\"ia\":{\"motor\":\"%s (nube)\",\"prov\":\"%s\",\"nube\":true,\"activa\":%s,"
              "\"clave\":%s,\"consultas\":%lu,\"modelo\":\"",
              nombreProveedor(proveedorIA), proveedorIA,
              iaActiva ? "true" : "false", claveApi[0] ? "true" : "false",
              (unsigned long)consultasIA);
  k = agregarJson(b, N, k, modeloIA);
  k = agregar(b, N, k, "\",\"objetivo\":\"");
  k = agregarJson(b, N, k, objetivoIA);
  k = agregar(b, N, k, "\",\"estado\":\"");
  k = agregarJson(b, N, k, estadoIA);
  k = agregar(b, N, k, "\",\"fase\":\"");
  k = agregarJson(b, N, k, faseIA);
  k = agregar(b, N, k, "\",\"faseSeg\":%lu,\"ultimo\":\"", (unsigned long)((millis() - faseDesdeMs) / 1000));
  k = agregarJson(b, N, k, ultimoResultadoIA);
  k = agregar(b, N, k, "\",\"ultimoHace\":%ld,\"http\":%d,\"kb\":%d,\"ram\":%u},",
              ultimoResultadoMs ? (long)((millis() - ultimoResultadoMs) / 1000) : -1L,
              ultimoCodigoHttp, ultimoKbFoto,
              (unsigned)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) / 1024));
#endif

  // Detecciones
  k = agregar(b, N, k, "\"det\":[");
  for (int i = 0; i < numDetecciones; i++) {
    Deteccion &d = detecciones[i];
    k = agregar(b, N, k, "%s{\"id\":%u,\"c\":%u,\"e\":\"", i ? "," : "", d.id, d.clase);
    k = agregarJson(b, N, k, d.etiqueta);
    k = agregar(b, N, k, "\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"p\":%.2f,\"ok\":%s,\"z\":%s}",
                d.x, d.y, d.w, d.h, d.conf, d.confirmada ? "true" : "false", d.enCentro ? "true" : "false");
  }
  xSemaphoreGive(mutexEstado);
  k = agregar(b, N, k, "]}");

  httpd_resp_set_type(req, "application/json");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  esp_err_t r = httpd_resp_send(req, b, k);
  free(b);
  return r;
}

static esp_err_t manejarControl(httpd_req_t *req) {
  char q[96], var[24], val[16];
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) != ESP_OK ||
      httpd_query_key_value(q, "var", var, sizeof(var)) != ESP_OK ||
      httpd_query_key_value(q, "val", val, sizeof(val)) != ESP_OK) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Parametros invalidos");
    return ESP_FAIL;
  }
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  if (!strcmp(var, "umbral")) {
    float u = atof(val);
    if (u >= 0.10f && u <= 0.99f) { umbralConfianza = u; registrarLog("[CONTROL] Confianza minima: %d%%", (int)(u * 100 + 0.5f)); }
  } else if (!strcmp(var, "reiniciar")) {
    pedidoReinicio = true;
    registrarLog("[CONTROL] Reiniciar contadores (se aplica con el siguiente analisis)");
  } else if (!strcmp(var, "tol")) {
    float t = atof(val);
    if (t >= 0.02f && t <= 0.30f) {
      toleranciaCentro = t;
      registrarLog("[CONTROL] Tolerancia de la mira: %d%% del ancho (radio %d px)",
                   (int)(t * 100 + 0.5f), (int)(t * CAM_ANCHO + 0.5f));
    }
  } else if (!strcmp(var, "solocentro")) {
    soloCentro = atoi(val) != 0;
    registrarLog("[CONTROL] Solo detectar en el centro: %s", soloCentro ? "SI" : "no (se ve todo, pero solo dispara en el centro)");
  } else if (!strcmp(var, "vflip") || !strcmp(var, "hmirror")) {
    bool vertical = !strcmp(var, "vflip");
    bool on = atoi(val) != 0;
    if (vertical) voltearVertical = on; else espejoHorizontal = on;
    sensor_t *s = camaraLista ? esp_camera_sensor_get() : NULL;
    if (s) { if (vertical) s->set_vflip(s, on ? 1 : 0); else s->set_hmirror(s, on ? 1 : 0); }
    prefs.begin(NVS_NOMBRE, false);
    prefs.putBool(vertical ? "vflip" : "hmirror", on);
    prefs.end();
    registrarLog("[CONTROL] %s: %s", vertical ? "Voltear vertical" : "Espejo horizontal", on ? "SI" : "no");
  } else if (!strcmp(var, "laser")) {
    if (atoi(val)) {
      armarLaser("desde la pagina");
    } else {
      desarmarLaser("desde la pagina");
    }
  } else if (!strcmp(var, "probarlaser")) {
    if (!laserArmado) registrarLog("[LASER] Prueba rechazada: el laser esta desarmado");
    else if (errorSistema || errorIA) registrarLog("[LASER] Prueba rechazada: hay un error");
    else pruebaLaserHasta = millis() + LASER_PRUEBA_MS;
  } else if (!strcmp(var, "iaactiva")) {
    iaActiva = atoi(val) != 0;
    if (!iaActiva) desarmarLaser("analisis IA pausado");
    else if (LASER_ARMADO_POR_DEFECTO) armarLaser("por defecto al activar la IA");
    const char *t = iaActiva ? "Activando: esperando la primera foto..." : "Pausada";
    copiarTexto(estadoIA, t, sizeof(estadoIA));
    copiarTexto(faseIA, t, sizeof(faseIA));
    faseDesdeMs = millis();
    registrarLog("[CONTROL] Analisis IA %s", iaActiva ? "ACTIVADO" : "pausado");
  }
  xSemaphoreGive(mutexEstado);
  return enviarTexto(req, "text/plain", "OK");
}

// Lee el cuerpo de un POST (formulario) en buf.
static bool leerCuerpo(httpd_req_t *req, char *buf, size_t n) {
  if (req->content_len >= n) return false;
  size_t leido = 0;
  while (leido < req->content_len) {
    int r = httpd_req_recv(req, buf + leido, req->content_len - leido);
    if (r <= 0) return false;
    leido += r;
  }
  buf[leido] = 0;
  return true;
}

static bool campo(const char *cuerpo, const char *clave, char *out, size_t n) {
  if (httpd_query_key_value(cuerpo, clave, out, n) != ESP_OK) { out[0] = 0; return false; }
  decodificarUrl(out);
  return true;
}

// Lista de redes Wi-Fi. ?nuevo=1 inicia una busqueda nueva.
static esp_err_t manejarRedes(httpd_req_t *req) {
  char q[32], v[4];
  bool nuevo = httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
               httpd_query_key_value(q, "nuevo", v, sizeof(v)) == ESP_OK;
  int n = WiFi.scanComplete();
  if (nuevo && n != WIFI_SCAN_RUNNING) {
    WiFi.scanDelete();
    WiFi.scanNetworks(true, false);
    return enviarTexto(req, "application/json", "{\"buscando\":true}");
  }
  if (n == WIFI_SCAN_RUNNING) return enviarTexto(req, "application/json", "{\"buscando\":true}");
  if (n == WIFI_SCAN_FAILED) {
    WiFi.scanNetworks(true, false);
    return enviarTexto(req, "application/json", "{\"buscando\":true}");
  }

  const size_t N = 4096;
  char *b = (char *)malloc(N);
  if (!b) return httpd_resp_send_500(req);
  size_t k = agregar(b, N, 0, "{\"buscando\":false,\"redes\":[");
  bool primero = true;
  for (int i = 0; i < n && i < 40; i++) {
    String s = WiFi.SSID(i);
    if (!s.length()) continue;
    bool repetida = false;                       // misma red en varios puntos
    for (int j = 0; j < i; j++) if (WiFi.SSID(j) == s) { repetida = true; break; }
    if (repetida) continue;
    k = agregar(b, N, k, "%s{\"s\":\"", primero ? "" : ",");
    k = agregarJson(b, N, k, s.c_str());
    k = agregar(b, N, k, "\",\"r\":%d,\"c\":%s}", WiFi.RSSI(i),
                WiFi.encryptionType(i) == WIFI_AUTH_OPEN ? "false" : "true");
    primero = false;
  }
  k = agregar(b, N, k, "]}");
  httpd_resp_set_type(req, "application/json");
  esp_err_t r = httpd_resp_send(req, b, k);
  free(b);
  return r;
}

// Guarda la red de casa y se conecta.
static esp_err_t manejarWifiPost(httpd_req_t *req) {
  char cuerpo[256], ssid[33], pass[65];
  if (!leerCuerpo(req, cuerpo, sizeof(cuerpo)) || !campo(cuerpo, "ssid", ssid, sizeof(ssid)) || !ssid[0]) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Falta el nombre de la red");
    return ESP_FAIL;
  }
  campo(cuerpo, "pass", pass, sizeof(pass));
  prefs.begin(NVS_NOMBRE, false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
  copiarTexto(wifiSsid, ssid, sizeof(wifiSsid));
  copiarTexto(wifiPass, pass, sizeof(wifiPass));
  pedidoConectar = true;
  registrarLog("[WIFI] Red guardada desde la web: %s (%s)", ssid, pass[0] ? "con contrasena" : "abierta");
  return enviarTexto(req, "text/plain", "OK");
}

static esp_err_t manejarOlvidar(httpd_req_t *req) {
  prefs.begin(NVS_NOMBRE, false);
  prefs.remove("ssid");
  prefs.remove("pass");
  prefs.end();
  wifiSsid[0] = 0;
  wifiPass[0] = 0;
  pedidoConectar = true;     // desconecta y queda sin red
  registrarLog("[WIFI] Red de casa olvidada");
  return enviarTexto(req, "text/plain", "OK");
}

// Configuracion de la IA (la clave nunca se devuelve a la pagina).
static esp_err_t manejarIaPost(httpd_req_t *req) {
  char cuerpo[512], clave[200], modelo[48], objetivo[48], borrar[4], prov[16];
  if (!leerCuerpo(req, cuerpo, sizeof(cuerpo))) {
    httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Datos invalidos");
    return ESP_FAIL;
  }
  campo(cuerpo, "clave", clave, sizeof(clave));
  campo(cuerpo, "modelo", modelo, sizeof(modelo));
  campo(cuerpo, "objetivo", objetivo, sizeof(objetivo));
  campo(cuerpo, "borrar", borrar, sizeof(borrar));
  campo(cuerpo, "prov", prov, sizeof(prov));
  // Una clave nueva decide el proveedor (sk-or- = OpenRouter)
  if (clave[0]) copiarTexto(prov, proveedorDeClave(clave), sizeof(prov));

  prefs.begin(NVS_NOMBRE, false);
  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  if (borrar[0] == '1') { claveApi[0] = 0; prefs.remove("clave"); }
  else if (clave[0])    { copiarTexto(claveApi, clave, sizeof(claveApi)); prefs.putString("clave", clave); }
  if (prov[0]) {
    copiarTexto(proveedorIA, esOpenRouter(prov) ? "openrouter" : "deepseek", sizeof(proveedorIA));
    prefs.putString("prov", proveedorIA);
  }
  if (modelo[0]) copiarTexto(modeloIA, modelo, sizeof(modeloIA));
  ajustarModelo(proveedorIA, modeloIA, sizeof(modeloIA));
  prefs.putString("modelo", modeloIA);
  if (objetivo[0]) { copiarTexto(objetivoIA, objetivo, sizeof(objetivoIA)); prefs.putString("objetivo", objetivo); }
  errorIA = false;
  registrarLog("[CONFIG] IA guardada: proveedor %s, modelo %s, objetivo %s, clave %s",
               nombreProveedor(proveedorIA), modeloIA, objetivoIA,
               borrar[0] == '1' ? "BORRADA" : (clave[0] ? "nueva" : (claveApi[0] ? "sin cambios" : "FALTA")));
  xSemaphoreGive(mutexEstado);
  prefs.end();
  memset(clave, 0, sizeof(clave));
  memset(cuerpo, 0, sizeof(cuerpo));
  return enviarTexto(req, "text/plain", "OK");
}

// Historial: /log?desde=N devuelve las lineas nuevas.
// Primera linea "#<siguiente>" y despues una linea por evento.
static esp_err_t manejarLog(httpd_req_t *req) {
  char q[32], v[12];
  uint32_t desde = 0;
  if (httpd_req_get_url_query_str(req, q, sizeof(q)) == ESP_OK &&
      httpd_query_key_value(q, "desde", v, sizeof(v)) == ESP_OK) desde = strtoul(v, NULL, 10);
  uint32_t fin = secuenciaLog;
  if (desde > fin) desde = 0;                                  // la placa se reinicio
  if (fin - desde > LOG_LINEAS) desde = fin - LOG_LINEAS;      // solo quedan las ultimas
  httpd_resp_set_type(req, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(req, "Cache-Control", "no-store");
  char linea[LOG_ANCHO + 2];
  int n = snprintf(linea, sizeof(linea), "#%lu\n", (unsigned long)fin);
  if (httpd_resp_send_chunk(req, linea, n) != ESP_OK) return ESP_FAIL;
  for (uint32_t i = desde; i < fin && bufLog; i++) {
    xSemaphoreTake(mutexLog, portMAX_DELAY);
    strncpy(linea, bufLog + (i % LOG_LINEAS) * LOG_ANCHO, LOG_ANCHO);
    xSemaphoreGive(mutexLog);
    linea[LOG_ANCHO] = 0;
    n = strlen(linea);
    linea[n++] = '\n';
    if (httpd_resp_send_chunk(req, linea, n) != ESP_OK) return ESP_FAIL;
  }
  return httpd_resp_send_chunk(req, NULL, 0);
}

static esp_err_t manejarCaptura(httpd_req_t *req) {
  uint8_t *copia = (uint8_t *)ps_malloc(JPEG_MAX);
  if (!copia) return httpd_resp_send_500(req);
  size_t len = 0;
  xSemaphoreTake(mutexJpeg, portMAX_DELAY);
  len = lenJpeg;
  if (len) memcpy(copia, bufJpeg, len);
  xSemaphoreGive(mutexJpeg);
  esp_err_t r;
  if (!len) r = httpd_resp_send_404(req);
  else {
    httpd_resp_set_type(req, "image/jpeg");
    r = httpd_resp_send(req, (const char *)copia, len);
  }
  free(copia);
  return r;
}

#define LIMITE "zombilaserframe"
static esp_err_t manejarVideo(httpd_req_t *req) {
  uint8_t *copia = (uint8_t *)ps_malloc(JPEG_MAX);
  if (!copia) return httpd_resp_send_500(req);
  httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=" LIMITE);
  httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");

  uint32_t ultimaSec = 0, ultimoEnvio = 0;
  char cab[80];
  esp_err_t r = ESP_OK;
  while (r == ESP_OK) {
    if (secuenciaJpeg == ultimaSec && millis() - ultimoEnvio < 3000) {
      vTaskDelay(pdMS_TO_TICKS(15));
      continue;
    }
    size_t len = 0;
    xSemaphoreTake(mutexJpeg, portMAX_DELAY);
    len = lenJpeg;
    if (len) memcpy(copia, bufJpeg, len);
    ultimaSec = secuenciaJpeg;
    xSemaphoreGive(mutexJpeg);
    ultimoEnvio = millis();
    if (!len) { vTaskDelay(pdMS_TO_TICKS(100)); continue; }

    int n = snprintf(cab, sizeof(cab),
      "\r\n--" LIMITE "\r\nContent-Type: image/jpeg\r\nContent-Length: %u\r\n\r\n", (unsigned)len);
    r = httpd_resp_send_chunk(req, cab, n);
    if (r == ESP_OK) r = httpd_resp_send_chunk(req, (const char *)copia, len);
  }
  free(copia);
  return r;
}

void iniciarServidores() {
  // El core 1.0.6 solo tiene 10 conexiones de red en total. Cada servidor usa
  // 2 internas + las abiertas por el navegador; si se agotan, la conexion a la
  // IA falla al instante ("UNKNOWN ERROR CODE (0001)"). Se limitan y se cierran
  // las conexiones mas viejas cuando el navegador abre nuevas.
  // Total: pagina 2+3, video 2+1 = 8  ->  quedan 2 para la IA.
  httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
  cfg.stack_size = 8192;
  cfg.max_uri_handlers = 12;
  cfg.max_open_sockets = 3;
  cfg.lru_purge_enable = true;
  cfg.open_fn = abrirConexionFiltrada;   // descarta encabezados largos (ver FILTRO)

  httpd_uri_t rutas[] = {
    { "/",        HTTP_GET,  manejarPagina,   NULL },
    { "/estado",  HTTP_GET,  manejarEstado,   NULL },
    { "/control", HTTP_GET,  manejarControl,  NULL },
    { "/captura", HTTP_GET,  manejarCaptura,  NULL },
    { "/redes",   HTTP_GET,  manejarRedes,    NULL },
    { "/wifi",    HTTP_POST, manejarWifiPost, NULL },
    { "/olvidar", HTTP_POST, manejarOlvidar,  NULL },
    { "/ia",      HTTP_POST, manejarIaPost,   NULL },
    { "/log",     HTTP_GET,  manejarLog,      NULL },
  };
  if (httpd_start(&servidorWeb, &cfg) == ESP_OK) {
    for (size_t i = 0; i < sizeof(rutas) / sizeof(rutas[0]); i++)
      httpd_register_uri_handler(servidorWeb, &rutas[i]);
  }

  cfg.server_port += 1;          // 81: video en vivo
  cfg.ctrl_port += 1;
  cfg.max_open_sockets = 1;      // un solo visor de video a la vez
  httpd_uri_t uVideo = { "/stream", HTTP_GET, manejarVideo, NULL };
  if (httpd_start(&servidorVideo, &cfg) == ESP_OK) {
    httpd_register_uri_handler(servidorVideo, &uVideo);
  }
}

// =====================================================================
// SETUP / LOOP
// =====================================================================
void setup() {
  // 1) LO PRIMERO: laser y flash APAGADOS (el nivel se fija antes de ser salida)
  digitalWrite(PIN_LASER, LASER_NIVEL_OFF);
  pinMode(PIN_LASER, OUTPUT);
  digitalWrite(PIN_LASER, LASER_NIVEL_OFF);
  pinMode(PIN_FLASH, OUTPUT);
  digitalWrite(PIN_FLASH, LOW);
#if CORE_ESP32_NUEVO
  esp_register_shutdown_handler(apagarLaserAlReiniciar);
#endif
  ultimoLatidoLoop = millis();

  Serial.begin(115200);
  delay(200);
  mutexLog = xSemaphoreCreateMutex();
  if (psramFound()) {
    bufLog = (char *)ps_malloc(LOG_LINEAS * LOG_ANCHO);
    if (bufLog) memset(bufLog, 0, LOG_LINEAS * LOG_ANCHO);
  }
  Serial.println();
  Serial.println("=========================================");
  Serial.println(" ZOMBILASER AI - Cazador de zombies");
  Serial.println(" Detecta al zombie, protege a los demas.");
  Serial.println(" Autor: Programador Novato");
  Serial.println(LASER_ARMADO_POR_DEFECTO ? " Laser KY-008: armado por defecto (GPIO 13)" : " Laser KY-008: desarmado (GPIO 13)");
  Serial.println("=========================================");
  int motivoReinicio = (int)esp_reset_reason();
  registrarLog("[SISTEMA] ZombiLaser AI iniciado (motivo del reinicio: %d = %s). Laser KY-008 en GPIO 13 (activo en %s).",
               motivoReinicio, textoMotivoReinicio(motivoReinicio), LASER_ACTIVO_EN_BAJO ? "BAJO" : "ALTO");
  if (motivoReinicio != ESP_RST_POWERON && magiaPasoRtc == MAGIA_PASO && pasoRtc[0])
    registrarLog("[SISTEMA] Antes del reinicio estaba en: %s", pasoRtc);
  marcarPaso("Arranque");

  mutexEstado = xSemaphoreCreateMutex();
  mutexJpeg = xSemaphoreCreateMutex();

  // 2) Vigilante independiente del laser
  esp_timer_create_args_t args = {};
  args.callback = &vigilanteLaser;
  args.name = "vigilanteLaser";
  esp_timer_create(&args, &temporizadorVigilante);
  esp_timer_start_periodic(temporizadorVigilante, 200000);  // 200 ms

  // 3) Memoria
  bool memoriaOk = false;
  if (!psramFound()) {
    errorDeSistema("PSRAM no encontrada (activa PSRAM)");
  } else {
    bufJpeg = (uint8_t *)ps_malloc(JPEG_MAX);
#if USAR_EDGE_IMPULSE
    bufRgb = (uint8_t *)ps_malloc(CAM_ANCHO * CAM_ALTO * 3);
    memoriaOk = bufJpeg && bufRgb;
#else
    bufCuerpo = (char *)ps_malloc(CUERPO_MAX);
    bufResp = (char *)ps_malloc(RESP_MAX);
    memoriaOk = bufJpeg && bufCuerpo && bufResp;
#endif
    if (!memoriaOk) errorDeSistema("Sin memoria PSRAM");
  }

  // 4) Configuracion guardada + Wi-Fi (red propia + red de casa)
  cargarConfiguracion();
  WiFi.persistent(false);          // la red de casa la guarda este programa (NVS_NOMBRE)
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP(AP_SSID, AP_PASSWORD);
  WiFi.setSleep(false);
  registrarLog("[WIFI] Red propia %s lista -> http://%s/", AP_SSID, WiFi.softAPIP().toString().c_str());
  if (wifiSsid[0]) pedidoConectar = true;

#if USAR_EDGE_IMPULSE
  copiarTexto(estadoIA, "Edge Impulse listo", sizeof(estadoIA));
  registrarLog("[IA] Edge Impulse FOMO %dx%d", EI_CLASSIFIER_INPUT_WIDTH, EI_CLASSIFIER_INPUT_HEIGHT);
#else
  registrarLog("[IA] Proveedor %s, modelo %s, objetivo %s, clave %s (analisis apagado hasta activarlo)",
                nombreProveedor(proveedorIA), modeloIA, objetivoIA,
                claveApi[0] ? "configurada" : "FALTA");
#endif

  // 5) Camara, servidor y tarea de IA
  if (memoriaOk) {
    camaraLista = iniciarCamara();
    if (camaraLista) errorSistema = false;
  }
  if (LASER_ARMADO_POR_DEFECTO && camaraLista) armarLaser("por defecto al iniciar");
  ultimoIntentoCamara = millis();
  iniciarServidores();
  // Nucleo 1: la verificacion TLS (certificados ECC de Cloudflare/OpenRouter) puede
  // tardar segundos sin pausa y en el nucleo 0 disparaba el vigilante de tareas.
  if (memoriaOk) xTaskCreatePinnedToCore(tareaIA, "tareaIA", 16384, NULL, 1, NULL, 1);
}

void loop() {
  ultimoLatidoLoop = millis();
  manejarWifi();

  if (!bufJpeg || !mutexEstado) { escribirLaser(false); delay(500); return; }

  if (!camaraLista) {
    escribirLaser(false);
    if (millis() - ultimoIntentoCamara > 5000) {
      ultimoIntentoCamara = millis();
      esp_camera_deinit();
      camaraLista = iniciarCamara();
      if (camaraLista) errorSistema = false;
    }
    delay(50);
    return;
  }

  if (capturarCuadro()) {
    fallosSeguidos = 0;
    if (errorSistema) errorSistema = false;
  } else if (++fallosSeguidos >= 10) {
    errorDeSistema("La camara dejo de enviar imagenes");
    camaraLista = false;
    fallosSeguidos = 0;
  }

  xSemaphoreTake(mutexEstado, portMAX_DELAY);
  actualizarLaser();
  xSemaphoreGive(mutexEstado);

  delay(INTERVALO_CAPTURA_MS);
}
