/**
 * ESP32-C6 Super Mini - VL53L0X Distance Sensor with SH1106 Display
 * WiFi Web UI for I2C Scanner and OLED Control
 * 
 * Using lcdgfx library for SH1106 display
 * 
 * I2C Wiring:
 *   SDA -> GPIO 6
 *   SCL -> GPIO 7
 */

#include <Arduino.h>
#include <Wire.h>
#include <WiFi.h>
#include <WebServer.h>
#include <VL53L0X.h>
#include <Adafruit_BME280.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Preferences.h>  // For persistent settings

Preferences prefs;

// WiFi Configuration
#define WIFI_SSID "" // CHANGEME
#define WIFI_PASS "" // CHANGEME
#define AP_SSID "ESP32-Debug"
#define AP_PASS "12345678"
#define WIFI_TIMEOUT_MS 10000

// I2C Pins for ESP32-C6
#define I2C_SDA 6
#define I2C_SCL 7

// Display settings
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C

// WS2812 LED on ESP32-C6 Super Mini (GPIO8)
#define LED_PIN 8

// Status LED (GPIO15) - configurable modes via web UI
#define STATUS_LED 15

// Create objects
VL53L0X distSensor;
Adafruit_BME280 bme;
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);
WebServer server(80);

// State variables
String customText = "";
bool showCustomText = false;
bool distSensorAvailable = false;
bool bmeAvailable = false;
bool displayAvailable = false;
uint16_t lastDistance = 0;
float smoothedDistVal = 0;  // For EMA smoothing
float temperature = 0;
float humidity = 0;
float pressure = 0;

// Previous values for change detection (avoid flicker)
uint16_t prevDistance = 0;
float prevTemp = 0;
float prevHum = 0;
float prevPres = 0;
String prevCustomText = "";
bool needsRedraw = true;

// LED state
uint8_t ledR = 0, ledG = 0, ledB = 0;
bool ledOn = false;

// Status LED settings (saved to flash)
// Modes: 0=off, 1=always, 2=breath_slow, 3=breath_fast, 4=blink_slow, 5=blink_med, 6=blink_fast
int statusLedMode = 1;  // Default: always on
unsigned long lastStatusUpdate = 0;
int breathValue = 0;
int breathDir = 1;

