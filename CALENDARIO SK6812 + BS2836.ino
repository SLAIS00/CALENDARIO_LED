/*
 * ╔══════════════════════════════════════════════════════════════════╗
 * ║       CALENDARIO LED v5.0 — ESP32C + SK6812 + WS2812B          ║
 * ║                                                                  ║
 * ║  NOVITA' v5.0:                                                   ║
 * ║  - Modalita' notte: fascia oraria + luminosita' configurabili    ║
 * ║  - Colori distinti: giorno settimana / numero giorno / mese      ║
 * ║  - Colore separato per SAB e DOM (weekend)                       ║
 * ║  - Effetti: Fisso / Breathing / Pulse                            ║
 * ║  - Ora legale europea automatica (POSIX TZ string)               ║
 * ║  - OTA firmware update via WiFi                                  ║
 * ║  - Color picker RGBW nella pagina web                            ║
 * ║  - Promemoria su date speciali (max 5)                           ║
 * ║                                                                  ║
 * ║  LAYOUT STRISCIA SERPENTE (50 LED totali):                        ║
 * ║                                                                  ║
 * ║  Riga 0 → LTR │ [0]  [1]  [2]  [3]  [4]  [5]  [6]             ║
 * ║                  LUN  MAR  MER  GIO  VEN  SAB  DOM  →→→↓        ║
 * ║  Riga 1 ← RTL │ [14] [13] [12] [11] [10] [9]  [8]  [7]        ║
 * ║                   1    2    3    4    5    6    7    8  ↓↙       ║
 * ║  Riga 2 → LTR │ [15] [16] [17] [18] [19] [20] [21] [22]       ║
 * ║                   9   10   11   12   13   14   15   16  →→↓     ║
 * ║  Riga 3 ← RTL │ [30] [29] [28] [27] [26] [25] [24] [23]       ║
 * ║                  17   18   19   20   21   22   23   24  ↓↙      ║
 * ║  Riga 4 → LTR │ [31] [32] [33] [34] [35] [36] [37]            ║
 * ║                  25   26   27   28   29   30   31   →→→↓        ║
 * ║  Riga 5 ← RTL │ [43] [42] [41] [40] [39] [38]                  ║
 * ║                  GEN  FEB  MAR  APR  MAG  GIU        ↓↙         ║
 * ║  Riga 6 → LTR │ [44] [45] [46] [47] [48] [49]                  ║
 * ║                  LUG  AGO  SET  OTT  NOV  DIC                   ║
 * ║                                                                  ║
 * ║  LIBRERIE richieste (Arduino Library Manager):                   ║
 * ║  - Adafruit NeoPixel                                             ║
 * ║  - fauxmoESP  → https://github.com/vintlabs/fauxmoESP           ║
 * ║  - ArduinoOTA (inclusa nell'ESP32 board package)                 ║
 * ║                                                                  ║
 * ║  OTA: usa Arduino IDE → Sketch → Upload via OTA                  ║
 * ║       hostname: calendario-led   password: ota1234               ║
 * ╚══════════════════════════════════════════════════════════════════╝
 */

#include <Adafruit_NeoPixel.h>
#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <Preferences.h>
#include <ArduinoOTA.h>
#include <time.h>
#include <math.h>
#include "fauxmoESP.h"

// ================================================================
//  CONFIGURAZIONE HARDWARE
// ================================================================
#define LED_PIN          5       // GPIO dati SK6812  (LED logici  0-43)
#define LED_PIN2         6       // GPIO dati WS2812B (LED logici 44-49, riga LUG-DIC)
#define NUM_LEDS_SK      44      // LED fisici sulla striscia SK6812
#define NUM_LEDS_WS      6       // LED fisici sulla striscia WS2812B
#define NUM_LEDS         50      // Totale LED logici (SK + WS)
#define AP_SSID          "Calendario-LED"
#define AP_PASS          "12345678"
#define OTA_HOSTNAME     "calendario-led"
#define OTA_PASSWORD     "ota1234"
#define MAX_REMINDERS    5

// ================================================================
//  IP STATICO — MODIFICA QUESTI VALORI PER LA TUA RETE
// ================================================================
#define STATIC_IP      "192.168.1.100"   // IP fisso del calendario ← CAMBIA
#define STATIC_GW      "192.168.1.1"     // IP del tuo router       ← CAMBIA
#define STATIC_SUBNET  "255.255.255.0"   // Subnet mask (di solito invariata)

// ================================================================
//  STRUTTURA COLORE RGBW  (deve stare prima di tutto il resto)
// ================================================================
struct Color { uint8_t r, g, b, w; };

// ================================================================
//  MAPPA LED — LAYOUT SERPENTE
// ================================================================

// Riga 0: LTR (sinistra→destra), indici 0-6
// tm_wday: 0=Dom 1=Lun...6=Sab → LUN=0...DOM=6
int getLEDforWeekday(int tm_wday) {
  return (tm_wday == 0) ? 6 : tm_wday - 1;
}

// Righe 1-4: serpente
// Riga 1 RTL (dx→sx): giorni 1-8   → indici 14 giù a 7
// Riga 2 LTR (sx→dx): giorni 9-16  → indici 15 a 22
// Riga 3 RTL (dx→sx): giorni 17-24 → indici 30 giù a 23
// Riga 4 LTR (sx→dx): giorni 25-31 → indici 31 a 37
int getLEDforDay(int day) {
  if (day >= 1  && day <= 8)  return 15 - day;  // RTL: giorno1→14, giorno8→7
  if (day >= 9  && day <= 16) return day + 6;   // LTR: giorno9→15, giorno16→22
  if (day >= 17 && day <= 24) return 47 - day;  // RTL: giorno17→30, giorno24→23
  if (day >= 25 && day <= 31) return day + 6;   // LTR: giorno25→31, giorno31→37
  return -1;
}

// Riga 5 RTL (dx→sx): GEN-GIU → indici 43 giù a 38
// Riga 6 LTR (sx→dx): LUG-DIC → indici 44 a 49
const int LED_MONTH[12] = {
  43,  // GEN  (riga5 RTL, primo da sinistra → idx più alto)
  42,  // FEB
  41,  // MAR
  40,  // APR
  39,  // MAG
  38,  // GIU  (riga5 RTL, ultimo da sinistra → idx più basso)
  44,  // LUG  (riga6 LTR, primo da sinistra → idx più basso)
  45,  // AGO
  46,  // SET
  47,  // OTT
  48,  // NOV
  49   // DIC  (riga6 LTR, ultimo da sinistra → idx più alto)
};

// ================================================================
//  COLORI ATTIVI (modificabili dalla pagina web)

// Colori attivi (modificabili dalla pagina web)
Color colWeekday = {0,   80, 255,  50};  // LUN-VEN
Color colWeekend = {255,  50,   0,  30};  // SAB-DOM
Color colDayNum  = {0,  200, 100,  30};  // numero giorno
Color colMonth   = {180,   0, 220,  30};  // mese
Color colStandby = {0,    0,  12,   2};  // sfondo tenue
Color colRemind  = {255, 200,   0,  50};  // promemoria (default giallo)

