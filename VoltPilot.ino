/*
 * VoltPilot — ESP8266 H-Bridge Motor Controller
 * ─────────────────────────────────────────────────────────────
 * Flujo:
 *  1. Si no hay credenciales WiFi guardadas → abre hotspot + portal
 *     captivo para configurarlas.
 *  2. Al guardar, el ESP se reinicia y se conecta a la red.
 *  3. El hotspot se desactiva y arranca la página de control de motor.
 *
 * Conexiones H-Bridge (L298N / L293D):
 *   IN1 → D6  (GPIO12)
 *   IN2 → D7  (GPIO13)
 *   ENA → D5  (GPIO14) — PWM de velocidad
 *
 * Librerías requeridas (incluidas en el core ESP8266):
 *   ESP8266WiFi, ESP8266WebServer, DNSServer, EEPROM
 */

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <DNSServer.h>
#include <EEPROM.h>

// ═══════════════════════════════════════════════════════════════
//  CONFIGURACIÓN DE PINES
// ═══════════════════════════════════════════════════════════════
#define PIN_IN1  12   // D6 — dirección 1
#define PIN_IN2  13   // D7 — dirección 2
#define PIN_ENA  14   // D5 — velocidad (PWM)

// ═══════════════════════════════════════════════════════════════
//  CONFIGURACIÓN DEL HOTSPOT
// ═══════════════════════════════════════════════════════════════
const char* AP_SSID = "VoltPilot";
const char* AP_PASS = "";          // Vacío = red abierta

// ═══════════════════════════════════════════════════════════════
//  EEPROM  (SSID 32 B | PASS 64 B | FLAG 1 B)
// ═══════════════════════════════════════════════════════════════
#define EEPROM_SIZE   128
#define ADDR_SSID     0
#define ADDR_PASS     32
#define ADDR_FLAG     96
#define FLAG_SET      0xAA

// ═══════════════════════════════════════════════════════════════
//  GLOBALES
// ═══════════════════════════════════════════════════════════════
ESP8266WebServer server(80);
DNSServer        dns;

bool apActive      = false;
bool skipWifi      = false;
bool pendingReboot = false;
unsigned long rebootAt = 0;
int  currentSpeed  = 0;   // -100 … 100

// ═══════════════════════════════════════════════════════════════
//  MOTOR
// ═══════════════════════════════════════════════════════════════
void motorSet(int v) {
  v = constrain(v, -100, 100);
  currentSpeed = v;
  int pwm = map(abs(v), 0, 100, 0, 1023);
  if (v > 0) {
    digitalWrite(PIN_IN1, HIGH);
    digitalWrite(PIN_IN2, LOW);
  } else if (v < 0) {
    digitalWrite(PIN_IN1, LOW);
    digitalWrite(PIN_IN2, HIGH);
  } else {
    digitalWrite(PIN_IN1, LOW);
    digitalWrite(PIN_IN2, LOW);
  }
  analogWrite(PIN_ENA, pwm);
}

// ═══════════════════════════════════════════════════════════════
//  EEPROM HELPERS
// ═══════════════════════════════════════════════════════════════
String eepromRead(int addr, int len) {
  String s = "";
  for (int i = 0; i < len; i++) {
    char c = (char)EEPROM.read(addr + i);
    if (c == '\0') break;
    s += c;
  }
  return s;
}

void eepromWrite(int addr, const String& s, int maxLen) {
  int n = min((int)s.length(), maxLen - 1);
  for (int i = 0; i < maxLen; i++)
    EEPROM.write(addr + i, i < n ? (uint8_t)s[i] : 0);
}

bool credsSaved()  { return EEPROM.read(ADDR_FLAG) == FLAG_SET; }

void saveCreds(const String& ssid, const String& pass) {
  eepromWrite(ADDR_SSID, ssid, 32);
  eepromWrite(ADDR_PASS, pass, 64);
  EEPROM.write(ADDR_FLAG, FLAG_SET);
  EEPROM.commit();
}

void clearCreds() {
  EEPROM.write(ADDR_FLAG, 0x00);
  EEPROM.commit();
}

