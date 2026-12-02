//----------------------------------------------------------------------
// Titel	:	main.cpp
//----------------------------------------------------------------------
// Sprache	:	C++
// Datum	:	01.12.2026
// Autor	:	Diveturtle93
// Projekt	:	WLAN_FlowCoilControl
// Quelle	:
//----------------------------------------------------------------------

// Einfuegen der eigenen Include-Dateien
//----------------------------------------------------------------------
#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#if defined(DEVICE_ROLE_FLOW_COIL)
#include <osapi.h>
#endif

#include "secrets.h"
//----------------------------------------------------------------------

// Konfigurationspruefung
//----------------------------------------------------------------------
#if defined(DEVICE_ROLE_BUTTON) == defined(DEVICE_ROLE_FLOW_COIL)
#error "Select exactly one device role in platformio.ini"
#endif
//----------------------------------------------------------------------

namespace
{
	// Konstanten definieren
	//----------------------------------------------------------------------
#if defined(DEVICE_ROLE_BUTTON)
	constexpr char deviceName[] = "esp01-button";
	constexpr uint8_t buttonPin = 0;
	constexpr uint8_t staticIpLastOctet = 3;
#else
	constexpr char deviceName[] = "esp01-flow-coil";
	constexpr uint8_t flowPin = 2;
	constexpr uint8_t coilPin = 0;
	constexpr uint8_t buttonPin = 3;
	constexpr uint8_t staticIpLastOctet = 4;
#endif

	constexpr uint32_t BUTTON_DEBOUNCE_MS = 30;
	constexpr uint32_t WIFI_RETRY_MS = 15000;
	constexpr uint32_t COIL_RESTART_DELAY_MS = 60000;
	constexpr uint32_t COIL_MAX_ON_SECONDS = 60;
	constexpr uint32_t COIL_RANDOM_MIN_SECONDS = 1;
	constexpr uint32_t COIL_RANDOM_MAX_SECONDS = 300;
	constexpr float COIL_RANDOM_FACTOR_MIN = 0.5f;
	constexpr float COIL_RANDOM_FACTOR_MAX = 4.0f;
	//----------------------------------------------------------------------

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
    <h2>Durchflusssensor</h2>
    <div id="flowValue" class="value">— Hz</div>
    <div id="flowAverage" class="muted">Mittelwert (60 s): — Hz</div>
    <div id="flowMinMax" class="muted">Minimum: — Hz · Maximum: — Hz</div>
  </section>
  <section id="valveCard" class="card" hidden>
    <h2>Magnetventil</h2><div id="valveValue" class="value">—</div>
    <label for="duration">Einschaltdauer (Sekunden)</label>
    <input id="duration" type="number" min="1" max="60" value="60" step="1" inputmode="numeric">
    <label for="randomFactor">Zufallsfaktor (0,5–4; 1 = neutral)</label>
    <input id="randomFactor" type="number" min="0.5" max="4" value="1" step="0.1" inputmode="decimal">
    <button id="onButton" type="button">Magnetventil an</button>
    <button id="randomButton" type="button">Zufallsmodus starten</button>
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
          document.getElementById('flowAverage').textContent =
            'Mittelwert (60 s): ' + data.flowFrequencyAverageHz;
          document.getElementById('flowMinMax').textContent =
            'Minimum: ' + data.flowFrequencyMinHz + ' · Maximum: ' + data.flowFrequencyMaxHz;
        }
        if ('coilOn' in data) {
          document.getElementById('valveCard').hidden = false;
          const randomActive = data.coilRandomActive === 'ja';
          document.getElementById('valveValue').textContent =
            data.coilOn === 'ja'
              ? 'On' + (Number(data.coilRemainingSeconds) > 0
                ? ' · ' + data.coilRemainingSeconds + ' s verbleibend'
                : '')
              : 'Off' + (Number(data.coilRestartRemainingSeconds) > 0
                ? ' · Neustart gesperrt fuer ' + data.coilRestartRemainingSeconds + ' s'
                : '');
          if (randomActive) {
            document.getElementById('valveValue').textContent +=
              ' · Zufallsmodus (Faktor ' + data.coilRandomFactor + ')' +
              (Number(data.coilRandomRemainingSeconds) > 0
                ? ' · naechster Start in ' + data.coilRandomRemainingSeconds + ' s'
                : '');
          }
          document.getElementById('onButton').disabled =
            Number(data.coilRestartRemainingSeconds) > 0 || randomActive;
          document.getElementById('randomButton').textContent =
            randomActive ? 'Faktor anwenden' : 'Zufallsmodus starten';
        }
      } catch (error) {
        connection.textContent = 'Verbindung zum ESP fehlgeschlagen';
      }
    }
    async function command(state) {
      document.getElementById('onButton').disabled = true;
      document.getElementById('randomButton').disabled = true;
      document.getElementById('offButton').disabled = true;
      try {
        const durationInput = document.getElementById('duration');
        const duration = Number(durationInput.value);
        if (state === 'on' && (!Number.isInteger(duration) || duration < 1 || duration > 60)) {
          throw new Error('Dauer muss zwischen 1 und 60 Sekunden liegen');
        }
        const factor = Number(document.getElementById('randomFactor').value);
        if (state === 'zufall' &&
          (!Number.isFinite(factor) || factor < 0.5 || factor > 4)) {
          throw new Error('Zufallsfaktor muss zwischen 0,5 und 4 liegen');
        }
        const url = state === 'zufall'
          ? '/setzufall?factor=' + encodeURIComponent(factor)
          : '/setcoil?state=' + state +
            (state === 'on' ? '&seconds=' + encodeURIComponent(duration) : '');
        const response = await fetch(url);
        const message = await response.text();
        if (!response.ok) throw new Error(message);
        reply.textContent = message;
      } catch (error) {
        reply.textContent = 'Befehl fehlgeschlagen: ' + error.message;
      } finally {
        document.getElementById('onButton').disabled = false;
        document.getElementById('randomButton').disabled = false;
        document.getElementById('offButton').disabled = false;
        await refresh();
      }
    }
    document.getElementById('onButton').addEventListener('click', () => command('on'));
    document.getElementById('randomButton').addEventListener('click', () => command('zufall'));
    document.getElementById('offButton').addEventListener('click', () => command('off'));
    refresh();
    setInterval(refresh, 1000);
  </script>