// ================================================================
//  EFFETTI: 0=Fisso  1=Breathing  2=Pulse
// ================================================================
uint8_t effectMode = 1;

// Stato LED per animazioni
bool    ledActive[NUM_LEDS];
Color   ledBase[NUM_LEDS];

// ================================================================
//  PROMEMORIA
// ================================================================
struct Reminder {
  uint8_t  month;      // 1-12
  uint8_t  day;        // 1-31
  Color    color;
  char     name[24];
  bool     enabled;
};
Reminder reminders[MAX_REMINDERS];

// ================================================================
//  VARIABILI GLOBALI
// ================================================================
// Striscia principale SK6812 RGBW (righe 0-5, LED logici 0-43)
Adafruit_NeoPixel strip (NUM_LEDS_SK, LED_PIN,  NEO_GRBW + NEO_KHZ800);
// Striscia aggiuntiva WS2812B RGB  (riga 6,   LED logici 44-49)
Adafruit_NeoPixel strip2(NUM_LEDS_WS, LED_PIN2, NEO_GRB  + NEO_KHZ800);
WebServer   server(80);
DNSServer   dnsServer;
Preferences prefs;
fauxmoESP   fauxmo;

String  cfgSSID      = "";
String  cfgPASS      = "";
String  cfgTZ        = "CET-1CEST,M3.5.0,M10.5.0/3"; // Italia, DST automatico
uint8_t brightness   = 150;
bool    apMode       = false;

// ================================================================
//  MODALITA' NOTTE
// ================================================================
bool    nightEnabled    = false;  // modalità notte attiva o no
uint8_t nightStartHour  = 22;     // ora inizio (0-23)
uint8_t nightStartMin   = 0;      // minuto inizio
uint8_t nightEndHour    = 7;      // ora fine (0-23)
uint8_t nightEndMin     = 0;      // minuto fine
uint8_t nightBrightness = 10;     // luminosità notturna (0-255)
bool    nightModeActive = false;  // stato corrente (true = siamo in modalità notte)