// HTML Page - Sleek Dark Theme
const char index_html[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>ESP32-C6 Sensor Hub</title>
    <link href="https://fonts.googleapis.com/css2?family=Inter:wght@300;400;500;600&display=swap" rel="stylesheet">
    <style>
        :root {
            --bg-dark: #0d1117;
            --bg-card: #161b22;
            --accent: #00d4aa;
            --accent-dim: rgba(0,212,170,0.15);
            --text: #e6edf3;
            --text-dim: #8b949e;
            --error: #f85149;
            --border: #30363d;
        }
        * { box-sizing: border-box; margin: 0; padding: 0; }
        body {
            font-family: 'Inter', -apple-system, sans-serif;
            background: var(--bg-dark);
            min-height: 100vh;
            color: var(--text);
            padding: 16px;
        }
        .container { max-width: 420px; margin: 0 auto; }
        .header {
            text-align: center;
            padding: 20px 0;
        }
        .header h1 {
            font-size: 1.25rem;
            font-weight: 500;
            color: var(--text);
        }
        .chip {
            display: inline-block;
            background: var(--accent);
            color: var(--bg-dark);
            padding: 4px 12px;
            border-radius: 12px;
            font-size: 0.7rem;
            font-weight: 600;
            margin-top: 8px;
        }
        .card {
            background: var(--bg-card);
            border: 1px solid var(--border);
            border-radius: 12px;
            padding: 16px;
            margin-bottom: 12px;
        }
        .card-title {
            font-size: 0.7rem;
            font-weight: 600;
            color: var(--text-dim);
            margin-bottom: 12px;
            text-transform: uppercase;
            letter-spacing: 0.5px;
        }
        .sensor-grid {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 10px;
        }
        .sensor-item {
            background: rgba(255,255,255,0.03);
            border: 1px solid var(--border);
            border-radius: 10px;
            padding: 14px;
            text-align: center;
            cursor: pointer;
            transition: all 0.2s;
        }
        .sensor-item:hover { background: rgba(255,255,255,0.06); }
        .sensor-item.expanded {
            grid-column: 1 / -1;
            padding-bottom: 10px;
        }
        .sensor-value {
            font-size: 1.5rem;
            font-weight: 300;
            color: var(--text);
        }
        .sensor-unit {
            font-size: 0.8rem;
            color: var(--text-dim);
        }
        .sensor-label {
            font-size: 0.7rem;
            color: var(--text-dim);
            margin-top: 4px;
        }
        .sensor-error {
            color: var(--error);
            font-size: 0.65rem;
        }
        .sensor-graph {
            display: none;
            margin-top: 10px;
            height: 60px;
            background: rgba(0,0,0,0.2);
            border-radius: 6px;
            overflow: hidden;
        }
        .sensor-item.expanded .sensor-graph {
            display: block;
        }
        .sensor-graph canvas {
            width: 100%;
            height: 100%;
        }
        .led-section {
            display: flex;
            flex-direction: column;
            align-items: center;
            gap: 16px;
        }
        .color-picker-wrapper {
            position: relative;
            width: 80px;
            height: 80px;
        }
        .color-picker-wrapper input[type="color"] {
            width: 80px;
            height: 80px;
            border: none;
            border-radius: 50%;
            cursor: pointer;
            background: none;
            padding: 0;
        }
        .color-picker-wrapper input[type="color"]::-webkit-color-swatch-wrapper {
            padding: 0;
        }
        .color-picker-wrapper input[type="color"]::-webkit-color-swatch {
            border: 3px solid var(--border);
            border-radius: 50%;
        }
        .color-presets {
            display: flex;
            gap: 8px;
            flex-wrap: wrap;
            justify-content: center;
        }
        .color-btn {
            width: 36px;
            height: 36px;
            border-radius: 50%;
            border: 2px solid transparent;
            cursor: pointer;
            transition: all 0.15s;
        }
        .color-btn:hover {
            transform: scale(1.15);
            border-color: var(--text);
        }
        .btn {
            padding: 12px 20px;
            border: none;
            border-radius: 8px;
            font-size: 0.8rem;
            font-weight: 500;
            cursor: pointer;
            transition: all 0.15s;
        }
        .btn-primary {
            background: var(--accent);
            color: var(--bg-dark);
        }
        .btn-primary:hover { opacity: 0.85; }
        .btn-secondary {
            background: var(--accent-dim);
            color: var(--accent);
        }
        .btn-row {
            display: flex;
            gap: 8px;
            margin-top: 12px;
        }
        .btn-row .btn { flex: 1; }
        input[type="text"] {
            width: 100%;
            padding: 12px;
            border: 1px solid var(--border);
            border-radius: 8px;
            background: var(--bg-dark);
            color: var(--text);
            font-size: 0.9rem;
            font-family: inherit;
            margin-bottom: 12px;
        }
        input[type="text"]:focus {
            outline: none;
            border-color: var(--accent);
        }
        input[type="text"]::placeholder { color: var(--text-dim); }
        .i2c-results {
            background: var(--bg-dark);
            border-radius: 8px;
            padding: 12px;
            margin-top: 12px;
            font-family: 'Consolas', monospace;
            font-size: 0.8rem;
            display: none;
        }
        .i2c-chip {
            display: inline-block;
            background: var(--accent-dim);
            color: var(--accent);
            padding: 4px 8px;
            border-radius: 6px;
            margin: 3px;
            font-size: 0.7rem;
        }
    </style>
</head>
<body>
    <div class="container">
        <div class="header">
            <h1>ESP32-C6 Sensor Hub</h1>
            <span class="chip" id="status-chip">Connecting...</span>
        </div>
        
        <div class="card">
            <div class="card-title" style="display:flex;justify-content:space-between;align-items:center;">
                <span>Sensors</span>
                <button class="btn btn-secondary" onclick="resetSensors()" style="width:auto;padding:6px 12px;font-size:0.65rem;">Reset All</button>
            </div>
            <div class="sensor-grid" id="sensor-grid">
                <div class="sensor-item">
                    <div class="sensor-value">---</div>
                    <div class="sensor-label">Loading...</div>
                </div>
            </div>
        </div>
        
        <div class="card">
            <div class="card-title">RGB LED</div>
            <div class="led-section">
                <div class="color-picker-wrapper">
                    <input type="color" id="led-color" value="#00d4aa" oninput="setLed()">
                </div>
                <div class="color-presets">
                    <button class="color-btn" style="background:#ff3b30;" onclick="setPreset('ff0000')"></button>
                    <button class="color-btn" style="background:#34c759;" onclick="setPreset('00ff00')"></button>
                    <button class="color-btn" style="background:#007aff;" onclick="setPreset('0000ff')"></button>
                    <button class="color-btn" style="background:#ffcc00;" onclick="setPreset('ffff00')"></button>
                    <button class="color-btn" style="background:#af52de;" onclick="setPreset('ff00ff')"></button>
                    <button class="color-btn" style="background:#00d4aa;" onclick="setPreset('00d4aa')"></button>
                    <button class="color-btn" style="background:#222;border:2px solid #444;" onclick="ledOff()"></button>
                </div>
            </div>
        </div>
        
        <div class="card">
            <div class="card-title">Display Text</div>
            <input type="text" id="custom-text" placeholder="Enter text for OLED..." maxlength="126">
            <div class="btn-row">
                <button class="btn btn-primary" onclick="sendText()">Show</button>
                <button class="btn btn-secondary" onclick="clearText()">Clear</button>
            </div>
        </div>
        
        <div class="card">
            <div class="card-title">I2C Scanner</div>
            <button class="btn btn-secondary" onclick="scanI2C()" style="width:100%;">Scan Bus</button>
            <div class="i2c-results" id="i2c-results"></div>
        </div>
        
        <div class="card">
            <div class="card-title">Settings</div>
            <div style="display:flex;align-items:center;gap:10px;margin-bottom:10px;">
                <span style="color:var(--text-dim);font-size:0.75rem;min-width:80px;">Status LED:</span>
                <select id="led-mode" onchange="saveLedMode()" style="flex:1;background:var(--bg-dark);color:var(--text);border:1px solid var(--border);border-radius:6px;padding:8px;">
                    <option value="0">Off</option>
                    <option value="1">Always On</option>
                    <option value="2">Breathe Slow</option>
                    <option value="3">Breathe Fast</option>
                    <option value="4">Blink Slow</option>
                    <option value="5">Blink Medium</option>
                    <option value="6">Blink Fast</option>
                </select>
            </div>
        </div>
    </div>
    
    <script>
        // History arrays for graphs (last 30 readings)
        const history = { dist: [], temp: [], hum: [], pres: [] };
        const maxHistory = 30;
        let expanded = null;
        
        function drawGraph(canvasId, data, color) {
            const canvas = document.getElementById(canvasId);
            if (!canvas || data.length < 2) return;
            const ctx = canvas.getContext('2d');
            const w = canvas.width = canvas.offsetWidth;
            const h = canvas.height = canvas.offsetHeight;
            ctx.clearRect(0, 0, w, h);
            
            const min = Math.min(...data) * 0.95;
            const max = Math.max(...data) * 1.05 || 1;
            const range = max - min || 1;
            
            ctx.strokeStyle = color;
            ctx.lineWidth = 2;
            ctx.beginPath();
            data.forEach((v, i) => {
                const x = (i / (data.length - 1)) * w;
                const y = h - ((v - min) / range) * h;
                i === 0 ? ctx.moveTo(x, y) : ctx.lineTo(x, y);
            });
            ctx.stroke();
            
            // Fill under line
            ctx.lineTo(w, h);
            ctx.lineTo(0, h);
            ctx.fillStyle = color.replace('1)', '0.1)');
            ctx.fill();
        }
        
        function toggleExpand(type) {
            expanded = expanded === type ? null : type;
        }
        
        function updateSensors() {
            fetch('/sensors')
                .then(r => r.json())
                .then(d => {
                    document.getElementById('status-chip').textContent = 'Online';
                    
                    // Update LED mode selector if changed
                    if (d.led_mode !== undefined) {
                        document.getElementById('led-mode').value = d.led_mode;
                    }
                    
                    // Update history
                    if (d.dist_ok) { history.dist.push(d.dist); if (history.dist.length > maxHistory) history.dist.shift(); }
                    if (d.bme_ok) {
                        history.temp.push(d.temp); if (history.temp.length > maxHistory) history.temp.shift();
                        history.hum.push(d.hum); if (history.hum.length > maxHistory) history.hum.shift();
                        history.pres.push(d.pres); if (history.pres.length > maxHistory) history.pres.shift();
                    }
                    
                    let html = '';
                    
                    // Distance sensor
                    if (d.dist_available) {
                        const exp = expanded === 'dist' ? ' expanded' : '';
                        if (d.dist_ok) {
                            html += `<div class="sensor-item${exp}" onclick="toggleExpand('dist')">
                                <div class="sensor-value">${d.dist}<span class="sensor-unit"> mm</span></div>
                                <div class="sensor-label">Distance</div>
                                <div class="sensor-graph"><canvas id="graph-dist"></canvas></div>
                            </div>`;
                        } else {
                            html += `<div class="sensor-item${exp}" onclick="toggleExpand('dist')">
                                <div class="sensor-value">---</div>
                                <div class="sensor-label">Distance</div>
                                <div class="sensor-error">Out of range</div>
                                <div class="sensor-graph"><canvas id="graph-dist"></canvas></div>
                            </div>`;
                        }
                    } else {
                        html += `<div class="sensor-item">
                            <div class="sensor-value">---</div>
                            <div class="sensor-label">Distance</div>
                            <div class="sensor-error">VL53L0X not found</div>
                        </div>`;
                    }
                    
                    // Temperature, Humidity, Pressure
                    if (d.bme_ok) {
                        const expT = expanded === 'temp' ? ' expanded' : '';
                        const expH = expanded === 'hum' ? ' expanded' : '';
                        const expP = expanded === 'pres' ? ' expanded' : '';
                        html += `<div class="sensor-item${expT}" onclick="toggleExpand('temp')">
                            <div class="sensor-value">${d.temp.toFixed(1)}<span class="sensor-unit">°C</span></div>
                            <div class="sensor-label">Temperature</div>
                            <div class="sensor-graph"><canvas id="graph-temp"></canvas></div>
                        </div>`;
                        html += `<div class="sensor-item${expH}" onclick="toggleExpand('hum')">
                            <div class="sensor-value">${d.hum.toFixed(0)}<span class="sensor-unit">%</span></div>
                            <div class="sensor-label">Humidity</div>
                            <div class="sensor-graph"><canvas id="graph-hum"></canvas></div>
                        </div>`;
                        html += `<div class="sensor-item${expP}" onclick="toggleExpand('pres')">
                            <div class="sensor-value">${d.pres.toFixed(0)}<span class="sensor-unit">hPa</span></div>
                            <div class="sensor-label">Pressure</div>
                            <div class="sensor-graph"><canvas id="graph-pres"></canvas></div>
                        </div>`;
                    } else {
                        html += `<div class="sensor-item">
                            <div class="sensor-value">---</div>
                            <div class="sensor-label">Environment</div>
                            <div class="sensor-error">BME280 not found</div>
                        </div>`;
                    }
                    
                    document.getElementById('sensor-grid').innerHTML = html;
                    
                    // Draw graphs after DOM update
                    setTimeout(() => {
                        if (expanded === 'dist') drawGraph('graph-dist', history.dist, 'rgba(0,212,170,1)');
                        if (expanded === 'temp') drawGraph('graph-temp', history.temp, 'rgba(255,100,100,1)');
                        if (expanded === 'hum') drawGraph('graph-hum', history.hum, 'rgba(100,150,255,1)');
                        if (expanded === 'pres') drawGraph('graph-pres', history.pres, 'rgba(200,150,255,1)');
                    }, 10);
                })
                .catch(() => {
                    document.getElementById('status-chip').textContent = 'Offline';
                });
        }
        
        function scanI2C() {
            const results = document.getElementById('i2c-results');
            results.style.display = 'block';
            results.innerHTML = 'Scanning...';
            fetch('/scan')
                .then(r => r.json())
                .then(d => {
                    if (d.devices.length === 0) {
                        results.innerHTML = 'No devices found';
                    } else {
                        results.innerHTML = d.devices.map(a => `<span class="i2c-chip">${a}</span>`).join('');
                    }
                });
        }
        
        function sendText() { fetch('/display?text=' + encodeURIComponent(document.getElementById('custom-text').value)); }
        function clearText() { document.getElementById('custom-text').value = ''; fetch('/display?text='); }
        function setLed() { fetch('/led?color=' + document.getElementById('led-color').value.substring(1)); }
        function ledOff() { fetch('/led?color=000000'); }
        function setPreset(c) { document.getElementById('led-color').value = '#' + c; fetch('/led?color=' + c); }
        function resetSensors() { fetch('/reset?sensor=all').then(() => updateSensors()); }
        function saveLedMode() { fetch('/settings?led_mode=' + document.getElementById('led-mode').value); }
        
        setInterval(updateSensors, 100);  // 100ms refresh for fast updates
        updateSensors();
    </script>
</body>
</html>
)rawliteral";