</body>
</html>
)rawliteral";

	// Variablen definieren
	//----------------------------------------------------------------------
#if defined(DEVICE_ROLE_FLOW_COIL)
	volatile uint32_t flowPulses = 0;
	float flowFrequencyHz = 0.0f;
	float flowFrequencyMinHz = 0.0f;
	float flowFrequencyMaxHz = 0.0f;
	constexpr uint8_t FLOW_AVERAGE_SAMPLE_COUNT = 60;
	float flowFrequencySamples[FLOW_AVERAGE_SAMPLE_COUNT] = {};
	uint8_t flowAverageSampleIndex = 0;
	uint8_t flowAverageSampleCount = 0;
	float flowFrequencyAverageHz = 0.0f;
	float flowFrequencySampleSum = 0.0f;
	bool flowMinMaxInitialized = false;
	uint32_t lastRateUpdate = 0;
	uint32_t lastRatePulseCount = 0;
#endif
	uint32_t lastWifiAttempt = 0;
	bool staticIpConfigured = false;
	uint32_t lastButtonChange = 0;
	bool lastButtonReading = HIGH;
	bool buttonPressed = false;
#if defined(DEVICE_ROLE_FLOW_COIL)
	bool coilTimerActive = false;
	uint32_t coilOffAtMs = 0;
	uint32_t coilOnDurationSeconds = 0;
	bool coilRestartLocked = false;
	uint32_t coilRestartAllowedAtMs = 0;
	bool coilRandomModeActive = false;
	bool coilRandomStartScheduled = false;
	uint32_t coilRandomStartAtMs = 0;
	float coilRandomFactor = 1.0f;
#endif
	//----------------------------------------------------------------------

