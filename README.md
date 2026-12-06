# ZOMBILASER AI

**Cazador de zombies con ESP32-CAM**
*Detecta al zombie, protege a los demás.*
Autor: **Programador Novato**

![Conexiones del láser KY-008 con módulo de relé y resistencia de 10 kΩ en GPIO 13](conexiones_laser_rele.png)

_Diagrama de conexiones. Versión para imprimir: [conexiones_laser_rele.html](conexiones_laser_rele.html) (tamaño carta horizontal)._

La ESP32-CAM crea su propia red Wi-Fi, **ZombiLaserAI**, y sirve una aplicación web en **http://192.168.4.1/**. Desde ahí se conecta al Wi-Fi de casa y envía las imágenes al **modelo de visión de DeepSeek en la nube**, que reconoce zombies y figuras protegidas. ZombiLaser AI sigue cada figura con un ID, lleva contadores y marca al zombie confirmado en la mira con un **láser KY-008**.

En la página, el campo **Objetivo a eliminar** (por defecto `zombie`) dice a qué se le dispara; todo lo demás queda **protegido**. Las **personas y animales reales siempre son protegidos**, aunque estén disfrazados de zombie: usa muñecos, figuras o las hojas de prueba impresas.

Como alternativa, puede usar un modelo **FOMO de Edge Impulse** que funciona dentro del chip, sin internet (`USAR_EDGE_IMPULSE 1`).

---

> **Cambio: el láser ahora va con módulo de relé en GPIO 13.** Con el relé en GPIO 12 la placa no arrancaba (GPIO 12 es pin de arranque y la entrada IN del relé lo mantiene en alto). Conexión: 5V→VCC y COM, GND→GND y KY-008 −, IO13→IN, NO→KY-008 S, y una resistencia de 10 kΩ entre IO13 y GND. En el `.ino`, `RELE_ACTIVO_EN_BAJO = true` para relés que se activan con señal baja; ponlo en `false` si el tuyo se activa con señal alta. Lo de GPIO 12 y transistor de abajo queda como referencia.

## 1. Hardware

| Componente | Uso |
|---|---|
| ESP32-CAM AI Thinker + cámara OV2640 | Visión e IA |
| Módulo láser KY-008 650 nm 5 mW (5 V) | Puntero que marca al zombie en la mira (relé en GPIO 13) |
| Transistor NPN 2N2222 (o BC337) | Conmuta los 5 V del láser; el GPIO de 3,3 V solo maneja la base |
| Resistencias de 1 kΩ y 10 kΩ | Base del transistor y pull-down de GPIO 12 |
| Cubierta opaca que contiene el haz | Obligatoria para usar el láser |
| Fuente externa de 5 V / 2 A | Alimentación |

## 2. Conexiones

```
+5V ─────────────────── KY-008 pin S
                        KY-008 pin −  ── colector 2N2222
GPIO 12 ──[1 kΩ]── base 2N2222        emisor 2N2222 ── GND
GPIO 12 ──[10 kΩ]── GND               (pull-down: OBLIGATORIA, ver nota)
KY-008 pin central: sin conectar (revisa tu módulo)

Fuente 5 V / 2 A:  +5V → pin 5V de la ESP32-CAM y del láser,  GND → GND (común)
```

- **GPIO 12 es un pin de arranque.** Si está en alto al encender, la placa no arranca. La pull-down de 10 kΩ lo evita y además mantiene el láser apagado durante el arranque. No la quites.
- El 2N2222 aguanta de sobra los 30–40 mA del láser. Comprueba con un multímetro qué pin de tu KY-008 va al diodo antes de conectarlo.
- **Sin interruptor físico**, la única forma de cortar el láser sin depender del software es **desconectar la alimentación**. Tenla a mano.
- No uses la ranura microSD en este proyecto.
- El LED flash blanco (GPIO 4) se mantiene apagado.

## 3. Módulo láser KY-008

### Cuándo dispara

La casilla **Armar láser** viene **marcada por defecto**: el láser se arma al iniciar (si la cámara está lista) y cada vez que activas el análisis IA. Para que arranque desarmado, pon `LASER_ARMADO_POR_DEFECTO = false` en el `.ino`. Aun armado, solo enciende si se cumple todo esto a la vez:

1. El láser está armado y el **análisis IA está activo** (viene apagado por defecto).
2. Hay un zombie **confirmado** con el torso dentro de la mira (centro de la imagen).
3. La IA confirma que en el centro hay un zombie y **no hay nada protegido** en la mira.
4. Hay un resultado de IA reciente y ningún error.

Cada zombie recibe **un solo pulso de 1 s**. Al armarlo no dispara al zombie que ya estuviera en la mira.

### Cuándo se apaga o se desarma

