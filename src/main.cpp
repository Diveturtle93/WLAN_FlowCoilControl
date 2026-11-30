#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include "secrets.h"

#if defined(DEVICE_ROLE_BUTTON) == defined(DEVICE_ROLE_FLOW_COIL)
#error "Select exactly one device role in platformio.ini"
#endif

namespace {

#if defined(DEVICE_ROLE_BUTTON)
constexpr char deviceName[] = "esp01-button";
constexpr uint8_t buttonPin = 2;
#else
constexpr char deviceName[] = "esp01-flow-coil";
constexpr uint8_t flowPin = 0;
constexpr uint8_t coilPin = 2;
constexpr uint8_t buttonPin = 3;
#endif

constexpr uint32_t buttonDebounceMs = 30;
constexpr uint32_t wifiRetryMs = 15000;
constexpr uint32_t coilRestartDelayMs = 60000;

ESP8266WebServer server(80);
const char indexHtml[] PROGMEM = R"rawliteral(
<!doctype html>
<html lang="de">
<head>
  <meta charset="utf-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>ESP-01S Status</title>
  <style>
    body{font:16px system-ui,sans-serif;max-width:620px;margin:2rem auto;padding:0 1rem;background:#f3f6f8;color:#17212b}
    h1{font-size:1.5rem}.card{background:white;border:1px solid #d5dde3;border-radius:10px;padding:1rem;margin:1rem 0}
    .value{font-size:1.5rem;font-weight:650}.muted{color:#596975}
    button{font:inherit;padding:.65rem 1rem;margin:.5rem .4rem .2rem 0;border:0;border-radius:6px;background:#1769aa;color:white}
    button.off{background:#46545f}button:disabled{opacity:.55}
    input{font:inherit;width:100%;max-width:12rem;box-sizing:border-box;padding:.55rem;margin:.35rem 0 .5rem}
  </style>
</head>
<body>
  <h1>ESP-01S Status</h1>
  <p id="connection" class="muted">Verbinde...</p>
  <section id="buttonCard" class="card" hidden>
    <h2>Taster</h2><div id="buttonValue" class="value">—</div>
  </section>
  <section id="flowCard" class="card" hidden>
    <h2>Durchflusssensor</h2><div id="flowValue" class="value">— Hz</div>
  </section>
  <section id="valveCard" class="card" hidden>
    <h2>Magnetventil</h2><div id="valveValue" class="value">—</div>
    <label for="duration">Einschaltdauer (Sekunden)</label>
    <input id="duration" type="number" min="1" max="60" value="60" step="1" inputmode="numeric">
    <button id="onButton" type="button">Magnetventil an</button>
    <button id="offButton" class="off" type="button">Magnetventil aus</button>
    <p id="reply" class="muted" aria-live="polite"></p>
  </section>
  <script>
    const connection = document.getElementById('connection');
    const reply = document.getElementById('reply');
    async function refresh() {
      try {
        const response = await fetch('/status', {cache: 'no-store'});
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const text = await response.text();
        const data = Object.fromEntries(
          text.split('\n')
            .map(line => line.split('=', 2))
            .filter(parts => parts.length === 2)
        );
        connection.textContent = data.device + ' · ' + data.ip +
          (data.staticIpConfigured === 'nein' ? ' · Feste IP fehlgeschlagen' : '');
        if ('buttonPressed' in data) {
          document.getElementById('buttonCard').hidden = false;
          document.getElementById('buttonValue').textContent =
            data.buttonPressed === 'ja' ? 'Ja' : 'Nein';
        }
        if (data.flowFrequencyHz) {
          document.getElementById('flowCard').hidden = false;
          document.getElementById('flowValue').textContent = data.flowFrequencyHz;
        }
        if ('coilOn' in data) {
          document.getElementById('valveCard').hidden = false;
          document.getElementById('valveValue').textContent =
            data.coilOn === 'ja'
              ? 'On' + (Number(data.coilRemainingSeconds) > 0
                ? ' · ' + data.coilRemainingSeconds + ' s verbleibend'
                : '')
              : 'Off' + (Number(data.coilRestartRemainingSeconds) > 0
                ? ' · Neustart gesperrt fuer ' + data.coilRestartRemainingSeconds + ' s'
                : '');
          document.getElementById('onButton').disabled =
            Number(data.coilRestartRemainingSeconds) > 0;
        }
      } catch (error) {
        connection.textContent = 'Verbindung zum ESP fehlgeschlagen';
      }
    }
    async function command(state) {
      document.getElementById('onButton').disabled = true;
      document.getElementById('offButton').disabled = true;
      try {
        const durationInput = document.getElementById('duration');
        const duration = Number(durationInput.value);
        if (state === 'on' && (!Number.isInteger(duration) || duration < 1 || duration > 60)) {
          throw new Error('Dauer muss zwischen 1 und 60 Sekunden liegen');
        }
        const url = '/setcoil?state=' + state +
          (state === 'on' ? '&seconds=' + encodeURIComponent(duration) : '');
        const response = await fetch(url);
        const message = await response.text();
        if (!response.ok) throw new Error(message);
        reply.textContent = message;
        await refresh();
      } catch (error) {
        reply.textContent = 'Befehl fehlgeschlagen: ' + error.message;
      } finally {
        document.getElementById('onButton').disabled = false;
        document.getElementById('offButton').disabled = false;
      }
    }
    document.getElementById('onButton').addEventListener('click', () => command('on'));
    document.getElementById('offButton').addEventListener('click', () => command('off'));
    refresh();
    setInterval(refresh, 1000);
  </script>
</body>
</html>
)rawliteral";

#if defined(DEVICE_ROLE_FLOW_COIL)
volatile uint32_t flowPulses = 0;
float flowFrequencyHz = 0.0f;
uint32_t lastRateUpdate = 0;
uint32_t lastRatePulseCount = 0;
#endif
uint32_t lastWifiAttempt = 0;
bool staticIpConfigured = false;
uint32_t lastButtonChange = 0;
bool lastButtonReading = HIGH;
bool buttonPressed = false;

#if defined(DEVICE_ROLE_FLOW_COIL)
void IRAM_ATTR countFlowPulse() {
  ++flowPulses;
}

uint32_t pulseCountSnapshot() {
  noInterrupts();
  const uint32_t count = flowPulses;
  interrupts();
  return count;
}

void updateFlowRate() {
  const uint32_t now = millis();
  const uint32_t elapsed = now - lastRateUpdate;
  if (elapsed < 1000) {
    return;
  }

  const uint32_t count = pulseCountSnapshot();
  flowFrequencyHz = (count - lastRatePulseCount) * 1000.0f / elapsed;
  lastRatePulseCount = count;
  lastRateUpdate = now;
}

bool coilIsOn() {
  return digitalRead(coilPin) == HIGH;
}

bool coilTimerActive = false;
uint32_t coilOffAtMs = 0;
bool coilRestartLocked = false;
uint32_t coilRestartAllowedAtMs = 0;

void setCoil(bool on) {
  digitalWrite(coilPin, on ? HIGH : LOW);
}

void startCoilTimer(uint32_t seconds) {
  setCoil(true);
  coilTimerActive = true;
  coilOffAtMs = millis() + seconds * 1000UL;
}

void stopCoilTimer() {
  coilTimerActive = false;
  coilOffAtMs = 0;
  setCoil(false);
  coilRestartLocked = true;
  coilRestartAllowedAtMs = millis() + coilRestartDelayMs;
}

uint32_t coilRemainingSeconds() {
  if (!coilTimerActive) {
    return 0;
  }

  const int32_t remainingMs = static_cast<int32_t>(coilOffAtMs - millis());
  if (remainingMs <= 0) {
    return 0;
  }
  return (static_cast<uint32_t>(remainingMs) + 999) / 1000;
}

uint32_t coilRestartRemainingSeconds() {
  if (!coilRestartLocked) {
    return 0;
  }

  const int32_t remainingMs =
      static_cast<int32_t>(coilRestartAllowedAtMs - millis());
  if (remainingMs <= 0) {
    coilRestartLocked = false;
    return 0;
  }
  return (static_cast<uint32_t>(remainingMs) + 999) / 1000;
}

#endif

void handleStatus() {
  String body = String("device=") + deviceName +
      "\nwifi=" + (WiFi.status() == WL_CONNECTED ? "connected" : "disconnected") +
      "\nip=" + WiFi.localIP().toString() +
      "\nstaticIpConfigured=" + (staticIpConfigured ? "ja" : "nein");
  body += String("\nbuttonPressed=") +
      (buttonPressed ? "ja" : "nein");
#if defined(DEVICE_ROLE_FLOW_COIL)
  body += String("\nflowPulses=") + String(pulseCountSnapshot()) +
      "\nflowFrequencyHz=" + String(flowFrequencyHz, 1) + " Hz" +
      "\ncoilOn=" + (coilIsOn() ? "ja" : "nein") +
      "\ncoilTimerActive=" + (coilTimerActive ? "ja" : "nein") +
      "\ncoilRemainingSeconds=" + String(coilRemainingSeconds()) +
      "\ncoilRestartRemainingSeconds=" + String(coilRestartRemainingSeconds());
#endif
  server.send(200, "text/plain; charset=utf-8", body);
}

void handleButtonStatus() {
  server.send(200, "text/plain; charset=utf-8",
              buttonPressed ? "ja" : "nein");
}

#if defined(DEVICE_ROLE_FLOW_COIL)
void handleFlowRate() {
  server.send(200, "text/plain; charset=utf-8",
              String(flowFrequencyHz, 1) + " Hz");
}

void handleSetCoil() {
  String state = server.arg("state");
  state.trim();
  state.toLowerCase();

  if (state == "on") {
    const uint32_t restartRemaining = coilRestartRemainingSeconds();
    if (restartRemaining > 0) {
      server.send(429, "text/plain; charset=utf-8",
                  "Magnetventil gesperrt: erneutes Einschalten erst in " +
                  String(restartRemaining) + " Sekunden");
      return;
    }

    const String secondsArg = server.arg("seconds");
    char *end = nullptr;
    const unsigned long seconds = strtoul(secondsArg.c_str(), &end, 10);
    if (secondsArg.length() == 0 ||
        end == secondsArg.c_str() ||
        *end != '\0' ||
        seconds < 1 ||
        seconds > 60UL) {
      server.send(400, "text/plain; charset=utf-8",
                  "Ungueltiger Wert: seconds muss zwischen 1 und 60 liegen");
      return;
    }
    startCoilTimer(static_cast<uint32_t>(seconds));
  } else if (state == "off") {
    stopCoilTimer();
  } else {
    server.send(400, "text/plain; charset=utf-8",
                "Ungueltiger Wert: state muss on oder off sein");
    return;
  }

  String response = coilIsOn() ? "Magnetventil ein" : "Magnetventil aus";
  if (coilTimerActive) {
    response += " (" + String(coilRemainingSeconds()) + " Sekunden verbleibend)";
  }
  server.send(200, "text/plain; charset=utf-8", response);
}
#endif

void updateButton() {
  const bool reading = digitalRead(buttonPin);
  if (reading != lastButtonReading) {
    lastButtonChange = millis();
    lastButtonReading = reading;
  }

  if (millis() - lastButtonChange >= buttonDebounceMs) {
    buttonPressed = reading == LOW;
  }
}

void maintainWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  if (millis() - lastWifiAttempt >= wifiRetryMs) {
    lastWifiAttempt = millis();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

}  // namespace

void setup() {
#if defined(DEVICE_ROLE_BUTTON)
  pinMode(buttonPin, INPUT_PULLUP);
#else
  digitalWrite(coilPin, LOW);
  pinMode(coilPin, OUTPUT);
  pinMode(flowPin, INPUT_PULLUP);
  pinMode(buttonPin, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(flowPin), countFlowPulse, FALLING);
  lastRateUpdate = millis();
  lastRatePulseCount = pulseCountSnapshot();
  lastButtonReading = digitalRead(buttonPin);
#endif

  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
  WiFi.hostname(deviceName);
  WiFi.setOutputPower(20.5f);
#if defined(DEVICE_ROLE_BUTTON)
  const IPAddress staticIp(192, 168, 1, 3);
#else
  const IPAddress staticIp(192, 168, 1, 4);
#endif
  const IPAddress gateway(192, 168, 1, 1);
  const IPAddress subnet(255, 255, 255, 0);
  staticIpConfigured = WiFi.config(staticIp, gateway, subnet, gateway);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWifiAttempt = millis();

  server.on("/", HTTP_GET, []() {
    server.sendHeader("Cache-Control", "no-store");
    server.send_P(200, "text/html; charset=utf-8", indexHtml);
  });
  auto handleAlive = []() {
    server.send(200, "text/plain", "alive");
  };
  server.on("/isAlive", HTTP_GET, handleAlive);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/button", HTTP_GET, handleButtonStatus);
#if defined(DEVICE_ROLE_FLOW_COIL)
  server.on("/drehzahl", HTTP_GET, handleFlowRate);
  server.on("/setcoil", HTTP_GET, handleSetCoil);
#endif
  server.onNotFound([]() {
    server.send(404, "text/plain; charset=utf-8", "Nicht gefunden");
  });
  server.begin();

}

void loop() {
  server.handleClient();
  updateButton();
#if defined(DEVICE_ROLE_FLOW_COIL)
  updateFlowRate();
  if (coilTimerActive) {
    if (static_cast<int32_t>(coilOffAtMs - millis()) <= 0) {
      stopCoilTimer();
    }
  }
#endif
  maintainWifi();
  yield();
}