#if defined(DEVICE_ROLE_FLOW_COIL)
	// Durchflussimpuls zaehlen
	//----------------------------------------------------------------------
	void IRAM_ATTR countFlowPulse (void)
	{
		++flowPulses;
	}
	//----------------------------------------------------------------------

	// Durchflussimpulszaehler auslesen
	//----------------------------------------------------------------------
	uint32_t pulseCountSnapshot (void)
	{
		noInterrupts();
		const uint32_t count = flowPulses;
		interrupts();
		return count;
	}
	//----------------------------------------------------------------------

	// Aktuelle Durchflussrate aktualisieren
	//----------------------------------------------------------------------
	void updateFlowRate (void)
	{
		const uint32_t now = millis();
		const uint32_t elapsed = now - lastRateUpdate;
		if (elapsed < 1000)
		{
			return;
		}

		const uint32_t count = pulseCountSnapshot();
		flowFrequencyHz = (count - lastRatePulseCount) * 1000.0f / elapsed;
		if (flowAverageSampleCount < FLOW_AVERAGE_SAMPLE_COUNT)
		{
			++flowAverageSampleCount;
		}
		else
		{
			flowFrequencySampleSum -= flowFrequencySamples[flowAverageSampleIndex];
		}
		flowFrequencySamples[flowAverageSampleIndex] = flowFrequencyHz;
		flowFrequencySampleSum += flowFrequencyHz;
		flowAverageSampleIndex =
			(flowAverageSampleIndex + 1) % FLOW_AVERAGE_SAMPLE_COUNT;
		flowFrequencyAverageHz =
			flowFrequencySampleSum / flowAverageSampleCount;
		if (!flowMinMaxInitialized)
		{
			flowFrequencyMinHz = flowFrequencyHz;
			flowFrequencyMaxHz = flowFrequencyHz;
			flowMinMaxInitialized = true;
		}
		else
		{
			if (flowFrequencyHz < flowFrequencyMinHz)
			{
				flowFrequencyMinHz = flowFrequencyHz;
			}
			if (flowFrequencyHz > flowFrequencyMaxHz)
			{
				flowFrequencyMaxHz = flowFrequencyHz;
			}
		}
		lastRatePulseCount = count;
		lastRateUpdate = now;
	}
	//----------------------------------------------------------------------

	// Zustand des Magnetventils auslesen
	//----------------------------------------------------------------------
	bool coilIsOn (void)
	{
		return digitalRead(coilPin) == HIGH;
	}
	//----------------------------------------------------------------------

	// Magnetventil schalten
	//----------------------------------------------------------------------
	void setCoil (bool on)
	{
		digitalWrite(coilPin, on ? HIGH : LOW);
	}
	//----------------------------------------------------------------------

	// Magnetventiltimer starten
	//----------------------------------------------------------------------
	void startCoilTimer (uint32_t seconds)
	{
		setCoil(true);
		coilTimerActive = true;
		coilOnDurationSeconds = seconds;
		coilOffAtMs = millis() + seconds * 1000UL;
	}
	//----------------------------------------------------------------------

	// Zufallszeit in Sekunden ermitteln
	//----------------------------------------------------------------------
	float randomUnit (void)
	{
		return static_cast<float>(random(0L, 1000000L)) / 1000000.0f;
	}
	//----------------------------------------------------------------------

	// Zufallsdauer mit Faktor gewichten
	//----------------------------------------------------------------------
	uint32_t randomCoilOnSeconds (void)
	{
		const float sample = powf(randomUnit(), 1.0f / coilRandomFactor);
		return COIL_RANDOM_MIN_SECONDS +
			static_cast<uint32_t>(sample * COIL_MAX_ON_SECONDS);
	}
	//----------------------------------------------------------------------

	// Zufallspause mit Faktor gewichten
	//----------------------------------------------------------------------
	uint32_t randomCoilPauseSeconds (void)
	{
		const float sample = powf(randomUnit(), coilRandomFactor);
		return COIL_RANDOM_MIN_SECONDS +
			static_cast<uint32_t>(sample * COIL_RANDOM_MAX_SECONDS);
	}
	//----------------------------------------------------------------------

	// Zufallsfaktor pruefen
	//----------------------------------------------------------------------
	bool parseRandomFactor (const String &factorArg, float &factor)
	{
		factor = 1.0f;
		if (factorArg.length() == 0)
		{
			return true;
		}

		char *end = nullptr;
		const float parsedFactor = strtof(factorArg.c_str(), &end);
		if (end == factorArg.c_str() ||
			*end != '\0' ||
			!(parsedFactor >= COIL_RANDOM_FACTOR_MIN &&
				parsedFactor <= COIL_RANDOM_FACTOR_MAX))
		{
			return false;
		}

		factor = parsedFactor;
		return true;
	}
	//----------------------------------------------------------------------

	// Naechste zufaellige Einschaltung planen
	//----------------------------------------------------------------------
	void scheduleRandomCoilStart (void)
	{
		const uint32_t delaySeconds = randomCoilPauseSeconds();
		coilRandomStartAtMs = millis() + delaySeconds * 1000UL;
		coilRandomStartScheduled = true;
	}
	//----------------------------------------------------------------------

	// Zufallsmodus mit Faktor starten
	//----------------------------------------------------------------------
	void startRandomMode (float factor)
	{
		coilRandomFactor = factor;
		coilRandomModeActive = true;
		if (!coilTimerActive)
		{
			scheduleRandomCoilStart();
		}
	}
	//----------------------------------------------------------------------

	// Magnetventiltimer stoppen
	//----------------------------------------------------------------------
	void stopCoilTimer (uint32_t restartDelayMs = COIL_RESTART_DELAY_MS)
	{
		coilTimerActive = false;
		coilOffAtMs = 0;
		setCoil(false);
		coilRestartLocked = true;
		coilRestartAllowedAtMs = millis() + restartDelayMs;
	}
	//----------------------------------------------------------------------

	// Verbleibende Einschaltzeit ermitteln
	//----------------------------------------------------------------------
	uint32_t coilRemainingSeconds (void)
	{
		if (!coilTimerActive)
		{
			return 0;
		}

		const int32_t remainingMs = static_cast<int32_t>(coilOffAtMs - millis());
		if (remainingMs <= 0)
		{
			return 0;
		}
		return (static_cast<uint32_t>(remainingMs) + 999) / 1000;
	}
	//----------------------------------------------------------------------

	// Verbleibende Neustartsperre ermitteln
	//----------------------------------------------------------------------
	uint32_t coilRestartRemainingSeconds (void)
	{
		if (!coilRestartLocked)
		{
			return 0;
		}

		const int32_t remainingMs =
			static_cast<int32_t>(coilRestartAllowedAtMs - millis());
		if (remainingMs <= 0)
		{
			coilRestartLocked = false;
			return 0;
		}
		return (static_cast<uint32_t>(remainingMs) + 999) / 1000;
	}
	//----------------------------------------------------------------------

	// Verbleibende Zeit bis zur naechsten zufaelligen Einschaltung ermitteln
	//----------------------------------------------------------------------
	uint32_t coilRandomRemainingSeconds (void)
	{
		if (!coilRandomModeActive || coilTimerActive)
		{
			return 0;
		}

		uint32_t randomRemaining = 0;
		if (coilRandomStartScheduled)
		{
			const int32_t remainingMs =
				static_cast<int32_t>(coilRandomStartAtMs - millis());
			if (remainingMs > 0)
			{
				randomRemaining =
					(static_cast<uint32_t>(remainingMs) + 999) / 1000;
			}
		}
		const uint32_t restartRemaining = coilRestartRemainingSeconds();
		return randomRemaining > restartRemaining
			? randomRemaining
			: restartRemaining;
	}
	//----------------------------------------------------------------------