// I2C Scanner function
String scanI2CDevices() {
    String json = "{\"devices\":[";
    bool first = true;
    
    for (uint8_t addr = 1; addr < 127; addr++) {
        Wire.beginTransmission(addr);
        if (Wire.endTransmission() == 0) {
            if (!first) json += ",";
            json += "\"0x";
            if (addr < 16) json += "0";
            json += String(addr, HEX);
            json += "\"";
            first = false;
        }
    }
    json += "]}";
    return json;
}

void setupWiFi() {
    if (displayAvailable) {
        display.clearDisplay();
        display.setTextSize(1);
        display.setTextColor(SSD1306_WHITE);
        display.setCursor(0, 0);
        display.println("Connecting WiFi...");
        display.println(WIFI_SSID);
        display.display();
    }
    
    Serial.print("Connecting to WiFi: ");
    Serial.println(WIFI_SSID);
    
    WiFi.disconnect(true);
    delay(500);
    WiFi.mode(WIFI_STA);
    delay(100);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    
    unsigned long startTime = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - startTime < WIFI_TIMEOUT_MS) {
        delay(500);
        Serial.print(".");
    }
    
    if (WiFi.status() == WL_CONNECTED) {
        Serial.println("\nWiFi Connected!");
        Serial.print("IP: ");
        Serial.println(WiFi.localIP());
        
        if (displayAvailable) {
            display.clearDisplay();
            display.setTextSize(1);
            display.setCursor(0, 0);
            display.println("WiFi Connected!");
            display.setCursor(0, 24);
            display.println("IP:");
            display.setTextSize(2);
            display.setCursor(0, 36);
            display.println(WiFi.localIP());
            display.display();
        }
    } else {
        Serial.println("\nWiFi failed! Starting AP...");
        
        WiFi.disconnect(true);
        delay(100);
        WiFi.mode(WIFI_OFF);
        delay(100);
        WiFi.mode(WIFI_AP);
        delay(100);
        
        bool apStarted = WiFi.softAP(AP_SSID, AP_PASS);
        delay(500);
        
        Serial.print("AP Started: ");
        Serial.println(apStarted ? "Yes" : "No");
        Serial.print("AP IP: ");
        Serial.println(WiFi.softAPIP());
        
        if (displayAvailable) {
            display.clearDisplay();
            display.setTextSize(1);
            display.setCursor(0, 0);
            display.println("AP Mode Active");
            display.setCursor(0, 16);
            display.print("SSID: ");
            display.println(AP_SSID);
            display.setTextSize(2);
            display.setCursor(0, 36);
            display.println(WiFi.softAPIP());
            display.display();
        }
    }
    delay(2000);
}