// ═══════════════════════════════════════════════════════════════
//  PÁGINA — PORTAL DE CONFIGURACIÓN WiFi
// ═══════════════════════════════════════════════════════════════
static const char PAGE_CONFIG[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VoltPilot — WiFi</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:'Segoe UI',system-ui,sans-serif;background:#0d0d0d;color:#ddd;
  display:flex;align-items:center;justify-content:center;min-height:100vh;padding:16px}
.card{background:#181818;border:1px solid #2c2c2c;border-radius:18px;
  padding:40px 36px;width:100%;max-width:360px;box-shadow:0 12px 40px rgba(0,0,0,.5)}
h1{font-size:1.35rem;color:#fff;margin-bottom:6px}
.sub{font-size:.82rem;color:#666;margin-bottom:30px;line-height:1.6}
label{display:block;font-size:.72rem;color:#777;margin-bottom:5px;
  text-transform:uppercase;letter-spacing:.4px}
input{width:100%;background:#111;border:1px solid #2c2c2c;border-radius:10px;
  padding:11px 14px;color:#fff;font-size:.95rem;margin-bottom:16px;
  outline:none;transition:border-color .2s}
input:focus{border-color:#4a8eff}
.btn{width:100%;background:#4a8eff;color:#fff;border:none;border-radius:10px;
  padding:13px;font-size:.95rem;font-weight:600;cursor:pointer;transition:background .2s}
.btn:hover{background:#3a7eef}
.btn:disabled{background:#1e2d4a;color:#445;cursor:not-allowed}
#msg{margin-top:14px;font-size:.82rem;color:#4a8eff;text-align:center;min-height:1.2em}
.err{color:#ff4466!important}
.divider{display:flex;align-items:center;gap:10px;margin:20px 0 16px;
  color:#2a2a2a;font-size:.7rem;text-transform:uppercase;letter-spacing:.5px}
.divider::before,.divider::after{content:'';flex:1;height:1px;background:#222}
.skip-btn{width:100%;background:transparent;border:1px solid #2c2c2c;border-radius:10px;
  padding:13px;color:#666;font-size:.9rem;font-weight:600;cursor:pointer;
  transition:background .2s,border-color .2s,color .2s}
.skip-btn:hover{background:#1a1a1a;border-color:#3a3a3a;color:#aaa}
</style>
</head>
<body>
<div class="card">
  <h1>&#x1F4F6; VoltPilot — WiFi</h1>
  <p class="sub">El ESP se conectará a tu red y este portal se cerrará automáticamente.</p>
  <form id="f">
    <label>Red WiFi (SSID)</label>
    <input type="text" id="ssid" placeholder="MiRedWiFi" autocomplete="off" required>
    <label>Contraseña</label>
    <input type="password" id="pass" placeholder="&#x2022;&#x2022;&#x2022;&#x2022;&#x2022;&#x2022;&#x2022;&#x2022;">
    <button class="btn" id="btn" type="submit">Conectar</button>
  </form>
  <p id="msg"></p>
  <div class="divider"><span>o</span></div>
  <button class="skip-btn" onclick="goSkip()">&#x1F4F4;&nbsp; Usar sin internet</button>
</div>
<script>
const f=document.getElementById('f'),btn=document.getElementById('btn'),msg=document.getElementById('msg');
function goSkip(){window.location.href='/skip';}
f.addEventListener('submit',async e=>{
  e.preventDefault();
  btn.disabled=true; btn.textContent='Guardando\u2026';
  msg.className=''; msg.textContent='';
  try {
    const r=await fetch('/save',{
      method:'POST',
      headers:{'Content-Type':'application/x-www-form-urlencoded'},
      body:'ssid='+encodeURIComponent(document.getElementById('ssid').value)+
           '&pass='+encodeURIComponent(document.getElementById('pass').value)
    });
    if(r.ok){
      msg.textContent='\u2713 Guardado. El ESP se est\u00e1 reiniciando\u2026';
      btn.textContent='Reiniciando\u2026';
    } else {
      throw new Error(await r.text());
    }
  } catch(ex){
    msg.className='err'; msg.textContent='Error: '+ex.message;
    btn.disabled=false; btn.textContent='Conectar';
  }
});
</script>
</body>
</html>)html";

// ═══════════════════════════════════════════════════════════════
//  PÁGINA — CONTROL DE MOTOR
// ═══════════════════════════════════════════════════════════════
static const char PAGE_MOTOR[] PROGMEM = R"html(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>VoltPilot — Control</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:'Segoe UI',system-ui,sans-serif;background:#0d0d0d;color:#ddd;
  display:flex;flex-direction:column;align-items:center;justify-content:center;
  min-height:100vh;gap:20px;padding:20px}
header{text-align:center}
header h1{font-size:1.5rem;color:#fff;font-weight:700;letter-spacing:-.5px}
header p{font-size:.78rem;color:#444;margin-top:4px}
.card{background:#181818;border:1px solid #2c2c2c;border-radius:18px;
  padding:32px;width:100%;max-width:400px;box-shadow:0 12px 40px rgba(0,0,0,.5)}
.row{display:flex;justify-content:space-between;align-items:baseline;margin-bottom:22px}
.lbl{font-size:.7rem;color:#555;text-transform:uppercase;letter-spacing:.5px}
#speedVal{font-size:2.6rem;font-weight:800;color:#4a8eff;line-height:1}
#speedVal small{font-size:1.1rem}

/* ── Slider ── */
.slider-box{padding:4px 0 10px}
input[type=range]{
  -webkit-appearance:none;width:100%;height:6px;border-radius:3px;
  background:#2a2a2a;outline:none;cursor:pointer}
input[type=range]::-webkit-slider-thumb{
  -webkit-appearance:none;width:26px;height:26px;border-radius:50%;
  background:#fff;border:3px solid #4a8eff;
  box-shadow:0 2px 10px rgba(74,142,255,.4);
  cursor:pointer;transition:transform .12s}
input[type=range]:active::-webkit-slider-thumb{transform:scale(1.2)}
.ticks{display:flex;justify-content:space-between;
  font-size:.62rem;color:#3a3a3a;margin-top:4px}

/* ── Direction badge ── */
.dir-row{display:flex;align-items:center;gap:10px;margin-top:2px}
.badge{padding:5px 16px;border-radius:20px;font-size:.78rem;font-weight:600;
  transition:all .2s;background:#222;color:#444;border:1px solid #2c2c2c}
.badge.fwd{background:#0d2d0d;color:#4caf50;border-color:#1b4a1b}
.badge.rev{background:#2d0d0d;color:#f44336;border-color:#4a1b1b}
.badge.stp{background:#262616;color:#f0a500;border-color:#3a3010}

/* ── Stop button ── */
.stop-btn{width:100%;margin-top:26px;padding:13px;
  background:transparent;border:1px solid #3a1a1a;border-radius:10px;
  color:#f44336;font-size:.9rem;font-weight:600;cursor:pointer;
  transition:background .2s,border-color .2s;letter-spacing:.3px}
.stop-btn:hover{background:#1c0808;border-color:#5a2a2a}
.stop-btn:active{background:#2a0c0c}

/* ── Footer ── */
footer{display:flex;flex-direction:column;align-items:center;gap:8px}
.status-row{display:flex;align-items:center;gap:7px;
  font-size:.75rem;color:#3a3a3a}
.dot{width:7px;height:7px;border-radius:50%;background:#4caf50;
  animation:pulse 2s ease-in-out infinite;flex-shrink:0}
@keyframes pulse{0%,100%{opacity:1}50%{opacity:.25}}
.reset-btn{background:none;border:none;color:#2e2e2e;font-size:.72rem;
  cursor:pointer;text-decoration:underline;transition:color .2s}
.reset-btn:hover{color:#666}
</style>
</head>
<body>

<header>
  <h1>&#x26A1; VoltPilot</h1>
  <p>ESP8266 H-Bridge Motor Controller</p>
</header>

<div class="card">
  <div class="row">
    <span class="lbl">Velocidad</span>
    <span id="speedVal">0<small>%</small></span>
  </div>

  <div class="slider-box">
    <input type="range" id="slider" min="-100" max="100" value="0" step="1">
    <div class="ticks">
      <span>&#x25C4; 100%</span>
      <span>0</span>
      <span>100% &#x25BA;</span>
    </div>
  </div>

  <div class="dir-row">
    <span class="lbl">Estado</span>
    <span class="badge stp" id="badge">&#x23F8; Detenido</span>
  </div>

  <button class="stop-btn" id="stopBtn">&#x23F9;&nbsp; PARADA DE EMERGENCIA</button>
</div>

<footer>
  <div class="status-row">
    <span class="dot"></span>
    <span>Conectado al motor</span>
  </div>
  <button class="reset-btn" onclick="resetWifi()">Reconfigurar WiFi</button>
</footer>

<script>
const slider   = document.getElementById('slider');
const speedVal = document.getElementById('speedVal');
const badge    = document.getElementById('badge');
const stopBtn  = document.getElementById('stopBtn');
let tmr = null;

function updateTrack(v) {
  const pct = (v + 100) / 2;   // -100->0%, 0->50%, 100->100%
  const mid = 50;
  let bg;
  if (v === 0) {
    bg = '#2a2a2a';
  } else if (v > 0) {
    bg = `linear-gradient(to right,#2a2a2a 0%,#2a2a2a ${mid}%,#1a3a6a ${mid}%,#4a8eff ${pct}%,#2a2a2a ${pct}%,#2a2a2a 100%)`;
  } else {
    bg = `linear-gradient(to right,#2a2a2a 0%,#2a2a2a ${pct}%,#ff2244 ${pct}%,#6a1a2a ${mid}%,#2a2a2a ${mid}%,#2a2a2a 100%)`;
  }
  slider.style.background = bg;
}

function updateUI(v) {
  speedVal.innerHTML = Math.abs(v) + '<small>%</small>';
  updateTrack(v);
  if (v > 0) {
    badge.textContent = '\u25B6 Adelante';
    badge.className = 'badge fwd';
  } else if (v < 0) {
    badge.textContent = '\u25C4 Reversa';
    badge.className = 'badge rev';
  } else {
    badge.textContent = '\u23F8 Detenido';
    badge.className = 'badge stp';
  }
}

function sendMotor(v) {
  fetch('/motor?v=' + v).catch(() => {});
}

slider.addEventListener('input', () => {
  const v = +slider.value;
  updateUI(v);
  clearTimeout(tmr);
  tmr = setTimeout(() => sendMotor(v), 60);
});

slider.addEventListener('change', () => sendMotor(+slider.value));

stopBtn.addEventListener('click', () => {
  slider.value = 0;
  updateUI(0);
  sendMotor(0);
});

function resetWifi() {
  if (confirm('\u00BFResetear la configuraci\u00F3n WiFi?\nEl ESP se reiniciar\u00E1 en modo hotspot.')) {
    fetch('/reset').then(() => alert('Reiniciando\u2026'));
  }
}

updateUI(0);
</script>
</body>
</html>)html";

// ═══════════════════════════════════════════════════════════════
//  MODO AP — PORTAL CAUTIVO DE CONFIGURACIÓN
// ═══════════════════════════════════════════════════════════════
void startConfigPortal() {
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, strlen(AP_PASS) ? AP_PASS : nullptr);
  apActive = true;

  // Todo el DNS apunta al ESP para el portal cautivo
  dns.start(53, "*", WiFi.softAPIP());

  // Raíz: portal de configuración o control de motor según modo
  server.on("/", HTTP_GET, []() {
    if (skipWifi)
      server.send_P(200, "text/html; charset=UTF-8", PAGE_MOTOR);
    else
      server.send_P(200, "text/html; charset=UTF-8", PAGE_CONFIG);
  });

  // Guardar credenciales WiFi y reiniciar
  server.on("/save", HTTP_POST, []() {
    String ssid = server.arg("ssid");
    String pass = server.arg("pass");
    ssid.trim();
    if (ssid.isEmpty()) {
      server.send(400, "text/plain", "SSID no puede estar vacio");
      return;
    }
    saveCreds(ssid, pass);
    server.send(200, "text/plain", "OK");
    pendingReboot = true;
    rebootAt = millis() + 1500;
  });

  // Saltar configuración WiFi → ir directo al control de motor
  server.on("/skip", HTTP_GET, []() {
    skipWifi = true;
    server.sendHeader("Location", "/", true);
    server.send(302, "text/plain", "");
    Serial.println("[AP] Modo sin internet activado.");
  });

  // Control de motor (disponible también en modo AP/skip)
  server.on("/motor", HTTP_GET, []() {
    if (!server.hasArg("v")) {
      server.send(400, "text/plain", "Falta parametro v");
      return;
    }
    motorSet(server.arg("v").toInt());
    server.send(200, "text/plain", String(currentSpeed));
  });

  server.on("/status", HTTP_GET, []() {
    String json = "{\"speed\":" + String(currentSpeed) +
                  ",\"ip\":\"" + WiFi.softAPIP().toString() + "\"}";
    server.send(200, "application/json", json);
  });

  // Volver al portal de configuración (desde la página de motor en modo AP)
  server.on("/reset", HTTP_GET, []() {
    skipWifi = false;
    clearCreds();
    motorSet(0);
    server.send(200, "text/plain", "Volviendo al portal...");
    pendingReboot = true;
    rebootAt = millis() + 1000;
  });

  // Redirige cualquier otra URL al portal (comportamiento captivo),
  // excepto cuando ya estamos en modo motor
  server.onNotFound([]() {
    if (skipWifi) {
      server.sendHeader("Location", "/", true);
    } else {
      server.sendHeader("Location", "http://" + WiFi.softAPIP().toString(), true);
    }
    server.send(302, "text/plain", "");
  });

  server.begin();
  Serial.printf("[AP] SSID: %s  IP: %s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

// ═══════════════════════════════════════════════════════════════
//  MODO STA — SERVIDOR DE CONTROL DE MOTOR
// ═══════════════════════════════════════════════════════════════
void startMotorServer() {
  server.on("/", HTTP_GET, []() {
    server.send_P(200, "text/html; charset=UTF-8", PAGE_MOTOR);
  });

  server.on("/motor", HTTP_GET, []() {
    if (!server.hasArg("v")) {
      server.send(400, "text/plain", "Falta parametro v");
      return;
    }
    motorSet(server.arg("v").toInt());
    server.send(200, "text/plain", String(currentSpeed));
  });

  server.on("/status", HTTP_GET, []() {
    String json = "{\"speed\":" + String(currentSpeed) +
                  ",\"ip\":\"" + WiFi.localIP().toString() + "\"}";
    server.send(200, "application/json", json);
  });

  server.on("/reset", HTTP_GET, []() {
    server.send(200, "text/plain", "Reseteando...");
    clearCreds();
    motorSet(0);
    pendingReboot = true;
    rebootAt = millis() + 1000;
  });

  server.begin();
  Serial.println("[STA] Control disponible en: http://" + WiFi.localIP().toString());
}

// ═══════════════════════════════════════════════════════════════
//  CONEXIÓN WiFi (modo station)
// ═══════════════════════════════════════════════════════════════
bool wifiConnect(const String& ssid, const String& pass) {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.c_str());
  Serial.printf("[WiFi] Conectando a \"%s\"", ssid.c_str());
  for (int i = 0; i < 24; i++) {   // ~12 segundos máximo
    if (WiFi.status() == WL_CONNECTED) {
      Serial.printf("\n[WiFi] Conectado. IP: %s\n", WiFi.localIP().toString().c_str());
      return true;
    }
    delay(500);
    Serial.print(".");
  }
  Serial.println("\n[WiFi] Fallo de conexion.");
  return false;
}

// ═══════════════════════════════════════════════════════════════
//  SETUP & LOOP
// ═══════════════════════════════════════════════════════════════
void setup() {
  Serial.begin(115200);
  Serial.println("\n\n[Boot] VoltPilot — ESP8266 Motor Controller");

  EEPROM.begin(EEPROM_SIZE);

  pinMode(PIN_IN1, OUTPUT);
  pinMode(PIN_IN2, OUTPUT);
  pinMode(PIN_ENA, OUTPUT);
  motorSet(0);

  if (credsSaved()) {
    String ssid = eepromRead(ADDR_SSID, 32);
    String pass = eepromRead(ADDR_PASS, 64);
    Serial.printf("[EEPROM] SSID guardado: \"%s\"\n", ssid.c_str());
    if (wifiConnect(ssid, pass)) {
      startMotorServer();
      return;
    }
    Serial.println("[WiFi] No se pudo conectar. Abriendo portal...");
  } else {
    Serial.println("[EEPROM] Sin credenciales. Abriendo portal...");
  }

  startConfigPortal();
}

void loop() {
  if (apActive) dns.processNextRequest();
  server.handleClient();

  if (pendingReboot && millis() >= rebootAt) {
    motorSet(0);
    ESP.restart();
  }
}