#endif

	// HTTP-Geraete-status erzeugen
	//----------------------------------------------------------------------
	void handleStatus (void)
	{
		String body = String("device=") + deviceName +
			"\nwifi=" + (WiFi.status() == WL_CONNECTED ? "connected" : "disconnected") +
			"\nip=" + WiFi.localIP().toString() +
			"\nstaticIpConfigured=" + (staticIpConfigured ? "ja" : "nein");
		body += String("\nbuttonPressed=") +
			(buttonPressed ? "ja" : "nein");
#if defined(DEVICE_ROLE_FLOW_COIL)
		body += String("\nflowPulses=") + String(pulseCountSnapshot()) +
			"\nflowFrequencyHz=" + String(flowFrequencyHz, 1) + " Hz" +
			"\nflowFrequencyAverageHz=" + String(flowFrequencyAverageHz, 1) + " Hz" +
			"\nflowFrequencyMinHz=" + String(flowFrequencyMinHz, 1) + " Hz" +
			"\nflowFrequencyMaxHz=" + String(flowFrequencyMaxHz, 1) + " Hz" +
			"\ncoilOn=" + (coilIsOn() ? "ja" : "nein") +
			"\ncoilTimerActive=" + (coilTimerActive ? "ja" : "nein") +
			"\ncoilRemainingSeconds=" + String(coilRemainingSeconds()) +
			"\ncoilRestartRemainingSeconds=" + String(coilRestartRemainingSeconds()) +
			"\ncoilRandomActive=" + (coilRandomModeActive ? "ja" : "nein") +
			"\ncoilRandomRemainingSeconds=" + String(coilRandomRemainingSeconds()) +
			"\ncoilRandomFactor=" + String(coilRandomFactor, 2);
#endif
		server.send(200, "text/plain; charset=utf-8", body);
	}
	//----------------------------------------------------------------------

	// HTTP-Tasterstatus erzeugen
	//----------------------------------------------------------------------
	void handleButtonStatus (void)
	{
		server.send(200, "text/plain; charset=utf-8",
			buttonPressed ? "ja" : "nein");
	}
	//----------------------------------------------------------------------