void handleRoot() {
    server.send_P(200, "text/html", index_html);
}

void handleScan() {
    String json = scanI2CDevices();
    display.clearDisplay();  // Clear display when scanning
    needsRedraw = true;
    server.send(200, "application/json", json);
}

void handleDistance() {
    String json;
    if (distSensorAvailable && lastDistance < 8190) {
        json = "{\"mm\":" + String(lastDistance) + ",\"valid\":true}";
    } else if (!distSensorAvailable) {
        json = "{\"mm\":0,\"valid\":false,\"msg\":\"Sensor not found\"}";
    } else {
        json = "{\"mm\":0,\"valid\":false,\"msg\":\"Out of range\"}";
    }
    server.send(200, "application/json", json);
}

void handleDisplay() {
    if (server.hasArg("text")) {
        customText = server.arg("text");
        showCustomText = customText.length() > 0;
    } else {
        customText = "";
        showCustomText = false;
    }
    server.send(200, "text/plain", "OK");
}

void handleLed() {
    if (server.hasArg("color")) {
        String color = server.arg("color");
        // Parse hex color (RRGGBB)
        if (color.length() >= 6) {
            ledR = strtol(color.substring(0, 2).c_str(), NULL, 16);
            ledG = strtol(color.substring(2, 4).c_str(), NULL, 16);
            ledB = strtol(color.substring(4, 6).c_str(), NULL, 16);
            ledOn = (ledR > 0 || ledG > 0 || ledB > 0);
            
            // Use rgbLedWrite for WS2812 (on ESP32-C6 Arduino 3.0+)
            rgbLedWrite(LED_PIN, ledR, ledG, ledB);
            
            Serial.printf("LED set to R:%d G:%d B:%d\n", ledR, ledG, ledB);
        }
    }
    server.send(200, "text/plain", "OK");
}

