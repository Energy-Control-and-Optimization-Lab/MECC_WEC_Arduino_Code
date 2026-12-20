// RFM95W Receiver
// April 2026

#include <SPI.h>
#include <RH_RF95.h>
#include <WiFi.h>
#include <WebServer.h>

#define LED_BUILTIN 2

#define RFM95_CS   33
#define RFM95_INT  27
#define RFM95_RST  13

#define RF95_FREQ 915.0

const char* ssid     = "ChargingStation";
const char* password = "password123";

RH_RF95 rf95(RFM95_CS, RFM95_INT);
WebServer server(80);

struct TxData {
  float temperature;
  bool  buttonPressed;
  float Vrms;
  float I_ohm;
  float P;
};

TxData latestData;
int rssi = 0;

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <meta charset="UTF-8">
  <title>Charging Station Monitor</title>
  <style>
    body {
      font-family: Arial, sans-serif;
      max-width: 480px;
      margin: 40px auto;
      padding: 0 20px;
      background: #1a1a1a;
      color: #e0e0e0;
    }
    h1 { text-align: center; }
    .tabs { display: flex; gap: 8px; margin-bottom: 16px; }
    .tab {
      flex: 1; padding: 10px; text-align: center;
      background: #2a2a2a; border-radius: 8px;
      cursor: pointer; font-weight: bold; color: #888;
    }
    .tab.active { background: #3a3a3a; color: #e0e0e0; }
    .page { display: none; }
    .page.active { display: block; }
    .card {
      background: #2a2a2a; border-radius: 8px;
      padding: 20px; margin: 16px 0;
    }
    .grid {
      display: grid;
      grid-template-columns: 1fr 1fr 1fr;
      gap: 12px;
    }
    .grid .card { margin: 0; padding: 16px; }
    .grid .value { font-size: 20px; }
    .label { color: #888; font-size: 14px; }
    .value { font-size: 28px; font-weight: bold; margin-top: 4px; }
    .rssi  { font-size: 14px; color: #888; margin-top: 8px; }
    canvas { width: 100%; border-radius: 4px; display: block; }
    .chart-controls {
      display: flex; justify-content: space-between;
      align-items: center; margin-bottom: 8px;
    }
    .chart-controls span { color: #888; font-size: 13px; }
    .clear-btn {
      background: #3a3a3a; color: #e0e0e0; border: none;
      border-radius: 6px; padding: 6px 12px; cursor: pointer; font-size: 13px;
    }
    select {
      background: #3a3a3a; color: #e0e0e0; border: none;
      border-radius: 6px; padding: 8px 10px; font-size: 14px;
      width: 100%; margin-bottom: 12px;
    }
    .stat-row { display: flex; justify-content: space-between; margin-top: 12px; }
    .stat { text-align: center; flex: 1; }
    .stat .s-label { color: #888; font-size: 12px; }
    .stat .s-value { font-size: 18px; font-weight: bold; margin-top: 2px; }
  </style>
</head>
<body>
  <h1>Charging Station Monitor</h1>

  <div class="tabs">
    <div class="tab active" onclick="showTab('live', this)">Live</div>
    <div class="tab"        onclick="showTab('trend', this)">Trending</div>
  </div>

  <div class="page active" id="page-live">
    <div class="card">
      <div class="label">Temperature</div>
      <div class="value" id="temp">--</div>
      <div class="rssi"  id="rssi"></div>
    </div>
    <div class="grid">
      <div class="card">
        <div class="label">Voltage (Vrms)</div>
        <div class="value" id="vrms">--</div>
      </div>
      <div class="card">
        <div class="label">Current</div>
        <div class="value" id="iohm">--</div>
      </div>
      <div class="card">
        <div class="label">Power</div>
        <div class="value" id="power">--</div>
      </div>
    </div>
  </div>

  <div class="page" id="page-trend">
    <div class="card">
      <select id="metric-select" onchange="changeMetric()">
        <option value="temperature">Temperature</option>
        <option value="Vrms">Voltage (Vrms)</option>
        <option value="I_ohm">Current</option>
        <option value="P">Power</option>
      </select>
      <div class="chart-controls">
        <span id="point-count">0 points</span>
        <button class="clear-btn" onclick="clearChart()">Clear</button>
      </div>
      <canvas id="chart" height="200"></canvas>
      <div class="stat-row">
        <div class="stat"><div class="s-label">Min</div><div class="s-value" id="stat-min">--</div></div>
        <div class="stat"><div class="s-label">Max</div><div class="s-value" id="stat-max">--</div></div>
        <div class="stat"><div class="s-label">Avg</div><div class="s-value" id="stat-avg">--</div></div>
      </div>
    </div>
  </div>

  <script>
    var MAX_POINTS = 60;

    var metrics = {
      temperature: { unit: '\u00b0F', color: '#4fc3f7', digits: 1 },
      Vrms:        { unit: ' V',      color: '#ffb74d', digits: 2 },
      I_ohm:       { unit: ' A',      color: '#81c784', digits: 3 },
      P:           { unit: ' W',      color: '#e57373', digits: 2 }
    };

    var history = { temperature: [], Vrms: [], I_ohm: [], P: [] };
    var currentMetric = 'temperature';

    var canvas = document.getElementById('chart');
    var ctx = canvas.getContext('2d');

    function drawChart() {
      var data = history[currentMetric];
      var m = metrics[currentMetric];

      var W = canvas.offsetWidth;
      var H = 200;
      canvas.width  = W;
      canvas.height = H;

      ctx.fillStyle = '#2a2a2a';
      ctx.fillRect(0, 0, W, H);

      if (data.length < 2) {
        ctx.fillStyle = '#888';
        ctx.font = '14px Arial';
        ctx.textAlign = 'center';
        ctx.fillText('Waiting for data...', W/2, H/2);
        return;
      }

      var pad = { top: 10, bottom: 30, left: 55, right: 10 };
      var chartW = W - pad.left - pad.right;
      var chartH = H - pad.top - pad.bottom;

      var minV = Math.min.apply(null, data);
      var maxV = Math.max.apply(null, data);
      var range = maxV - minV || 1;
      minV -= range * 0.1;
      maxV += range * 0.1;
      range = maxV - minV;

      ctx.strokeStyle = '#333';
      ctx.lineWidth = 1;
      for (var g = 0; g <= 4; g++) {
        var gy = pad.top + (g / 4) * chartH;
        ctx.beginPath();
        ctx.moveTo(pad.left, gy);
        ctx.lineTo(pad.left + chartW, gy);
        ctx.stroke();
        var gVal = (maxV - (g / 4) * range).toFixed(m.digits);
        ctx.fillStyle = '#888';
        ctx.font = '11px Arial';
        ctx.textAlign = 'right';
        ctx.fillText(gVal + m.unit, pad.left - 4, gy + 4);
      }

      ctx.strokeStyle = m.color;
      ctx.lineWidth = 2;
      ctx.beginPath();
      for (var i = 0; i < data.length; i++) {
        var x = pad.left + (i / (MAX_POINTS - 1)) * chartW;
        var y = pad.top + (1 - (data[i] - minV) / range) * chartH;
        if (i === 0) ctx.moveTo(x, y);
        else         ctx.lineTo(x, y);
      }
      ctx.stroke();

      ctx.lineTo(pad.left + ((data.length-1) / (MAX_POINTS-1)) * chartW, pad.top + chartH);
      ctx.lineTo(pad.left, pad.top + chartH);
      ctx.closePath();
      ctx.fillStyle = 'rgba(255,255,255,0.05)';
      ctx.fill();
    }

    function updateStats() {
      var data = history[currentMetric];
      var m = metrics[currentMetric];
      if (data.length === 0) {
        document.getElementById('stat-min').textContent = '--';
        document.getElementById('stat-max').textContent = '--';
        document.getElementById('stat-avg').textContent = '--';
        document.getElementById('point-count').textContent = '0 points';
        return;
      }
      var min = Math.min.apply(null, data).toFixed(m.digits);
      var max = Math.max.apply(null, data).toFixed(m.digits);
      var sum = data.reduce(function(a,b){ return a+b; }, 0);
      var avg = (sum / data.length).toFixed(m.digits);
      document.getElementById('stat-min').textContent = min + m.unit;
      document.getElementById('stat-max').textContent = max + m.unit;
      document.getElementById('stat-avg').textContent = avg + m.unit;
      document.getElementById('point-count').textContent = data.length + ' points';
    }

    function clearChart() {
      history[currentMetric] = [];
      drawChart();
      updateStats();
    }

    function changeMetric() {
      currentMetric = document.getElementById('metric-select').value;
      drawChart();
      updateStats();
    }

    function showTab(name, el) {
      var tabs  = document.querySelectorAll('.tab');
      var pages = document.querySelectorAll('.page');
      for (var i = 0; i < tabs.length;  i++) tabs[i].classList.remove('active');
      for (var i = 0; i < pages.length; i++) pages[i].classList.remove('active');
      document.getElementById('page-' + name).classList.add('active');
      el.classList.add('active');
    }

    function update() {
      var xhr = new XMLHttpRequest();
      xhr.open('GET', '/data', true);
      xhr.onload = function() {
        if (xhr.status === 200) {
          try {
            var d = JSON.parse(xhr.responseText);
            document.getElementById('temp').textContent  = parseFloat(d.temperature).toFixed(2) + ' \u00b0F';
            document.getElementById('vrms').textContent  = parseFloat(d.Vrms).toFixed(2) + ' V';
            document.getElementById('iohm').textContent  = parseFloat(d.I_ohm).toFixed(3) + ' A';
            document.getElementById('power').textContent = parseFloat(d.P).toFixed(2) + ' W';
            document.getElementById('rssi').textContent  = 'RSSI: ' + d.rssi + ' dBm';

            history.temperature.push(parseFloat(d.temperature));
            history.Vrms.push(parseFloat(d.Vrms));
            history.I_ohm.push(parseFloat(d.I_ohm));
            history.P.push(parseFloat(d.P));
            for (var k in history) {
              if (history[k].length > MAX_POINTS) history[k].shift();
            }

            drawChart();
            updateStats();
          } catch(e) {}
        }
      };
      xhr.send();
    }

    setInterval(update, 500);
    update();
  </script>
</body>
</html>
)rawliteral";

void handleRoot() {
  server.send_P(200, "text/html", webpage);
}

void handleData() {
  String json = "{";
  json += "\"temperature\":" + String(latestData.temperature, 2);
  json += ",\"Vrms\":"  + String(latestData.Vrms,  3);
  json += ",\"I_ohm\":" + String(latestData.I_ohm, 4);
  json += ",\"P\":"     + String(latestData.P,     3);
  json += ",\"rssi\":"  + String(rssi);
  json += "}";
  server.send(200, "application/json", json);
}

void setup() {
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(RFM95_RST, OUTPUT);
  digitalWrite(RFM95_RST, HIGH);

  Serial.begin(115200);
  while (!Serial) delay(1);
  delay(100);

  WiFi.softAP(ssid, password);
  Serial.print("AP started. IP address: ");
  Serial.println(WiFi.softAPIP());

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();
  Serial.println("Web server started");

  digitalWrite(RFM95_RST, LOW);
  delay(10);
  digitalWrite(RFM95_RST, HIGH);
  delay(10);

  while (!rf95.init()) {
    Serial.println("LoRa radio init failed");
    while (1);
  }
  Serial.println("LoRa radio init OK!");

  if (!rf95.setFrequency(RF95_FREQ)) {
    Serial.println("setFrequency failed");
    while (1);
  }
  Serial.print("Set Freq to: "); Serial.println(RF95_FREQ);

  rf95.setTxPower(23, false);
}

void loop() {
  server.handleClient();

  if (rf95.available()) {
    uint8_t buf[RH_RF95_MAX_MESSAGE_LEN];
    uint8_t len = sizeof(buf);

    if (rf95.recv(buf, &len)) {
      if (len == sizeof(TxData)) {
        memcpy(&latestData, buf, sizeof(latestData));
        rssi = rf95.lastRssi();

        digitalWrite(LED_BUILTIN, latestData.buttonPressed);

        Serial.print("Temp: ");   Serial.print(latestData.temperature, 2);
        Serial.print(" F  Btn: "); Serial.print(latestData.buttonPressed);
        Serial.print("  Vrms: "); Serial.print(latestData.Vrms, 3);
        Serial.print("  I_ohm: ");Serial.print(latestData.I_ohm, 3);
        Serial.print("  P: ");    Serial.println(latestData.P, 4);
      } else {
        Serial.print("Unexpected packet size: ");
        Serial.println(len);
      }
    }
  }
}