#if defined(DEVICE_ROLE_FLOW_COIL)
	// HTTP-Durchflussrate erzeugen
	//----------------------------------------------------------------------
	void handleFlowRate (void)
	{
		server.send(200, "text/plain; charset=utf-8",
			String(flowFrequencyHz, 1) + " Hz");
	}
	//----------------------------------------------------------------------

	// HTTP-Mittlere-Durchflussrate erzeugen
	//----------------------------------------------------------------------
	void handleFlowRateAverage (void)
	{
		server.send(200, "text/plain; charset=utf-8",
			String(flowFrequencyAverageHz, 1) + " Hz");
	}
	//----------------------------------------------------------------------

	// HTTP-Mindestdrehzahl erzeugen
	//----------------------------------------------------------------------
	void handleFlowRateMin (void)
	{
		server.send(200, "text/plain; charset=utf-8",
			String(flowFrequencyMinHz, 1) + " Hz");
	}
	//----------------------------------------------------------------------

	// HTTP-Maximaldrehzahl erzeugen
	//----------------------------------------------------------------------
	void handleFlowRateMax (void)
	{
		server.send(200, "text/plain; charset=utf-8",
			String(flowFrequencyMaxHz, 1) + " Hz");
	}
	//----------------------------------------------------------------------

	// HTTP-Zufallsmodus verarbeiten
	//----------------------------------------------------------------------
	void handleSetRandom (void)
	{
		String factorArg = server.arg("factor");
		factorArg.trim();
		float factor = 1.0f;
		if (!parseRandomFactor(factorArg, factor))
		{
			server.send(400, "text/plain; charset=utf-8",
				"Ungueltiger Wert: factor muss zwischen 0.5 und 4 liegen");
			return;
		}

		startRandomMode(factor);
		String response =
			"Zufallsmodus aktiv (Faktor " + String(coilRandomFactor, 2) + ")";
		if (coilTimerActive)
		{
			response += " (" + String(coilRemainingSeconds()) +
				" Sekunden verbleibend)";
		}
		server.send(200, "text/plain; charset=utf-8", response);
	}
	//----------------------------------------------------------------------

	// HTTP-Magnetventilbefehl verarbeiten
	//----------------------------------------------------------------------
	void handleSetCoil (void)
	{
		String state = server.arg("state");
		state.trim();
		state.toLowerCase();
		const bool randomCommand = state == "zufall" || state == "random";

		if (state == "on")
		{
			const uint32_t restartRemaining = coilRestartRemainingSeconds();
			if (restartRemaining > 0)
			{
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
				seconds > COIL_MAX_ON_SECONDS)
			{
				server.send(400, "text/plain; charset=utf-8",
					"Ungueltiger Wert: seconds muss zwischen 1 und 60 liegen");
				return;
			}
			coilRandomModeActive = false;
			coilRandomStartScheduled = false;
			startCoilTimer(static_cast<uint32_t>(seconds));
		}
		else if (randomCommand)
		{
			String factorArg = server.arg("factor");
			factorArg.trim();
			float factor = 1.0f;
			if (!parseRandomFactor(factorArg, factor))
			{
				server.send(400, "text/plain; charset=utf-8",
					"Ungueltiger Wert: factor muss zwischen 0.5 und 4 liegen");
				return;
			}
			startRandomMode(factor);
		}
		// Magnetventil ausschalten
		else if (state == "off")
		{
			coilRandomModeActive = false;
			coilRandomStartScheduled = false;
			stopCoilTimer();
		}
		// Unbekannten Zustand ablehnen
		else
		{
			server.send(400, "text/plain; charset=utf-8",
				"Ungueltiger Wert: state muss on, off oder zufall sein");
			return;
		}

		String response = randomCommand
			? "Zufallsmodus aktiv (Faktor " + String(coilRandomFactor, 2) + ")"
			: (coilIsOn() ? "Magnetventil ein" : "Magnetventil aus");
		if (coilTimerActive)
		{
			response += " (" + String(coilRemainingSeconds()) + " Sekunden verbleibend)";
		}
		server.send(200, "text/plain; charset=utf-8", response);
	}
	//----------------------------------------------------------------------