void handleSensors() {
    String json = "{";
    json += "\"dist_available\":" + String(distSensorAvailable ? "true" : "false") + ",";
    json += "\"dist_ok\":" + String(distSensorAvailable && lastDistance < 8190 ? "true" : "false") + ",";
    json += "\"dist\":" + String(lastDistance) + ",";
    json += "\"bme_ok\":" + String(bmeAvailable ? "true" : "false") + ",";
    json += "\"temp\":" + String(temperature, 1) + ",";
    json += "\"hum\":" + String(humidity, 1) + ",";
    json += "\"pres\":" + String(pressure, 1) + ",";
    json += "\"led_mode\":" + String(statusLedMode);
    json += "}";
    server.send(200, "application/json", json);
}

void handleSettings() {
    if (server.hasArg("led_mode")) {
        statusLedMode = server.arg("led_mode").toInt();
        // Save to flash
        prefs.begin("settings", false);
        prefs.putInt("led_mode", statusLedMode);
        prefs.end();
        Serial.printf("LED mode saved: %d\n", statusLedMode);
    }
    server.send(200, "text/plain", "OK");
}

void handleResetSensor() {
    String sensor = server.arg("sensor");
    String result = "{\"success\":true,\"message\":\"";
    
    if (sensor == "vl53" || sensor == "all") {
        // Reinitialize VL53L0X in high speed mode
        distSensor.setTimeout(500);
        if (distSensor.init()) {
            distSensorAvailable = true;
            distSensor.setSignalRateLimit(0.25);
            distSensor.setVcselPulsePeriod(VL53L0X::VcselPeriodPreRange, 14);
            distSensor.setVcselPulsePeriod(VL53L0X::VcselPeriodFinalRange, 10);
            distSensor.setMeasurementTimingBudget(33000);
            distSensor.startContinuous(20);
            result += "VL53L0X OK ";
            Serial.println("VL53L0X reinitialized (high speed)");
        } else {
            distSensorAvailable = false;
            result += "VL53L0X fail ";
        }
    }
    
    if (sensor == "bme" || sensor == "all") {
        // Reinitialize BME280
        if (bme.begin(0x76) || bme.begin(0x77)) {
            bmeAvailable = true;
            result += "BME280 OK";
            Serial.println("BME280 reinitialized");
        } else {
            bmeAvailable = false;
            result += "BME280 fail";
        }
    }
    
    result += "\"}";
    display.clearDisplay();  // Clear display on reset
    needsRedraw = true;  // Force display update
    server.send(200, "application/json", result);
}