| Situación | Resultado |
|---|---|
| Encendido, reinicio o caída de tensión | Pull-down de 10 kΩ + `setup()` pone GPIO 12 en `LOW` antes que nada; no dispara hasta que actives la IA y haya un zombie confirmado |
| Reinicio por software (core 2.x) | `esp_register_shutdown_handler` apaga el pin antes de reiniciar |
| Error de cámara o memoria | Apagado y **desarmado** |
| Error de la IA o IA sin resultados en 8 s | Apagado |
| Pausar el análisis IA | Apagado y **desarmado** |
| 10 minutos armado | Se **desarma** solo |
| Programa trabado o pulso demasiado largo | El vigilante (cada 200 ms) lo apaga |

**Probar láser 0,5 s** (solo con el láser armado) sirve para alinear: el punto debe caer en el centro de la mira de la cámara. Ajusta el montaje hasta que coincidan.

### Requisitos que deben cumplirse siempre

1. **Revisa tu módulo concreto.** El patillaje del KY-008 cambia según el fabricante. Comprueba con un multímetro qué pin va al diodo y cuánta corriente consume.
2. **No lo conectes directamente a la ESP32-CAM:** siempre a través del transistor.
3. **Cubierta opaca que contenga todo el haz**, sin salidas posibles hacia los ojos de personas o animales.
4. **El láser nunca se apunta a personas ni animales reales, y nunca a los ojos.** En ZombiLaser AI solo marca figuras de zombie.

Si alguno de estos puntos deja de cumplirse, deja el láser desarmado o desconéctalo.

## 4. Configuración de Arduino IDE

- Placa: **AI Thinker ESP32-CAM**. La memoria PSRAM y la partición grande ya vienen activadas en esta placa.
- **Modo DeepSeek (el predeterminado):** compila con el core **esp32 1.0.6**, que es el que tienes instalado, y también con 2.x. No necesita librerías extra.
- **Modo Edge Impulse:** necesita el core 2.x y la librería `.zip` del modelo (ver la sección 8).
- Monitor serie a 115200 baudios.

## 5. Primer uso: conectar a internet

1. Alimenta la placa y conecta el celular o la PC a la red Wi-Fi **`ZombiLaserAI`** (contraseña `12345678`; cámbiala en `AP_PASSWORD`).
2. Abre **http://192.168.4.1/** en el navegador.
3. En **Conexión Wi-Fi** pulsa **Buscar redes**. Aparecen todas las redes cercanas, con la intensidad de la señal y un candado si tienen contraseña.
4. Toca la red de tu casa, escribe la contraseña y pulsa **Conectar**.
   - Al conectarse, la red ZombiLaserAI pasa al mismo canal que tu router, y el celular puede desconectarse un momento. Si ocurre, vuelve a conectarte a ZombiLaserAI.
   - La red queda guardada: al reiniciar la placa, se conecta sola.
   - Desde la red de casa también puedes entrar en la IP que muestra la página o en **http://zombilaser.local/**.
5. Con **Olvidar red** borras la red guardada.

## 6. Configurar DeepSeek

1. Consigue una clave API en uno de estos dos sitios. Cada imagen analizada se cobra.
   - **DeepSeek directo:** **platform.deepseek.com**, en la sección *API keys*. Hay que recargar saldo. La clave empieza con `sk-`. Modelo: `deepseek-flash`.
   - **OpenRouter:** **openrouter.ai**, en *Keys*. La clave empieza con `sk-or-`. Modelo: `deepseek/deepseek-v4.1-flash` u otro con visión, por ejemplo uno gratuito terminado en `:free`.
   - El **Proveedor** se elige solo al pegar la clave. Si el modelo no corresponde al proveedor, se usa el predeterminado de ese proveedor.
2. En la página, en **Inteligencia artificial**:
   - **Objetivo a eliminar:** escribe a qué se le dispara (por defecto `zombie`). La IA llama *objetivo* a eso y *protegido* a cualquier otra cosa. Las personas y animales reales siempre son *protegido*.
   - **Modelo:** `deepseek-flash` es el modelo de DeepSeek con visión, según guías no oficiales. Si DeepSeek cambia el nombre, escribe aquí el nuevo; no hace falta recompilar.
   - **Clave API:** pégala y pulsa **Guardar**.
     - Queda guardada en la placa y la página nunca vuelve a mostrarla.
     - Ten en cuenta que cualquiera con acceso físico a la placa podría extraerla. Usa una clave dedicada a este proyecto.
3. Con la casilla **Análisis IA activo** pausas las consultas, y con ellas el gasto.

**Cómo funciona:**
- Cada 1,5 s como mínimo (`INTERVALO_IA_MS`), la ESP32 envía la foto de 320×240 por HTTPS a `api.deepseek.com`. La conexión verifica el certificado del servidor.
- DeepSeek responde con un JSON de figuras: tipo (objetivo o protegido), centro del torso, tamaño y confianza.
- El video en vivo sigue fluido mientras se espera la respuesta, porque el análisis va en una tarea aparte.
- Una figura se confirma, se cuenta (y puede recibir el disparo) cuando aparece en **2 respuestas seguidas**. Así se evitan falsos positivos.