#endif

	// Taster entprellen
	//----------------------------------------------------------------------
	void updateButton (void)
	{
		const bool reading = digitalRead(buttonPin);
		if (reading != lastButtonReading)
		{
			lastButtonChange = millis();
			lastButtonReading = reading;
		}

		if (millis() - lastButtonChange >= BUTTON_DEBOUNCE_MS)
		{
			buttonPressed = reading == LOW;
		}
	}
	//----------------------------------------------------------------------

	// WLAN-Verbindung aufrechterhalten
	//----------------------------------------------------------------------
	void maintainWifi (void)
	{
		if (WiFi.status() == WL_CONNECTED)
		{
			return;
		}

		if (millis() - lastWifiAttempt >= WIFI_RETRY_MS)
		{
			lastWifiAttempt = millis();
			WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
		}
	}
	//----------------------------------------------------------------------
}

// Arduino-Setup initialisieren
//----------------------------------------------------------------------
void setup (void)
{
	pinMode(buttonPin, INPUT_PULLUP);
#if defined(DEVICE_ROLE_FLOW_COIL)
	digitalWrite(coilPin, LOW);
	pinMode(coilPin, OUTPUT);
	pinMode(flowPin, INPUT_PULLUP);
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
	const IPAddress staticIp(192, 168, 1, staticIpLastOctet);
	const IPAddress gateway(192, 168, 1, 1);
	const IPAddress subnet(255, 255, 255, 0);
	staticIpConfigured = WiFi.config(staticIp, gateway, subnet, gateway);
	WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
#if defined(DEVICE_ROLE_FLOW_COIL)
	randomSeed(os_random());
#endif
	lastWifiAttempt = millis();

	server.on("/", HTTP_GET, []()
	{
		server.sendHeader("Cache-Control", "no-store");
		server.send_P(200, "text/html; charset=utf-8", indexHtml);
	});
	auto handleAlive = []()
	{
		server.send(200, "text/plain", "alive");
	};
	server.on("/isAlive", HTTP_GET, handleAlive);
	server.on("/status", HTTP_GET, handleStatus);
	server.on("/button", HTTP_GET, handleButtonStatus);
#if defined(DEVICE_ROLE_FLOW_COIL)
	server.on("/drehzahl", HTTP_GET, handleFlowRate);
	server.on("/drehzahl/mittel", HTTP_GET, handleFlowRateAverage);
	server.on("/drehzahl/min", HTTP_GET, handleFlowRateMin);
	server.on("/drehzahl/max", HTTP_GET, handleFlowRateMax);
	server.on("/setcoil", HTTP_GET, handleSetCoil);
	server.on("/setzufall", HTTP_GET, handleSetRandom);
#endif
	server.onNotFound([]()
	{
		server.send(404, "text/plain; charset=utf-8", "Nicht gefunden");
	});
	server.begin();
}
//----------------------------------------------------------------------

// Arduino-Hauptschleife ausfuehren
//----------------------------------------------------------------------
void loop (void)
{
	server.handleClient();
	updateButton();
#if defined(DEVICE_ROLE_FLOW_COIL)
	updateFlowRate();
	if (coilTimerActive && static_cast<int32_t>(coilOffAtMs - millis()) <= 0)
	{
		stopCoilTimer(coilRandomModeActive
			? coilOnDurationSeconds * 1000UL
			: COIL_RESTART_DELAY_MS);
		if (coilRandomModeActive)
		{
			scheduleRandomCoilStart();
		}
	}
	if (coilRandomModeActive && !coilTimerActive)
	{
		if (!coilRandomStartScheduled)
		{
			scheduleRandomCoilStart();
		}
		if (static_cast<int32_t>(coilRandomStartAtMs - millis()) <= 0 &&
			coilRestartRemainingSeconds() == 0)
		{
			coilRandomStartScheduled = false;
			startCoilTimer(randomCoilOnSeconds());
		}
	}
#endif
	maintainWifi();
	yield();
}
//----------------------------------------------------------------------