void setupWebServer() {
    server.on("/", handleRoot);
    server.on("/scan", handleScan);
    server.on("/distance", handleDistance);
    server.on("/display", handleDisplay);
    server.on("/led", handleLed);
    server.on("/sensors", handleSensors);
    server.on("/reset", handleResetSensor);
    server.on("/settings", handleSettings);
    
    server.begin();
    Serial.println("Web server started on port 80");
}

void updateDisplay() {
    if (!displayAvailable) return;
    
    // Check if values changed - only redraw if needed
    bool distChanged = (lastDistance != prevDistance);
    bool tempChanged = (abs(temperature - prevTemp) > 0.1);
    bool humChanged = (abs(humidity - prevHum) > 0.5);
    bool presChanged = (abs(pressure - prevPres) > 0.5);
    bool textChanged = (customText != prevCustomText);
    
    if (!needsRedraw && !distChanged && !tempChanged && !humChanged && !presChanged && !textChanged) {
        return;  // No changes, skip redraw to prevent flicker
    }
    
    // Save current values
    prevDistance = lastDistance;
    prevTemp = temperature;
    prevHum = humidity;
    prevPres = pressure;
    prevCustomText = customText;
    
    display.clearDisplay();
    display.setTextColor(SSD1306_WHITE);
    
    // Handle custom text display
    if (showCustomText) {
        needsRedraw = false;
        int len = customText.length();
        
        if (len <= 10) {
            display.setTextSize(2);
            int16_t x = (128 - (len * 12)) / 2;
            display.setCursor(x > 0 ? x : 0, 24);
            display.print(customText);
        } else {
            display.setTextSize(1);
            // Word wrap for longer text
            display.setCursor(0, 0);
            display.print(customText);
        }
        display.display();
        return;
    }
    
    char buf[24];
    int lineHeight = 16;  // Height per row
    int currentY = 0;
    int rowCount = 0;
    
    // Count how many sensors we have
    int sensorCount = 0;
    if (distSensorAvailable) sensorCount++;
    if (bmeAvailable) sensorCount += 3;  // Temp, Pressure, Humidity
    
    // Calculate spacing based on available sensors
    if (sensorCount > 0) {
        lineHeight = 64 / sensorCount;
        if (lineHeight > 16) lineHeight = 16;
    }
    
    // === Draw sensor values with boxed layout ===
    display.setTextSize(1);
    
    // Temperature (if BME available)
    if (bmeAvailable) {
        sprintf(buf, "Temp: %.0f C", temperature);
        int textWidth = strlen(buf) * 6;
        display.setCursor((128 - textWidth) / 2, currentY + 4);
        display.print(buf);
        currentY += lineHeight;
        display.drawLine(0, currentY - 1, 127, currentY - 1, SSD1306_WHITE);
    }
    
    // Pressure (if BME available)
    if (bmeAvailable) {
        sprintf(buf, "Pressure: %.0fhPa", pressure);
        int textWidth = strlen(buf) * 6;
        display.setCursor((128 - textWidth) / 2, currentY + 4);
        display.print(buf);
        currentY += lineHeight;
        display.drawLine(0, currentY - 1, 127, currentY - 1, SSD1306_WHITE);
    }
    
    // Distance (if sensor available)
    if (distSensorAvailable) {
        if (lastDistance < 8190) {
            if (lastDistance >= 1000) {
                sprintf(buf, "Distance: %dm", lastDistance / 1000);
            } else {
                sprintf(buf, "Distance: %dmm", lastDistance);
            }
        } else {
            sprintf(buf, "Distance: ---");
        }
        int textWidth = strlen(buf) * 6;
        display.setCursor((128 - textWidth) / 2, currentY + 4);
        display.print(buf);
        currentY += lineHeight;
        display.drawLine(0, currentY - 1, 127, currentY - 1, SSD1306_WHITE);
    }
    
    // Humidity (if BME available)
    if (bmeAvailable) {
        sprintf(buf, "Humidity: %.0f%%", humidity);
        int textWidth = strlen(buf) * 6;
        display.setCursor((128 - textWidth) / 2, currentY + 4);
        display.print(buf);
    }
    
    // Status messages for missing sensors
    if (!distSensorAvailable && !bmeAvailable) {
        display.setTextSize(1);
        display.setCursor(10, 16);
        display.print("No sensors found");
        display.setCursor(20, 32);
        display.print("Web UI at:");
        display.setTextSize(1);
        if (WiFi.status() == WL_CONNECTED) {
            String ip = WiFi.localIP().toString();
            display.setCursor((128 - ip.length() * 6) / 2, 48);
            display.print(ip);
        } else {
            String ip = WiFi.softAPIP().toString();
            display.setCursor((128 - ip.length() * 6) / 2, 48);
            display.print(ip);
        }
    } else {
        // Show missing sensor at bottom in small text
        if (!distSensorAvailable) {
            display.setTextSize(1);
            display.setCursor(10, 56);
            display.print("VL53L0X unavailable");
        }
        if (!bmeAvailable) {
            display.setTextSize(1);
            display.setCursor(10, 56);
            display.print("BME280 unavailable");
        }
    }
    
    display.display();
    needsRedraw = false;
}