// ================================================================
//  FUSI ORARI COMUNI (POSIX string con DST automatico)
// ================================================================
struct TZEntry { const char* label; const char* posix; };
const TZEntry TZ_LIST[] = {
  {"Italia (CET+1)",          "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"UK (GMT/BST)",            "GMT0BST,M3.5.0/1,M10.5.0"},
  {"Europa Centrale (CET+1)", "CET-1CEST,M3.5.0,M10.5.0/3"},
  {"Europa Est (EET+2)",      "EET-2EEST,M3.5.0/3,M10.5.0/4"},
  {"UTC",                     "UTC0"},
  {"EST USA (UTC-5)",         "EST5EDT,M3.2.0,M11.1.0"},
};
const int TZ_COUNT = sizeof(TZ_LIST) / sizeof(TZ_LIST[0]);

// ================================================================
//  HELPER: Color → uint32_t NeoPixel
// ================================================================
uint32_t toPixel(const Color& c) {
  return strip.Color(c.r, c.g, c.b, c.w);
}
uint32_t scaledPixel(const Color& c, float mult) {
  return strip.Color(
    (uint8_t)(c.r * mult),
    (uint8_t)(c.g * mult),
    (uint8_t)(c.b * mult),
    (uint8_t)(c.w * mult)
  );
}

// ================================================================
//  HELPER: routing LED → striscia corretta
//  LED  0-43 → strip  (SK6812 RGBW)
//  LED 44-49 → strip2 (WS2812B RGB, canale W fuso in RGB)
// ================================================================
void setLED(int idx, uint32_t rgbw) {
  if (idx < 0 || idx >= NUM_LEDS) return;
  if (idx < NUM_LEDS_SK) {
    strip.setPixelColor(idx, rgbw);
  } else {
    // WS2812B non ha canale W: lo sommiamo a R, G, B
    uint8_t r = (rgbw >> 16) & 0xFF;
    uint8_t g = (rgbw >>  8) & 0xFF;
    uint8_t b = (rgbw      ) & 0xFF;
    uint8_t w = (rgbw >> 24) & 0xFF;
    r = (uint8_t)min(255, (int)r + w);
    g = (uint8_t)min(255, (int)g + w);
    b = (uint8_t)min(255, (int)b + w);
    strip2.setPixelColor(idx - NUM_LEDS_SK, strip2.Color(r, g, b));
  }
}
void showAll()  { strip.show();  strip2.show();  }
void clearAll() { strip.clear(); strip2.clear(); }

// Converte #RRGGBB hex string → Color (W=0)
Color hexToColor(const String& hex, uint8_t w = 0) {
  if (hex.length() < 7) return {0, 0, 0, w};
  return {
    (uint8_t)strtol(hex.substring(1, 3).c_str(), nullptr, 16),
    (uint8_t)strtol(hex.substring(3, 5).c_str(), nullptr, 16),
    (uint8_t)strtol(hex.substring(5, 7).c_str(), nullptr, 16),
    w
  };
}
// Color → #RRGGBB
String colorToHex(const Color& c) {
  char buf[8];
  snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
  return String(buf);
}

// ================================================================
//  SALVATAGGIO / CARICAMENTO PREFERENZE
// ================================================================
void saveColors() {
  prefs.begin("colors", false);
  prefs.putBytes("wd",  &colWeekday, sizeof(Color));
  prefs.putBytes("we",  &colWeekend, sizeof(Color));
  prefs.putBytes("dn",  &colDayNum,  sizeof(Color));
  prefs.putBytes("mo",  &colMonth,   sizeof(Color));
  prefs.putBytes("sb",  &colStandby, sizeof(Color));
  prefs.putUChar("fx",  effectMode);
  prefs.end();
}
void loadColors() {
  prefs.begin("colors", true);
  if (prefs.isKey("wd")) prefs.getBytes("wd", &colWeekday, sizeof(Color));
  if (prefs.isKey("we")) prefs.getBytes("we", &colWeekend, sizeof(Color));
  if (prefs.isKey("dn")) prefs.getBytes("dn", &colDayNum,  sizeof(Color));
  if (prefs.isKey("mo")) prefs.getBytes("mo", &colMonth,   sizeof(Color));
  if (prefs.isKey("sb")) prefs.getBytes("sb", &colStandby, sizeof(Color));
  effectMode = prefs.getUChar("fx", 1);
  prefs.end();
}
void saveReminders() {
  prefs.begin("rems", false);
  prefs.putBytes("data", reminders, sizeof(reminders));
  prefs.end();
}
void loadReminders() {
  prefs.begin("rems", true);
  if (prefs.isKey("data")) prefs.getBytes("data", reminders, sizeof(reminders));
  prefs.end();
}

// ================================================================
//  MODALITA' NOTTE — salvataggio, caricamento, logica
// ================================================================
void saveNight() {
  prefs.begin("night", false);
  prefs.putBool ("en",   nightEnabled);
  prefs.putUChar("sh",   nightStartHour);
  prefs.putUChar("sm",   nightStartMin);
  prefs.putUChar("eh",   nightEndHour);
  prefs.putUChar("em",   nightEndMin);
  prefs.putUChar("bri",  nightBrightness);
  prefs.end();
}
void loadNight() {
  prefs.begin("night", true);
  nightEnabled     = prefs.getBool ("en",  false);
  nightStartHour   = prefs.getUChar("sh",  22);
  nightStartMin    = prefs.getUChar("sm",   0);
  nightEndHour     = prefs.getUChar("eh",   7);
  nightEndMin      = prefs.getUChar("em",   0);
  nightBrightness  = prefs.getUChar("bri", 10);
  prefs.end();
}

// Restituisce true se l'ora corrente è dentro la fascia notturna.
// Gestisce correttamente il caso a cavallo di mezzanotte (es. 22:00 → 07:00)
bool isNightTime() {
  if (!nightEnabled) return false;
  struct tm ti;
  if (!getLocalTime(&ti)) return false;

  int nowMins   = ti.tm_hour * 60 + ti.tm_min;
  int startMins = nightStartHour * 60 + nightStartMin;
  int endMins   = nightEndHour   * 60 + nightEndMin;

  if (startMins < endMins) {
    // Stesso giorno: es. 01:00 → 06:00
    return (nowMins >= startMins && nowMins < endMins);
  } else {
    // A cavallo di mezzanotte: es. 22:00 → 07:00
    return (nowMins >= startMins || nowMins < endMins);
  }
}

// Applica la luminosità corretta (giorno o notte) a entrambe le strisce
// e ridisegna il calendario. Da chiamare ogni volta che cambia lo stato.
void applyBrightness() {
  bool shouldBeNight = isNightTime();

  // Cambia stato solo se necessario per evitare ridisegni inutili
  if (shouldBeNight == nightModeActive) return;
  nightModeActive = shouldBeNight;

  uint8_t newBri = nightModeActive ? nightBrightness : brightness;
  strip.setBrightness(newBri);
  strip2.setBrightness(newBri);
  updateCalendar();

  Serial.printf("[NOTTE] Modalita' %s → luminosita' %d\n",
                nightModeActive ? "NOTTE" : "GIORNO", newBri);
}

// ================================================================
//  AGGIORNAMENTO LED CALENDARIO
// ================================================================
void updateCalendar() {
  // Reset stato LED
  for (int i = 0; i < NUM_LEDS; i++) {
    ledActive[i] = false;
    ledBase[i]   = colStandby;
    setLED(i, toPixel(colStandby));
  }

  struct tm ti;
  if (!getLocalTime(&ti)) {
    Serial.println("[LED] Ora non disponibile");
    showAll();
    return;
  }

  int dayOfMonth = ti.tm_mday;  // 1-31
  int month      = ti.tm_mon;   // 0-11
  int wday       = ti.tm_wday;  // 0=Dom...6=Sab

  // Determina se è weekend (SAB=6 o DOM=0 in tm_wday)
  bool isWeekend = (wday == 0 || wday == 6);

  // 1) Giorno della settimana
  int iWday = getLEDforWeekday(wday);
  Color cwday = isWeekend ? colWeekend : colWeekday;
  if (iWday >= 0 && iWday < NUM_LEDS) {
    ledActive[iWday] = true;
    ledBase[iWday]   = cwday;
  }

  // 2) Numero del giorno — controlla promemoria prima
  int iDay = getLEDforDay(dayOfMonth);
  Color cdayColor = colDayNum;
  for (int r = 0; r < MAX_REMINDERS; r++) {
    if (reminders[r].enabled &&
        reminders[r].month == (uint8_t)(month + 1) &&
        reminders[r].day   == (uint8_t)dayOfMonth) {
      cdayColor = reminders[r].color;
      Serial.printf("[LED] Promemoria attivo: %s\n", reminders[r].name);
      break;
    }
  }
  if (iDay >= 0 && iDay < NUM_LEDS) {
    ledActive[iDay] = true;
    ledBase[iDay]   = cdayColor;
  }

  // 3) Mese
  int iMonth = LED_MONTH[month];
  if (iMonth >= 0 && iMonth < NUM_LEDS) {
    ledActive[iMonth] = true;
    ledBase[iMonth]   = colMonth;
  }

  // Se effetto fisso: disegna subito
  if (effectMode == 0) {
    for (int i = 0; i < NUM_LEDS; i++) {
      setLED(i, ledActive[i] ? toPixel(ledBase[i]) : toPixel(colStandby));
    }
    showAll();
  }

  Serial.printf("[LED] wday=%d->%d | day%d->%d | month%d->%d | weekend=%s\n",
                wday, iWday, dayOfMonth, iDay, month+1, iMonth,
                isWeekend ? "SI" : "NO");
}

// ================================================================
//  ANIMAZIONE EFFETTI (chiamata dal loop)
// ================================================================
void handleEffect() {
  static unsigned long lastFrame = 0;
  const int FPS = 40;  // ~25ms per frame

  if (millis() - lastFrame < (1000 / FPS)) return;
  lastFrame = millis();

  if (effectMode == 0) return;  // Fisso: nessuna animazione

  float mult = 1.0f;

  if (effectMode == 1) {
    // BREATHING: sinusoide lenta 4 secondi
    float phase = fmod((float)millis() / 4000.0f, 1.0f) * 2.0f * M_PI;
    mult = 0.12f + ((sinf(phase) + 1.0f) / 2.0f) * 0.88f;
  }
  else if (effectMode == 2) {
    // PULSE: flash rapido ogni 2s, poi spento
    float t = fmod((float)millis() / 2000.0f, 1.0f);
    if (t < 0.15f)       mult = t / 0.15f;        // salita rapida
    else if (t < 0.40f)  mult = 1.0f;             // on
    else if (t < 0.70f)  mult = 1.0f - (t - 0.40f) / 0.30f;  // discesa
    else                 mult = 0.0f;             // off
    mult = 0.05f + mult * 0.95f;
  }

  for (int i = 0; i < NUM_LEDS; i++) {
    if (ledActive[i]) {
      setLED(i, scaledPixel(ledBase[i], mult));
    }
  }
  showAll();
}

// ================================================================
//  ANIMAZIONE STARTUP
// ================================================================
void animStartup() {
  for (int i = 0; i < NUM_LEDS; i++) {
    setLED(i, strip.Color(0, 60, 200, 20));
    if (i > 0) setLED(i-1, strip.Color(0, 10, 40, 5));
    showAll();
    delay(20);
  }
  for (int b = 30; b >= 0; b -= 3) {
    for (int i = 0; i < NUM_LEDS; i++)
      setLED(i, strip.Color(0, 0, b, 0));
    showAll();
    delay(25);
  }
  clearAll(); showAll(); delay(200);
}

// ================================================================
//  ANIMAZIONE AP mode
// ================================================================
void animAP() {
  static unsigned long lastT = 0;
  static uint16_t ph = 0;
  if (millis() - lastT < 40) return;
  lastT = millis();
  float s = (sinf(ph * 0.08f) + 1.0f) * 0.5f;
  uint8_t v = (uint8_t)(s * 180);
  setLED(3, strip.Color(v, (uint8_t)(v*0.35f), 0, 0));
  setLED(4, strip.Color(v, (uint8_t)(v*0.35f), 0, 0));
  showAll();
  ph++;
}

// ================================================================
//  HTML HELPER — genera riga color picker con White slider
// ================================================================
String colorPickerRow(const String& label, const String& id, const Color& c) {
  String s = "<div class='cprow'>";
  s += "<label>" + label + "</label>";
  s += "<div class='cpinput'>";
  s += "<input type='color' name='" + id + "_rgb' value='" + colorToHex(c) + "'>";
  s += "<span>W:</span>";
  s += "<input type='range' class='wslider' name='" + id + "_w' min='0' max='255' value='" + String(c.w) + "'>";
  s += "<span class='wval'>" + String(c.w) + "</span>";
  s += "</div></div>";
  return s;
}

// ================================================================
//  HTML — PAGINA CONFIGURAZIONE WiFi (AP mode)
// ================================================================
const char HTML_AP[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="it"><head>
<meta charset="UTF-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Calendario LED</title>
<style>
*{box-sizing:border-box;margin:0;padding:0}
body{font-family:'Segoe UI',Arial;background:linear-gradient(135deg,#0d1b2a,#1b263b);
     min-height:100vh;display:flex;align-items:center;justify-content:center;padding:20px}
.card{background:rgba(255,255,255,.07);border:1px solid rgba(100,181,246,.3);
      border-radius:22px;padding:36px;max-width:440px;width:100%}
h1{color:#64b5f6;text-align:center;font-size:1.6em;margin-bottom:6px}
.sub{color:#78909c;text-align:center;font-size:.85em;margin-bottom:28px}
label{display:block;color:#b0bec5;font-size:.84em;margin:14px 0 5px}
input,select{width:100%;padding:11px 14px;background:rgba(0,0,0,.4);
             border:1px solid #37474f;border-radius:10px;color:#eceff1;font-size:.95em;outline:none}
input:focus,select:focus{border-color:#64b5f6}
select option{background:#1b263b}
.row2{display:flex;gap:12px}.row2>div{flex:1}
.hint{color:#546e7a;font-size:.76em;margin-top:4px}
.btn{display:block;width:100%;padding:13px;margin-top:24px;
     background:linear-gradient(90deg,#1565c0,#1e88e5);border:none;
     border-radius:12px;color:#fff;font-size:1em;font-weight:700;cursor:pointer}
.btn:hover{opacity:.86}
.info{margin-top:20px;border-left:3px solid #1e88e5;padding:12px 15px;
      background:rgba(100,181,246,.07);border-radius:0 10px 10px 0;
      color:#90caf9;font-size:.82em;line-height:1.75}
.info b{color:#64b5f6}
</style></head><body>
<div class="card">
  <h1>&#128197; Calendario LED</h1>
  <p class="sub">Configurazione WiFi</p>
  <form action="/save" method="POST">
    <label>&#128246; Nome rete WiFi</label>
    <input type="text" name="ssid" placeholder="NomeDelTuoWiFi" required maxlength="32" autocomplete="off">
    <label>&#128273; Password</label>
    <input type="password" name="pass" placeholder="password" maxlength="64" autocomplete="off">
    <label>&#127759; Fuso orario</label>
    <select name="tz">
      <option value="CET-1CEST,M3.5.0,M10.5.0/3" selected>Italia (CET+1, DST auto)</option>
      <option value="GMT0BST,M3.5.0/1,M10.5.0">UK (GMT/BST)</option>
      <option value="EET-2EEST,M3.5.0/3,M10.5.0/4">Europa Est (EET+2)</option>
      <option value="UTC0">UTC</option>
      <option value="EST5EDT,M3.2.0,M11.1.0">USA Est (EST-5)</option>
    </select>
    <button class="btn" type="submit">&#128190; Salva e Riavvia</button>
  </form>
  <div class="info">
    Connetti il telefono a<br>
    &#128246; <b>Calendario-LED</b> &nbsp; pass: <b>12345678</b><br>
    poi apri <b>http://192.168.4.1</b>
  </div>
</div></body></html>
)rawliteral";

const char HTML_SAVED[] PROGMEM = R"rawliteral(
<!DOCTYPE html><html lang="it"><head><meta charset="UTF-8">
<style>body{font-family:Arial;background:#0d1b2a;color:#eceff1;display:flex;
align-items:center;justify-content:center;min-height:100vh;text-align:center}
</style></head><body><div>
<div style="font-size:60px">&#10003;</div>
<h2 style="color:#4caf50;margin:16px 0 8px">Salvato!</h2>
<p style="color:#90a4ae">Riavvio in corso...</p>
</div></body></html>
)rawliteral";

// ================================================================
//  HTML — PAGINA PRINCIPALE (WiFi connessa)
// ================================================================
String buildMainPage() {
  struct tm ti;
  char timeBuf[32] = "Non sincronizzato";
  if (getLocalTime(&ti))
    snprintf(timeBuf, sizeof(timeBuf), "%02d/%02d/%04d %02d:%02d:%02d",
             ti.tm_mday, ti.tm_mon+1, ti.tm_year+1900, ti.tm_hour, ti.tm_min, ti.tm_sec);

  String h;
  h.reserve(6000);

  h += F("<!DOCTYPE html><html lang='it'><head>"
    "<meta charset='UTF-8'><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Calendario LED</title><style>"
    "*{box-sizing:border-box;margin:0;padding:0}"
    "body{font-family:'Segoe UI',Arial;background:#0d1b2a;color:#eceff1;padding:16px;max-width:560px;margin:auto}"
    "h1{color:#64b5f6;text-align:center;margin-bottom:18px;font-size:1.5em}"
    "h2{color:#90caf9;font-size:1em;margin-bottom:14px;letter-spacing:.5px;padding-bottom:6px;"
      "border-bottom:1px solid #263238}"
    ".card{background:rgba(255,255,255,.06);border:1px solid rgba(100,181,246,.18);"
      "border-radius:16px;padding:20px;margin-bottom:14px}"
    ".row{display:flex;justify-content:space-between;align-items:center;"
      "padding:8px 0;border-bottom:1px solid #1a2632}"
    ".row:last-child{border:none}"
    ".val{color:#80cbc4;font-weight:700;font-size:.9em}"
    "label{display:block;color:#b0bec5;font-size:.83em;margin:10px 0 4px}"
    "input[type=range]{width:100%;accent-color:#1e88e5;margin:6px 0}"
    "input[type=color]{width:52px;height:36px;border:none;border-radius:8px;"
      "cursor:pointer;padding:2px;background:rgba(0,0,0,.3)}"
    "input[type=text],input[type=number],select{"
      "width:100%;padding:9px 12px;background:rgba(0,0,0,.4);"
      "border:1px solid #37474f;border-radius:9px;color:#eceff1;font-size:.9em;outline:none}"
    "input:focus,select:focus{border-color:#64b5f6}"
    "select option{background:#1b263b}"
    ".btn{display:block;width:100%;padding:11px;border:none;border-radius:10px;"
      "color:#fff;font-size:.9em;font-weight:700;cursor:pointer;margin-top:10px}"
    ".blue{background:#1565c0}.red{background:#b71c1c}"
    ".green{background:#2e7d32}.orange{background:#e65100}"
    ".cprow{margin-bottom:10px}"
    ".cprow label{margin-bottom:5px}"
    ".cpinput{display:flex;align-items:center;gap:10px;flex-wrap:wrap}"
    ".cpinput>span{color:#78909c;font-size:.82em;white-space:nowrap}"
    ".wslider{flex:1;min-width:80px;accent-color:#80cbc4}"
    ".wval{color:#80cbc4;font-size:.82em;min-width:24px}"
    ".effect-row{display:flex;gap:8px;flex-wrap:wrap;margin:8px 0}"
    ".eff-btn{flex:1;padding:10px 6px;border:2px solid #263238;border-radius:10px;"
      "background:rgba(0,0,0,.3);color:#90a4ae;cursor:pointer;text-align:center;"
      "font-size:.85em;transition:all .2s}"
    ".eff-btn.active{border-color:#1e88e5;background:rgba(30,136,229,.15);color:#64b5f6}"
    ".rem-table{width:100%;border-collapse:collapse;font-size:.83em;margin-top:8px}"
    ".rem-table th{color:#78909c;font-weight:600;padding:6px 4px;text-align:left;"
      "border-bottom:1px solid #263238}"
    ".rem-table td{padding:6px 4px;border-bottom:1px solid #1a2632;vertical-align:middle}"
    ".rem-row input[type=number]{width:50px;padding:5px 6px}"
    ".rem-row input[type=text]{width:100px;padding:5px 8px}"
    ".rem-row input[type=color]{width:38px;height:28px}"
    ".del-btn{background:#b71c1c;border:none;border-radius:6px;color:#fff;"
      "padding:4px 8px;cursor:pointer;font-size:.8em}"
    ".add-row td{padding-top:10px}"
    ".tag{display:inline-block;padding:2px 8px;border-radius:12px;font-size:.75em;"
      "background:rgba(100,181,246,.12);color:#90caf9;margin-left:6px}"
    // Toggle switch CSS
    ".toggle{position:relative;display:inline-block;width:48px;height:26px}"
    ".toggle input{opacity:0;width:0;height:0}"
    ".slider{position:absolute;cursor:pointer;inset:0;background:#37474f;"
      "border-radius:26px;transition:.3s}"
    ".slider:before{position:absolute;content:'';height:20px;width:20px;"
      "left:3px;bottom:3px;background:#eceff1;border-radius:50%;transition:.3s}"
    "input:checked+.slider{background:#1e88e5}"
    "input:checked+.slider:before{transform:translateX(22px)}"
    "</style>"
    "<script>"
    // Aggiorna il valore mostrato del White slider
    "function wv(el){"
      "el.parentElement.querySelector('.wval').innerText=el.value"
    "}"
    // Seleziona effetto (fisso/breathing/pulse)
    "function setFx(n){"
      "document.getElementById('fxval').value=n;"
      "document.querySelectorAll('.eff-btn').forEach((b,i)=>{"
        "b.classList.toggle('active',i==n)"
      "})"
    "}"
    "</script></head><body>");

  h += "<h1>&#128197; Calendario LED</h1>";

  // ---- STATO ----
  h += "<div class='card'><h2>&#128200; Stato</h2>";
  h += "<div class='row'><span>&#128197; Data/Ora</span><span class='val'>" + String(timeBuf) + "</span></div>";
  h += "<div class='row'><span>&#128246; WiFi</span><span class='val'>" + WiFi.SSID() + "</span></div>";
  h += "<div class='row'><span>&#127760; IP</span><span class='val'>" + WiFi.localIP().toString() + "</span></div>";
  h += "<div class='row'><span>&#128161; Luminosita'</span><span class='val' id='bpct'>"
       + String((brightness*100)/255) + "%</span></div>";
  h += "<form action='/brightness' method='POST'>"
       "<input type='range' name='val' min='10' max='255' value='" + String(brightness) + "' "
       "oninput=\"document.getElementById('bpct').innerText=Math.round(this.value/255*100)+'%'\">"
       "<button class='btn blue' type='submit'>Applica luminosita'</button>"
       "</form></div>";

  // ---- COLORI ----
  h += "<div class='card'><h2>&#127912; Colori</h2>";
  h += "<form action='/colors' method='POST'>";
  h += colorPickerRow("Giorno settimana (Lun-Ven)", "wd", colWeekday);
  h += colorPickerRow("Weekend (Sab-Dom)", "we", colWeekend);
  h += colorPickerRow("Numero giorno", "dn", colDayNum);
  h += colorPickerRow("Mese", "mo", colMonth);
  h += colorPickerRow("Sfondo (tutti i LED)", "sb", colStandby);
  // Aggiungi JS per aggiornare wval in tempo reale
  h += "<script>document.querySelectorAll('.wslider').forEach(s=>{"
       "s.addEventListener('input',function(){wv(this)})});</script>";
  h += "<button class='btn blue' type='submit'>&#128190; Salva colori</button>";
  h += "</form></div>";

  // ---- EFFETTI ----
  h += "<div class='card'><h2>&#10024; Effetto</h2>";
  h += "<form action='/effect' method='POST'>"
       "<input type='hidden' id='fxval' name='fx' value='" + String(effectMode) + "'>"
       "<div class='effect-row'>"
       "<div class='eff-btn" + String(effectMode==0?" active":"") + "' onclick='setFx(0)'>&#9679; Fisso</div>"
       "<div class='eff-btn" + String(effectMode==1?" active":"") + "' onclick='setFx(1)'>&#127787; Breathing</div>"
       "<div class='eff-btn" + String(effectMode==2?" active":"") + "' onclick='setFx(2)'>&#9889; Pulse</div>"
       "</div>"
       "<button class='btn blue' type='submit'>&#128190; Salva effetto</button>"
       "</form></div>";

  // ---- PROMEMORIA ----
  h += "<div class='card'><h2>&#128276; Promemoria</h2>";
  h += "<table class='rem-table'><tr><th>Data</th><th>Nome</th><th>Col.</th><th></th></tr>";

  for (int i = 0; i < MAX_REMINDERS; i++) {
    h += "<form action='/rem_del' method='POST'><input type='hidden' name='idx' value='" + String(i) + "'>";
    h += "<tr>";
    if (reminders[i].enabled) {
      h += "<td>" + String(reminders[i].day) + "/" + String(reminders[i].month) + "</td>";
      h += "<td>" + String(reminders[i].name) + "</td>";
      h += "<td><input type='color' disabled value='" + colorToHex(reminders[i].color) + "'></td>";
      h += "<td><button class='del-btn' type='submit'>&#10005;</button></td>";
    } else {
      h += "<td colspan='3' style='color:#37474f'>— slot libero —</td><td></td>";
    }
    h += "</tr></form>";
  }

  // Form aggiungi promemoria
  h += "<tr class='add-row rem-row'><form action='/rem_add' method='POST'>"
       "<td><input type='number' name='day' placeholder='GG' min='1' max='31' required>"
       "&nbsp;<input type='number' name='month' placeholder='MM' min='1' max='12' required></td>"
       "<td><input type='text' name='name' placeholder='Es: Natale' maxlength='20' required></td>"
       "<td><input type='color' name='color' value='#ffc800'></td>"
       "<td><button class='btn green' type='submit' style='padding:5px 8px;margin:0'>+</button></td>"
       "</form></tr>";

  h += "</table></div>";

  // ---- MODALITA' NOTTE ----
  h += "<div class='card'><h2>&#127769; Modalita' Notte</h2>";
  h += "<form action='/nightmode' method='POST'>";

  // Toggle abilitazione
  h += "<div class='row'><span>Modalita' notte</span>"
       "<label class='toggle'>"
       "<input type='checkbox' name='en' value='1'" + String(nightEnabled ? " checked" : "") + ">"
       "<span class='slider'></span></label></div>";

  // Fascia oraria
  h += "<div style='display:flex;gap:14px;margin-top:14px'>";
  h += "<div style='flex:1'><label>&#127780; Inizio</label>"
       "<input type='time' name='tstart' value='"
       + String(nightStartHour/10) + String(nightStartHour%10) + ":"
       + String(nightStartMin/10)  + String(nightStartMin%10)  + "'></div>";
  h += "<div style='flex:1'><label>&#127774; Fine</label>"
       "<input type='time' name='tend' value='"
       + String(nightEndHour/10) + String(nightEndHour%10) + ":"
       + String(nightEndMin/10)  + String(nightEndMin%10)  + "'></div>";
  h += "</div>";

  // Luminosità notturna
  h += "<label style='margin-top:14px'>&#128261; Luminosita' notturna &nbsp;"
       "<span id='npct'>" + String((nightBrightness*100)/255) + "%</span></label>";
  h += "<input type='range' name='nbri' min='0' max='255' value='" + String(nightBrightness) + "' "
       "oninput=\"document.getElementById('npct').innerText=Math.round(this.value/255*100)+'%'\">";

  // Stato attuale
  String nightStatus = nightModeActive ? "&#127769; NOTTE attiva" : "&#9728; GIORNO attivo";
  h += "<div class='row' style='margin-top:10px'><span>Stato corrente</span>"
       "<span class='val'>" + nightStatus + "</span></div>";

  h += "<button class='btn blue' type='submit' style='margin-top:14px'>&#128190; Salva</button>";
  h += "</form></div>";

  // ---- IMPOSTAZIONI ----
  h += "<div class='card'><h2>&#9881; Impostazioni</h2>";
  h += "<div class='row'><span>OTA Firmware</span>"
       "<span class='val' style='font-size:.8em'>" + String(OTA_HOSTNAME) + " / pw: " + String(OTA_PASSWORD) + "</span></div>";
  h += "<div class='row'><span>Fuso orario</span><span class='val' style='font-size:.75em'>" + cfgTZ + "</span></div>";
  h += "<form action='/reset' method='POST'>"
       "<button class='btn red' type='submit'>&#128260; Reset WiFi</button></form>";
  h += "</div>";

  h += "</body></html>";
  return h;
}

// ================================================================
//  ACCESS POINT
// ================================================================
void startAP() {
  apMode = true;
  Serial.println("[AP] Avvio Access Point...");
  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  IPAddress apIP(192, 168, 4, 1);
  WiFi.softAPConfig(apIP, apIP, IPAddress(255,255,255,0));
  dnsServer.start(53, "*", apIP);

  server.on("/", HTTP_GET, []() { server.send_P(200, "text/html", HTML_AP); });

  server.on("/save", HTTP_POST, []() {
    String ssid = server.arg("ssid");
    if (ssid.length() == 0) { server.send(400, "text/plain", "SSID mancante"); return; }
    prefs.begin("cfg", false);
    prefs.putString("ssid", ssid);
    prefs.putString("pass", server.arg("pass"));
    prefs.putString("tz",   server.arg("tz"));
    prefs.end();
    server.send_P(200, "text/html", HTML_SAVED);
    delay(2500); ESP.restart();
  });

  server.onNotFound([]() {
    server.sendHeader("Location", "http://192.168.4.1", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
  Serial.println("[AP] SSID=" AP_SSID "  IP=192.168.4.1");
}

// ================================================================
//  CONNESSIONE WiFi
// ================================================================
bool connectWiFi(const String& ssid, const String& pass) {
  if (ssid.length() == 0) return false;
  Serial.println("[WiFi] Connessione a: " + ssid);

  // IP statico
  IPAddress ip, gw, sn;
  ip.fromString(STATIC_IP);
  gw.fromString(STATIC_GW);
  sn.fromString(STATIC_SUBNET);
  WiFi.config(ip, gw, sn);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), pass.c_str());
  for (int i = 0; i < 20; i++) {
    if (WiFi.status() == WL_CONNECTED) break;
    for (int j = 0; j < 7; j++)
      setLED(j, j==(i%7) ? strip.Color(0,120,255,0) : strip.Color(0,0,0,0));
    showAll(); delay(500); Serial.print(".");
  }
  for (int j = 0; j < 7; j++) setLED(j, 0);
  showAll();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("\n[WiFi] OK - IP statico: " + WiFi.localIP().toString()); return true;
  }
  Serial.println("\n[WiFi] Fallito."); return false;
}

// ================================================================
//  NTP con POSIX TZ (DST automatico)
// ================================================================
void syncNTP() {
  Serial.println("[NTP] Sync con TZ: " + cfgTZ);
  configTzTime(cfgTZ.c_str(), "pool.ntp.org", "time.google.com", "ntp1.inrim.it");
  struct tm ti;
  for (int i = 0; i < 20; i++) {
    if (getLocalTime(&ti)) {
      Serial.printf("[NTP] OK: %02d/%02d/%04d %02d:%02d\n",
                    ti.tm_mday, ti.tm_mon+1, ti.tm_year+1900, ti.tm_hour, ti.tm_min);
      return;
    }
    delay(500);
  }
  Serial.println("[NTP] Timeout.");
}

// ================================================================
//  OTA
// ================================================================
void setupOTA() {
  ArduinoOTA.setHostname(OTA_HOSTNAME);
  ArduinoOTA.setPassword(OTA_PASSWORD);

  ArduinoOTA.onStart([]() {
    Serial.println("[OTA] Inizio aggiornamento...");
    for (int i = 0; i < NUM_LEDS; i++)
      setLED(i, strip.Color(200, 80, 0, 0));
    showAll();
  });
  ArduinoOTA.onProgress([](unsigned int prog, unsigned int total) {
    int pct = prog * NUM_LEDS / total;
    for (int i = 0; i < NUM_LEDS; i++)
      setLED(i, i < pct ? strip.Color(0, 200, 50, 0) : strip.Color(0, 0, 20, 0));
    showAll();
    Serial.printf("[OTA] %u%%\r", prog * 100 / total);
  });
  ArduinoOTA.onEnd([]() {
    Serial.println("\n[OTA] Completato!");
    for (int i = 0; i < NUM_LEDS; i++) setLED(i, strip.Color(0, 200, 50, 50));
    showAll(); delay(800);
  });
  ArduinoOTA.onError([](ota_error_t error) {
    Serial.printf("[OTA] Errore[%u]\n", error);
    for (int i = 0; i < NUM_LEDS; i++) setLED(i, strip.Color(200, 0, 0, 0));
    showAll(); delay(1000);
    updateCalendar();
  });
  ArduinoOTA.begin();
  Serial.println("[OTA] Pronto. Hostname: " OTA_HOSTNAME);
}

// ================================================================
//  API REST — CORS + JSON
// ================================================================
void addCORS() {
  server.sendHeader("Access-Control-Allow-Origin",  "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

String buildStatusJSON() {
  struct tm ti;
  char timeBuf[32] = "N/D";
  if (getLocalTime(&ti))
    snprintf(timeBuf, sizeof(timeBuf), "%02d/%02d/%04d %02d:%02d:%02d",
             ti.tm_mday, ti.tm_mon+1, ti.tm_year+1900,
             ti.tm_hour, ti.tm_min, ti.tm_sec);

  uint8_t curBri = nightModeActive ? nightBrightness : brightness;
  String j = "{";
  j += "\"datetime\":\"" + String(timeBuf) + "\",";
  j += "\"wifi\":\""     + WiFi.SSID()                + "\",";
  j += "\"ip\":\""       + WiFi.localIP().toString()   + "\",";
  j += "\"brightness\":" + String(brightness)          + ",";
  j += "\"curBri\":"     + String(curBri)              + ",";
  j += "\"effect\":"     + String(effectMode)          + ",";
  j += "\"nightActive\":" + String(nightModeActive?"true":"false") + ",";
  // Colors
  j += "\"colors\":{";
  j += "\"wdR\":"  + String(colWeekday.r) + ",\"wdG\":"  + String(colWeekday.g) + ",\"wdB\":"  + String(colWeekday.b) + ",\"wdW\":"  + String(colWeekday.w) + ",";
  j += "\"weR\":"  + String(colWeekend.r) + ",\"weG\":"  + String(colWeekend.g) + ",\"weB\":"  + String(colWeekend.b) + ",\"weW\":"  + String(colWeekend.w) + ",";
  j += "\"dnR\":"  + String(colDayNum.r)  + ",\"dnG\":"  + String(colDayNum.g)  + ",\"dnB\":"  + String(colDayNum.b)  + ",\"dnW\":"  + String(colDayNum.w)  + ",";
  j += "\"moR\":"  + String(colMonth.r)   + ",\"moG\":"  + String(colMonth.g)   + ",\"moB\":"  + String(colMonth.b)   + ",\"moW\":"  + String(colMonth.w)   + ",";
  j += "\"sbR\":"  + String(colStandby.r) + ",\"sbG\":"  + String(colStandby.g) + ",\"sbB\":"  + String(colStandby.b) + ",\"sbW\":"  + String(colStandby.w);
  j += "},";
  // Night
  j += "\"night\":{";
  j += "\"enabled\":" + String(nightEnabled?"true":"false") + ",";
  j += "\"startH\":"  + String(nightStartHour) + ",\"startM\":" + String(nightStartMin) + ",";
  j += "\"endH\":"    + String(nightEndHour)   + ",\"endM\":"   + String(nightEndMin)   + ",";
  j += "\"bri\":"     + String(nightBrightness);
  j += "},";
  // Reminders
  j += "\"reminders\":[";
  bool first = true;
  for (int i = 0; i < MAX_REMINDERS; i++) {
    if (!reminders[i].enabled) continue;
    if (!first) j += ",";
    j += "{\"idx\":"  + String(i);
    j += ",\"day\":"  + String(reminders[i].day);
    j += ",\"month\":" + String(reminders[i].month);
    j += ",\"name\":\"" + String(reminders[i].name) + "\"";
    j += ",\"r\":"    + String(reminders[i].color.r);
    j += ",\"g\":"    + String(reminders[i].color.g);
    j += ",\"b\":"    + String(reminders[i].color.b);
    j += ",\"w\":"    + String(reminders[i].color.w);
    j += "}";
    first = false;
  }
  j += "]}";
  return j;
}

// ================================================================
//  WEB SERVER (modalità WiFi)
// ================================================================
void setupWebServer() {
  // Pagina principale
  server.on("/", HTTP_GET, []() {
    server.send(200, "text/html", buildMainPage());
  });

  // Luminosità
  server.on("/brightness", HTTP_POST, []() {
    brightness = (uint8_t)constrain(server.arg("val").toInt(), 10, 255);
    strip.setBrightness(brightness);
    strip2.setBrightness(brightness);
    updateCalendar();
    prefs.begin("cfg", false); prefs.putUChar("bri", brightness); prefs.end();
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Salva colori
  server.on("/colors", HTTP_POST, []() {
    colWeekday = hexToColor(server.arg("wd_rgb"), server.arg("wd_w").toInt());
    colWeekend = hexToColor(server.arg("we_rgb"), server.arg("we_w").toInt());
    colDayNum  = hexToColor(server.arg("dn_rgb"), server.arg("dn_w").toInt());
    colMonth   = hexToColor(server.arg("mo_rgb"), server.arg("mo_w").toInt());
    colStandby = hexToColor(server.arg("sb_rgb"), server.arg("sb_w").toInt());
    saveColors();
    updateCalendar();
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Salva effetto
  server.on("/effect", HTTP_POST, []() {
    effectMode = (uint8_t)constrain(server.arg("fx").toInt(), 0, 2);
    saveColors();
    updateCalendar();
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Aggiungi promemoria
  server.on("/rem_add", HTTP_POST, []() {
    for (int i = 0; i < MAX_REMINDERS; i++) {
      if (!reminders[i].enabled) {
        reminders[i].enabled = true;
        reminders[i].month   = (uint8_t)constrain(server.arg("month").toInt(), 1, 12);
        reminders[i].day     = (uint8_t)constrain(server.arg("day").toInt(), 1, 31);
        Color c = hexToColor(server.arg("color"), 50);
        reminders[i].color = c;
        String nm = server.arg("name");
        nm.toCharArray(reminders[i].name, 24);
        saveReminders();
        break;
      }
    }
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Elimina promemoria
  server.on("/rem_del", HTTP_POST, []() {
    int idx = server.arg("idx").toInt();
    if (idx >= 0 && idx < MAX_REMINDERS) {
      memset(&reminders[idx], 0, sizeof(Reminder));
      saveReminders();
    }
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Salva modalita' notte
  server.on("/nightmode", HTTP_POST, []() {
    nightEnabled    = server.hasArg("en");
    // parsing HH:MM da input type=time
    String ts = server.arg("tstart"); // "22:30"
    String te = server.arg("tend");
    if (ts.length() == 5) {
      nightStartHour = (uint8_t)ts.substring(0,2).toInt();
      nightStartMin  = (uint8_t)ts.substring(3,5).toInt();
    }
    if (te.length() == 5) {
      nightEndHour   = (uint8_t)te.substring(0,2).toInt();
      nightEndMin    = (uint8_t)te.substring(3,5).toInt();
    }
    nightBrightness = (uint8_t)constrain(server.arg("nbri").toInt(), 0, 255);
    saveNight();
    // Forza rivalutazione immediata
    nightModeActive = !isNightTime(); // forza cambio stato
    applyBrightness();
    server.sendHeader("Location", "/"); server.send(302, "text/plain", "");
  });

  // Reset WiFi
  server.on("/reset", HTTP_POST, []() {
    server.send(200, "text/html",
      "<html><body style='font-family:Arial;background:#0d1b2a;color:#fff;"
      "display:flex;align-items:center;justify-content:center;min-height:100vh'>"
      "<div style='text-align:center'><h2>Reset WiFi...</h2></div></body></html>");
    delay(1200);
    prefs.begin("cfg", false); prefs.remove("ssid"); prefs.remove("pass"); prefs.end();
    ESP.restart();
  });

  // ---- JSON API (per app mobile, con CORS) ----

  server.on("/api/status", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    server.send(200, "application/json", buildStatusJSON());
  });

  server.on("/api/brightness", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    brightness = (uint8_t)constrain(server.arg("val").toInt(), 10, 255);
    strip.setBrightness(brightness); strip2.setBrightness(brightness);
    updateCalendar();
    prefs.begin("cfg", false); prefs.putUChar("bri", brightness); prefs.end();
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/colors", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    colWeekday = hexToColor(server.arg("wd_rgb"), server.arg("wd_w").toInt());
    colWeekend = hexToColor(server.arg("we_rgb"), server.arg("we_w").toInt());
    colDayNum  = hexToColor(server.arg("dn_rgb"), server.arg("dn_w").toInt());
    colMonth   = hexToColor(server.arg("mo_rgb"), server.arg("mo_w").toInt());
    colStandby = hexToColor(server.arg("sb_rgb"), server.arg("sb_w").toInt());
    saveColors(); updateCalendar();
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/effect", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    effectMode = (uint8_t)constrain(server.arg("fx").toInt(), 0, 2);
    saveColors(); updateCalendar();
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/nightmode", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    nightEnabled = server.arg("en") == "1";
    String ts = server.arg("tstart"), te = server.arg("tend");
    if (ts.length() == 5) { nightStartHour = ts.substring(0,2).toInt(); nightStartMin = ts.substring(3,5).toInt(); }
    if (te.length() == 5) { nightEndHour   = te.substring(0,2).toInt(); nightEndMin   = te.substring(3,5).toInt(); }
    nightBrightness = (uint8_t)constrain(server.arg("nbri").toInt(), 0, 255);
    saveNight(); nightModeActive = !isNightTime(); applyBrightness();
    server.send(200, "application/json", "{\"ok\":true}");
  });

  server.on("/api/rem_add", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    for (int i = 0; i < MAX_REMINDERS; i++) {
      if (!reminders[i].enabled) {
        reminders[i].enabled = true;
        reminders[i].month = (uint8_t)constrain(server.arg("month").toInt(), 1, 12);
        reminders[i].day   = (uint8_t)constrain(server.arg("day").toInt(),   1, 31);
        reminders[i].color = hexToColor(server.arg("color"), 50);
        server.arg("name").toCharArray(reminders[i].name, 24);
        saveReminders();
        server.send(200, "application/json", "{\"ok\":true,\"idx\":" + String(i) + "}");
        return;
      }
    }
    server.send(200, "application/json", "{\"ok\":false,\"msg\":\"Slot pieni\"}");
  });

  server.on("/api/rem_del", HTTP_ANY, []() {
    addCORS();
    if (server.method() == HTTP_OPTIONS) { server.send(204); return; }
    int idx = server.arg("idx").toInt();
    if (idx >= 0 && idx < MAX_REMINDERS) {
      memset(&reminders[idx], 0, sizeof(Reminder));
      saveReminders();
      server.send(200, "application/json", "{\"ok\":true}");
    } else {
      server.send(400, "application/json", "{\"ok\":false}");
    }
  });

  server.begin();
  Serial.println("[HTTP] Server attivo");
}

// ================================================================
//  ALEXA
// ================================================================
void setupAlexa() {
  fauxmo.createServer(false);
  fauxmo.setPort(80);
  fauxmo.enable(true);
  fauxmo.addDevice("Calendario");
  fauxmo.onSetState([](unsigned char, const char* name, bool state, unsigned char value) {
    Serial.printf("[Alexa] '%s' -> %s val=%d\n", name, state?"ON":"OFF", value);
    brightness = state ? (value < 5 ? 10 : value) : 0;
    strip.setBrightness(brightness);
    strip2.setBrightness(brightness);
    updateCalendar();
  });
}

// ================================================================
//  SETUP
// ================================================================
void setup() {
  Serial.begin(115200); delay(400);
  Serial.println("\n=== Calendario LED v3.0 ===");

  strip.begin();
  strip2.begin();
  strip.setBrightness(150);
  strip2.setBrightness(150);
  clearAll(); showAll();
  animStartup();

  // Inizializza reminders a zero
  memset(reminders, 0, sizeof(reminders));

  // Carica config WiFi
  prefs.begin("cfg", true);
  cfgSSID    = prefs.getString("ssid", "");
  cfgPASS    = prefs.getString("pass", "");
  cfgTZ      = prefs.getString("tz", "CET-1CEST,M3.5.0,M10.5.0/3");
  brightness = prefs.getUChar("bri", 150);
  prefs.end();

  // Carica colori, promemoria e modalità notte
  loadColors();
  loadReminders();
  loadNight();

  strip.setBrightness(brightness);
  strip2.setBrightness(brightness);
  Serial.printf("[CFG] SSID='%s' TZ='%s' bri=%d\n", cfgSSID.c_str(), cfgTZ.c_str(), brightness);

  if (cfgSSID.length() > 0 && connectWiFi(cfgSSID, cfgPASS)) {
    syncNTP();
    setupOTA();
    setupWebServer();
    setupAlexa();
    updateCalendar();
  } else {
    startAP();
  }
}

// ================================================================
//  LOOP
// ================================================================
unsigned long lastCalendar = 0;
unsigned long lastNTP      = 0;
unsigned long lastWifi     = 0;

void loop() {
  if (apMode) {
    dnsServer.processNextRequest();
    server.handleClient();
    animAP();
    return;
  }

  ArduinoOTA.handle();
  fauxmo.handle();
  server.handleClient();

  unsigned long now = millis();

  // Aggiornamento calendario ogni 60s + controllo modalità notte
  if (now - lastCalendar >= 60000UL || lastCalendar == 0) {
    lastCalendar = now;
    applyBrightness();  // controlla se entrare/uscire dalla notte
    updateCalendar();
  }

  // Re-sync NTP ogni ora
  if (now - lastNTP >= 3600000UL || lastNTP == 0) {
    lastNTP = now;
    syncNTP();
  }

  // Controllo WiFi ogni 30s
  if (now - lastWifi >= 30000UL) {
    lastWifi = now;
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("[WiFi] Riconnessione...");
      for (int i = 0; i < 4; i++) {
        for (int j = 0; j < NUM_LEDS; j++)
          setLED(j, i%2==0 ? strip.Color(80,0,0,0) : 0);
        showAll(); delay(250);
      }
      if (connectWiFi(cfgSSID, cfgPASS)) { syncNTP(); updateCalendar(); }
    }
  }

  // Gestione effetti animati (breathing/pulse)
  handleEffect();

  delay(5);
}
