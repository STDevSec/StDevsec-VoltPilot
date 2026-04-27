# VoltPilot — ESP8266 H-Bridge Motor Controller

Control inalámbrico de un motor DC mediante un puente H (L298N / L293D) usando un **Wemos D1 Mini** (ESP8266). **VoltPilot** incluye portal captivo para configuración WiFi y una interfaz web minimalista con control por slider en tiempo real.

---

## Características

- **Portal captivo** al primer arranque para configurar las credenciales WiFi
- **Opción sin internet** — usar el ESP como hotspot directo sin necesidad de red externa
- **Credenciales persistentes** en EEPROM — sobreviven reinicios
- **Interfaz web de control** con:
  - Slider -100 % → +100 % (reversa a adelante)
  - Indicador visual de velocidad y dirección
  - Badge de estado: Adelante / Reversa / Detenido
  - Botón de parada de emergencia
  - Botón para reconfigurar WiFi
- **Endpoint REST** `/motor?v=<valor>` para integración con otros sistemas
- Sin dependencias externas — todo usa el **ESP8266 Arduino Core**

---

## Hardware

### Componentes

| Componente | Descripción |
|---|---|
| Wemos D1 Mini | Microcontrolador ESP8266 |
| L298N / L293D | Puente H para control de motor |
| Motor DC | Cualquier motor compatible con el puente H |

### Conexiones

| Pin Wemos D1 Mini | GPIO | Pin Puente H | Función |
|---|---|---|---|
| D6 | GPIO12 | IN1 | Dirección 1 |
| D7 | GPIO13 | IN2 | Dirección 2 |
| D5 | GPIO14 | ENA | Velocidad (PWM) |
| 5V | — | VCC lógica | Alimentación lógica |
| GND | — | GND | Tierra común |

> El puente H necesita su propia fuente de alimentación para el motor (VM/VMOT). El GND debe ser común con el ESP.

---

## Software

### Requisitos

- [arduino-cli](https://arduino.github.io/arduino-cli/) o Arduino IDE 2.x
- Core **esp8266:esp8266** (instalado automáticamente con arduino-cli)

### Instalar con arduino-cli

```bash
# 1. Añadir el índice de ESP8266
arduino-cli config add board_manager.additional_urls \
  https://arduino.esp8266.com/stable/package_esp8266com_index.json

# 2. Actualizar índices e instalar el core
arduino-cli core update-index
arduino-cli core install esp8266:esp8266

# 3. Compilar
arduino-cli compile --fqbn esp8266:esp8266:d1_mini .

# 4. Subir (ajustar el puerto según corresponda)
arduino-cli upload --fqbn esp8266:esp8266:d1_mini --port /dev/ttyUSB0 .
```

### Instalar con Arduino IDE

1. **Archivo → Preferencias** → en *URLs adicionales de gestión de tarjetas* pegar:
   ```
   https://arduino.esp8266.com/stable/package_esp8266com_index.json
   ```
2. **Herramientas → Placa → Gestor de tarjetas** → buscar `esp8266` → instalar
3. **Herramientas → Placa → ESP8266 Boards → LOLIN(WEMOS) D1 mini**
4. Seleccionar el puerto correcto y subir

---

## Uso

### Primer arranque

```
[Boot] VoltPilot — ESP8266 Motor Controller
[EEPROM] Sin credenciales. Abriendo portal...
[AP] SSID: VoltPilot  IP: 192.168.4.1
```

1. Conectarse a la red WiFi **`VoltPilot`** (sin contraseña)
2. Abrir un navegador en `http://192.168.4.1`
3. Elegir una opción:

| Opción | Descripción |
|---|---|
| **Conectar** | Introduce SSID + contraseña de tu red. El ESP guarda las credenciales, se reinicia y se conecta. El hotspot se desactiva. |
| **Usar sin internet** | Salta la configuración WiFi. El ESP sigue en modo hotspot y abre directamente el panel de control en `http://192.168.4.1`. |

### Arranques posteriores (con WiFi configurado)

El ESP se conecta automáticamente a la red guardada y la IP se imprime por serial:

```
[WiFi] Conectado. IP: 192.168.1.XX
[STA] Control disponible en: http://192.168.1.XX
```

Abre esa URL desde cualquier dispositivo en la misma red.

---

## Interfaz web

### Panel de control

```
┌─────────────────────────────┐
│  ⚡ VoltPilot              │
│  ESP8266 H-Bridge         │
├─────────────────────────────┤
│  VELOCIDAD           75%    │
│                             │
│  ◄──────────●───────────►   │
│  ◄ 100%       0    100% ►   │
│                             │
│  ESTADO  ▶ Adelante         │
│                             │
│  [ ⏹  PARADA DE EMERGENCIA ]│
└─────────────────────────────┘
       ● Conectado al motor
      [Reconfigurar WiFi]
```

- Arrastrar el slider hacia la **derecha** → motor adelante (azul)
- Arrastrar hacia la **izquierda** → motor en reversa (rojo)
- Centrar en **0** → motor detenido
- Los comandos se envían con un debounce de 60 ms para no saturar el ESP

### Reconfigurar WiFi

El botón "Reconfigurar WiFi" borra las credenciales de EEPROM y reinicia el ESP en modo hotspot/portal.

---

## API REST

| Método | Endpoint | Descripción |
|---|---|---|
| `GET` | `/` | Página de control (HTML) |
| `GET` | `/motor?v=<-100..100>` | Establece velocidad y dirección. Devuelve el valor actual en texto. |
| `GET` | `/status` | Devuelve JSON con velocidad e IP actual |
| `GET` | `/skip` | (Solo modo AP) Salta WiFi e ir al panel de control |
| `GET` | `/reset` | Borra credenciales y reinicia en modo portal |

### Ejemplos

```bash
# Adelante al 50 %
curl http://192.168.1.XX/motor?v=50

# Reversa al 75 %
curl http://192.168.1.XX/motor?v=-75

# Parar
curl http://192.168.1.XX/motor?v=0

# Estado actual
curl http://192.168.1.XX/status
# → {"speed":50,"ip":"192.168.1.XX"}
```

---

## Configuración del código

Las constantes más relevantes están al inicio del archivo:

```cpp
// Pines H-Bridge
#define PIN_IN1  12   // D6
#define PIN_IN2  13   // D7
#define PIN_ENA  14   // D5 — PWM

// Hotspot
const char* AP_SSID = "VoltPilot";
const char* AP_PASS = "";   // "" = red abierta
```

Para cambiar el nombre/contraseña del hotspot o los pines, modificar estas líneas y volver a subir.

---

## Diagrama de flujo

```
Arranque
   │
   ├─► ¿Credenciales en EEPROM?
   │        │
   │        ├─ SÍ ──► Conectar WiFi ──► ¿Éxito?
   │        │                               │
   │        │                         SÍ ──┤──► Servidor de control (STA)
   │        │                               │
   │        └─ NO ◄──────────── NO ─────────┘
   │
   └──► Hotspot + Portal captivo (AP)
              │
              ├─► Opción "Conectar"
              │       └─► Guardar EEPROM → Reinicio → (vuelve al inicio)
              │
              └─► Opción "Usar sin internet"
                      └─► Panel de control sobre hotspot (AP activo)
```

---

## Licencia

MIT