void setup() {
    Serial.begin(115200);
    delay(2000);
    Serial.println("\n=== ESP32-C6 Debug Console ===");
    
    // Initialize I2C
    Wire.begin(I2C_SDA, I2C_SCL);
    Wire.setClock(100000);
    delay(100);
    
    // Setup WiFi FIRST
    setupWiFi();
    
    // Note: I2C scan removed from boot - it can hang with some sensors
    // Use the web UI /scan endpoint instead after boot
    
    // Initialize display with Adafruit SSD1306
    Serial.println("Initializing display...");
    if (display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS)) {
        displayAvailable = true;
        display.clearDisplay();
        display.setTextSize(1);
        display.setTextColor(SSD1306_WHITE);
        display.setCursor(0, 0);
        display.println("Starting...");
        display.display();
        Serial.println("Display initialized (Adafruit SSD1306)");
    } else {
        displayAvailable = false;
        Serial.println("SSD1306 allocation failed!");
    }
    
    // Try to initialize VL53L0X with LONG RANGE mode
    Serial.println("Initializing VL53L0X...");
    distSensor.setTimeout(500);
    if (distSensor.init()) {
        distSensorAvailable = true;
        // High speed mode (reduced accuracy but faster updates)
        distSensor.setSignalRateLimit(0.25);  // Default limit for speed
        distSensor.setVcselPulsePeriod(VL53L0X::VcselPeriodPreRange, 14);
        distSensor.setVcselPulsePeriod(VL53L0X::VcselPeriodFinalRange, 10);
        distSensor.setMeasurementTimingBudget(33000);  // 33ms for max speed (~30Hz)
        distSensor.startContinuous(20);  // 20ms interval
        Serial.println("VL53L0X initialized (high speed mode)");
    } else {
        distSensorAvailable = false;
        Serial.println("VL53L0X not found");
    }
    
    // Try to initialize BME280
    Serial.println("Initializing BME280...");
    if (bme.begin(0x76) || bme.begin(0x77)) {
        bmeAvailable = true;
        Serial.println("BME280 initialized");
    } else {
        bmeAvailable = false;
        Serial.println("BME280 not found");
    }
    
    // Setup Web Server
    Serial.println("Starting web server...");
    setupWebServer();
    
    // Setup status LED
    pinMode(STATUS_LED, OUTPUT);
    digitalWrite(STATUS_LED, LOW);
    
    // Load saved settings from flash
    prefs.begin("settings", true);  // Read-only
    statusLedMode = prefs.getInt("led_mode", 1);  // Default: always on
    prefs.end();
    Serial.printf("Loaded LED mode: %d\n", statusLedMode);
    
    // Clear "Starting..." and prepare for sensor display
    display.clearDisplay();
    display.display();
    needsRedraw = true;
    
    Serial.println("Setup complete!");
}