**Limitaciones:**
- La IA tarda entre 1 y 3 s por imagen.
- Las posiciones que da DeepSeek son aproximadas.
- Sin internet no hay análisis, y el láser se queda apagado.

## 7. Pantalla

- **Video en vivo:** círculos **rojos** para los zombies y **verdes** para lo protegido, cada uno con su ID y su confianza. Los círculos tenues son figuras aún no confirmadas.
- **Contadores:** zombies y protegidos en vista, totales de figuras únicas, zombies alcanzados en la mira, disparos del láser y número de análisis.
- **Controles:** confianza mínima, tolerancia de la mira, *Solo detectar en el centro* y *Reiniciar contadores*.
- **Seguridad:** estado del láser (**DESARMADO** / **ARMADO** / **DISPARANDO**), casilla *Armar láser*, botón *Probar láser* y número de disparos.

### Ajustes (en `ESP32CAM_MATA_ZOMBI.ino`)

| Constante | Significado |
|---|---|
| `USAR_EDGE_IMPULSE` | `0` usa DeepSeek en la nube; `1` usa Edge Impulse dentro del chip |
| `AP_SSID` / `AP_PASSWORD` | Nombre y contraseña de la red propia |
| `INTERVALO_IA_MS` | Pausa mínima entre consultas a DeepSeek; más alta significa menos gasto |
| `OBJETIVO_DEFECTO`, `MODELO_DEEPSEEK_DEFECTO` | Valores iniciales; luego se cambian desde la web |
| `FRAMES_CONFIRMAR` | Respuestas seguidas necesarias para confirmar y contar una figura |
| `FRAMES_PERDIDA` | Respuestas sin ver una figura antes de olvidarla |
| `DIST_MAX_SEGUIMIENTO` | Distancia máxima (en píxeles, imagen de 320×240) para considerar que es la misma figura |

## 8. Opcional: Edge Impulse (IA sin internet)

1. Crea un proyecto llamado **`ZombiLaserAI`** en studio.edgeimpulse.com (así la librería se llama `ZombiLaserAI_inferencing.h`).
2. Etiqueta tus fotos con recuadros `objetivo` (zombies) y `protegido` (todo lo demás).
3. Arma el impulse: Image de 96×96, seguido de **Object Detection → FOMO**.
4. **Deployment → Arduino library**, con optimización **Quantized (int8)**. Instala el `.zip` en Arduino IDE.
5. Cambia el core a **2.x** y pon `#define USAR_EDGE_IMPULSE 1`.

> ⚠️ El core 1.0.6 lo necesita el proyecto *ESP32_CASILLERO_FACIAL*. Arduino IDE solo admite una versión a la vez.

## 9. Rutas web

| Ruta | Función |
|---|---|
| `/` | Aplicación web |
| `/estado` | JSON con detecciones, contadores, Wi-Fi e IA |
| `/redes` (`?nuevo=1`) | Busca y lista las redes Wi-Fi |
| `/wifi` (POST `ssid`, `pass`) | Guarda la red de casa y se conecta |
| `/olvidar` (POST) | Borra la red guardada |
| `/ia` (POST `clave`, `modelo`, `objetivo`, `borrar`) | Configura DeepSeek |
| `/control?var=umbral\|reiniciar\|iaactiva\|tol\|solocentro&val=…` | Controles de la mira y la IA |
| `/control?var=laser&val=1\|0`, `/control?var=probarlaser&val=1` | Armar / desarmar el láser y pulso de alineación |
| `/captura` | Última imagen JPEG |
| `:81/stream` | Video MJPEG |

## 10. Hojas de prueba

En [`imagenes_prueba/hojas_prueba_zombies.html`](imagenes_prueba/hojas_prueba_zombies.html) hay 8 dibujos para imprimir (zombies, personas, un perro y un robot de juguete) con la respuesta esperada de cada uno. Los PNG de la carpeta principal son esos mismos dibujos sin texto:

| Imagen | Qué prueba |
|---|---|
| `prueba1_calle_con_zombies.png` | 4 zombies y 3 personas mezclados |
| `prueba2_solo_personas.png` | Control: ningún zombie, el láser no debe encender |
| `prueba3_solo_zombies.png` | 5 zombies |
| `prueba4_persona_grande_con_zombies.png` | Persona grande al centro con zombies pegados |
| `prueba5_zombie_en_centro.png` | Zombie en el centro: **debe disparar** |
| `prueba6_persona_en_centro.png` | Persona en el centro: **no debe disparar** |
| `prueba7_zombie_fuera_del_centro.png` | Zombie desplazado: depende de la tolerancia de la mira |
| `prueba8_fila_protegida_con_zombies.png` / `.pdf` | Fila protegida en el centro con zombies arriba y abajo |

Para regenerar un PNG abre el HTML con `#imagen-N` al final de la dirección (por ejemplo `hojas_prueba_zombies.html#imagen-5`).
