# ESP8266-01S Steuerung

Dieses Projekt steuert ESP-01S-Geräte mit zwei PlatformIO-Profilen.
Das Tasterprofil meldet einen lokalen Tastenzustand, das Durchfluss-/Spulenprofil zählt Sensorimpulse und schaltet zwei gemeinsam arbeitende Magnetspulen.

1. [Hardware](#hardware)
2. [Bauen und Flashen](#bauen-und-flashen)
3. [Schnittstellen](#schnittstellen)
4. [Hinweise](#hinweise)
5. [Abhängigkeiten](#abhängigkeiten)
6. [Lizenz](#lizenz)

## Hardware

| Profil | Mikrocontroller | Eingänge | Ausgang |
|---|---|---|---|
| `esp01_button` | ESP-01S | GPIO2, Taster gegen GND | keine Last |
| `esp01_flow_coil` | ESP-01S | GPIO0 Durchfluss, GPIO3 optionaler Taster | GPIO2, gemeinsamer aktiv-HIGH-Spulentreiber |

Beim Tasterprofil verwendet der ESP-01S die feste IP `192.168.1.3`.
Beim Durchfluss-/Spulenprofil verwendet der ESP `192.168.1.4`.
Gateway und DNS sind `192.168.1.1`, das Subnetz ist `255.255.255.0`.

## Bauen und Flashen

1. `include/secrets.example.h` nach `include/secrets.h` kopieren.
2. In `include/secrets.h` WLAN-Name und WLAN-Passwort eintragen.
3. Das Projekt in VS Code mit PlatformIO öffnen.
4. `esp01_button` oder `esp01_flow_coil` auswählen.
5. Das ausgewählte Profil bauen und auf den ESP-01S flashen.
6. Beide Geräte mit demselben 2,4-GHz-WLAN verbinden.

Die Gerätenamen sind `esp01-button` und `esp01-flow-coil`.
Die Datei `include/secrets.h` enthält vertrauliche Daten und ist von Git ausgeschlossen.

## Schnittstellen

Die HTTP-Aufrufe sind für ein vertrauenswürdiges lokales WLAN gedacht und verwenden keine Authentifizierung.

| Methode und Pfad | Antwort |
|---|---|
| `GET /` | Statusseite mit einmal pro Sekunde aktualisierten Werten |
| `GET /isAlive` | HTTP 200 mit `alive` |
| `GET /button` | Tasterstatus als `ja` oder `nein` |
| `GET /drehzahl` | Frequenz im Durchflussprofil, beispielsweise `12.0 Hz` |
| `GET /drehzahl/mittel` | Gleitender Mittelwert der Frequenz der letzten 60 Sekunden |
| `GET /drehzahl/min` | Minimal gemessene Frequenz seit dem Start |
| `GET /drehzahl/max` | Maximal gemessene Frequenz seit dem Start |
| `GET /setcoil?state=on&seconds=<1-60>` | Magnetventil für 1 bis 60 Sekunden einschalten |
| `GET /setzufall?factor=<0.5-4>` | Wiederkehrenden Zufallsmodus mit Gewichtungsfaktor starten; Faktor ist optional und standardmäßig `1` |
| `GET /setcoil?state=off` | Magnetventil sofort ausschalten |
| `GET /training/start` | Festes Intervall-Trainingsprogramm starten |
| `GET /training/stop` | Laufendes Trainingsprogramm beenden |
| `GET /status` | Status als Zeilen im Format `Schlüssel=Wert` |

Die Befehlsrouten liefern Klartext.
`/setcoil?state=zufall` und `/setcoil?state=random` bleiben als Aliase verfügbar.
Im Zufallsmodus wird das Magnetventil für zufällig 1 bis 60 Sekunden eingeschaltet.
Zwischen Einschaltungen liegt eine zufällige Pause von 1 bis 300 Sekunden; die bestehende
Neustartsperre von 60 Sekunden bleibt dabei maßgeblich. Der Faktor ist zwischen 0,5 und 4
einstellbar: `1` ergibt gleichverteilte Werte, höhere Werte bevorzugen längere Einschaltzeiten
und kürzere Pausen, niedrigere Werte bevorzugen kürzere Einschaltzeiten und längere Pausen.
Der Faktor lässt sich im Webinterface einstellen oder mit `factor` per HTTP übergeben.
`state=off` beendet den Modus.

Das Trainingsprogramm läuft einmalig und besteht aus Ein-/Aus-Zyklen. Die
angegebene Zykluszahl zählt vollständige Ein- plus Aus-Intervalle:

| Abschnitt | Ein | Aus | Zyklen |
|---|---:|---:|---:|
| Aufwärmen | 5 s | 30 s | 10 |
| Aufwärmen | 10 s | 25 s | 10 |
| Aufwärmen | 10 s | 20 s | 10 |
| Belastung | 15 s | 30 s | 15 |
| Belastung | 15 s | 25 s | 15 |
| Belastung | 15 s | 20 s | 15 |
| Pause | — | 60 s | — |
| Belastung | 20 s | 35 s | 15 |
| Belastung | 20 s | 30 s | 15 |
| Belastung | 20 s | 25 s | 15 |
| Pause | — | 60 s | — |
| Belastung | 25 s | 40 s | 15 |
| Belastung | 25 s | 35 s | 15 |
| Belastung | 25 s | 30 s | 15 |
| Pause | — | 60 s | — |
| Belastung | 35 s | 60 s | 15 |
| Belastung | 35 s | 50 s | 15 |
| Belastung | 35 s | 45 s | 15 |
| Pause | — | 60 s | — |
| Abkühlen | 15 s | 25 s | 10 |
| Abkühlen | 10 s | 20 s | 10 |
| Abkühlen | 10 s | 25 s | 10 |
| Abkühlen | 5 s | 25 s | 10 |

Im Trainingsmodus wird die Firmware-Neustartsperre zwischen den Zyklen
übergangen, damit die programmierten Aus-Zeiten eingehalten werden. Die
maximale Einschaltzeit pro Zyklus bleibt auf höchstens 60 Sekunden begrenzt.
Das Training kann über die Statusseite beendet werden und wird nach einem
Neustart nicht automatisch fortgesetzt. Die Durchflussmessung wird nicht als
Trainingssollwert verwendet; bei eingeschalteten Magnetspulen sind 0 Hz normal.

| Statuscode | Bedeutung |
|---|---|
| `200` | Befehl erfolgreich ausgeführt |
| `400` | `state` oder `seconds` ist ungültig |
| `429` | Einschalten während der 60-sekündigen Neustartsperre gesperrt |
| `409` | Trainingsprogramm läuft bereits |
| `404` | Angeforderte Route nicht vorhanden |

Die Frequenz ist ein Impulswert pro Sekunde und wird in Intervallen von ungefähr einer Sekunde berechnet.
Der Mittelwert enthält die letzten 60 Messintervalle, einschließlich Intervalle ohne Durchfluss (0 Hz).
Ohne Sensor-Kalibrierfaktor ist daraus keine Durchflussmenge in L/min ableitbar.

Beispielaufrufe:

```text
curl http://192.168.1.3/button
curl http://192.168.1.4/drehzahl
curl http://192.168.1.4/drehzahl/mittel
curl http://192.168.1.4/drehzahl/min
curl http://192.168.1.4/drehzahl/max
curl "http://192.168.1.4/setcoil?state=on&seconds=60"
curl "http://192.168.1.4/setzufall?factor=2"
curl "http://192.168.1.4/setcoil?state=off"
```

## Hinweise

- GPIO0 und GPIO2 können das Booten beeinflussen. GPIO0 muss beim Start HIGH sein und darf den ESP nicht auf LOW ziehen.
- GPIO2 ist beim Reset aktiv-HIGH. Eine externe Hardware-Sperre muss den Spulentreiber bis zur vollständigen Initialisierung sicher deaktivieren.
- Die Spulen dürfen nicht direkt an einen GPIO angeschlossen werden. Der Treiber muss für den Gesamtstrom ausgelegt sein.
- Bei DC-Spulen ist je Spule eine passende Freilaufdiode vorzusehen.
- Die Anschlussübersicht liegt unter [docs/schaltplan-flow-spulen.svg](docs/schaltplan-flow-spulen.svg).

## Abhängigkeiten

| Abhängigkeit | Zweck |
|---|---|
| `Arduino.h` | Arduino-Core-API |
| `ESP8266WiFi.h` | WLAN-Verbindung |
| `ESP8266WebServer.h` | HTTP-Server |
| `secrets.h` | WLAN-Zugangsdaten |

## Lizenz

Dieses Projekt steht unter der [GPL-3.0-Lizenz](LICENSE).