void loop() {
    server.handleClient();
    
    // Read distance sensor
    // Read distance sensor with smoothing
    if (distSensorAvailable) {
        uint16_t rawDist = distSensor.readRangeContinuousMillimeters();
        if (distSensor.timeoutOccurred() || rawDist >= 8190) {
            lastDistance = 8191;
            smoothedDistVal = 0; // Reset smoothing on error/out of range
        } else {
            // Apply EMA filter (Alpha = 0.1 for smooth output)
            if (smoothedDistVal == 0) {
                smoothedDistVal = rawDist; // Initialize
            } else {
                smoothedDistVal = (0.1 * rawDist) + (0.9 * smoothedDistVal);
            }
            lastDistance = (uint16_t)smoothedDistVal;
        }
    }
    
    // Read BME280
    if (bmeAvailable) {
        temperature = bme.readTemperature();
        humidity = bme.readHumidity();
        pressure = bme.readPressure() / 100.0F;  // Convert to hPa
    }
    
    // Status LED animation based on mode
    // Modes: 0=off, 1=always, 2=breath_slow, 3=breath_fast, 4=blink_slow, 5=blink_med, 6=blink_fast
    unsigned long now = millis();
    int interval;
    
    switch (statusLedMode) {
        case 0:  // Off
            analogWrite(STATUS_LED, 0);
            break;
        case 1:  // Always on
            analogWrite(STATUS_LED, 255);
            break;
        case 2:  // Breathe slow (4 sec cycle)
        case 3:  // Breathe fast (1 sec cycle)
            interval = (statusLedMode == 2) ? 15 : 4;
            if (now - lastStatusUpdate > interval) {
                lastStatusUpdate = now;
                breathValue += breathDir * 3;
                if (breathValue >= 255) { breathValue = 255; breathDir = -1; }
                if (breathValue <= 0) { breathValue = 0; breathDir = 1; }
                analogWrite(STATUS_LED, breathValue);
            }
            break;
        case 4:  // Blink slow (2 sec)
        case 5:  // Blink medium (500ms)
        case 6:  // Blink fast (100ms)
            interval = (statusLedMode == 4) ? 2000 : (statusLedMode == 5) ? 500 : 100;
            if (now - lastStatusUpdate > interval) {
                lastStatusUpdate = now;
                breathValue = (breathValue == 0) ? 255 : 0;
                analogWrite(STATUS_LED, breathValue);
            }
            break;
    }
    
    updateDisplay();
    delay(10);  // Faster loop for smooth LED animations
}


