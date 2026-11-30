# ESP8266-01S Steuerung

Das Projekt verwendet denselben Sketch in zwei PlatformIO-Profilen für ESP-01S-Geräte:

- `esp01_button`: ein ESP-01S liest einen Taster ein.
- `esp01_flow_coil`: ein ESP-01S zählt Durchflussimpulse und schaltet zwei gemeinsam arbeitende Magnetspulen über einen gemeinsamen Steuerausgang.

Der ESP-01S stellt GPIO0 und GPIO2 heraus. Im Profil `esp01_flow_coil` zählt GPIO0 die Impulse des Durchflusssensors und GPIO2 steuert den Treiber für zwei gemeinsam geschaltete Magnetspulen. Die Spulen werden gemeinsam ein- und ausgeschaltet, nicht unabhängig voneinander.

## Einrichten

1. `include/secrets.example.h` nach `include/secrets.h` kopieren.
2. In `include/secrets.h` die WLAN-Daten eintragen. Die Geräte verwenden feste IP-Adressen: Taster `192.168.178.71`, Durchfluss-/Ventilgerät `192.168.178.72`. Diese Datei ist von Git ausgeschlossen.
3. Das Projekt in VS Code mit PlatformIO öffnen.
4. `esp01_button` für das Tastergerät oder `esp01_flow_coil` für das Durchfluss-/Spulengerät bauen und flashen.
5. Für beide Geräte dasselbe WLAN verwenden. Die Gerätenamen sind `esp01-button` und `esp01-flow-coil`. Der ESP-01S benötigt ein 2,4-GHz-WLAN.

## Browser-Aufrufe

Die Aufrufe sind für ein vertrauenswürdiges lokales WLAN gedacht und haben derzeit keine Authentifizierung. Nicht direkt ins Internet freigeben.

- `http://<ESP-IP>/` öffnet die kleine Statusseite. Auf dem Durchfluss-/Spulen-ESP zeigt sie Drehzahl und Ventilstatus; auf dem Taster-ESP zeigt sie dessen lokalen Zustand. Die Werte werden einmal pro Sekunde aktualisiert.
- `GET http://<ESP-IP>/isAlive` ist die einfache Erreichbarkeitsprüfung. Bei Erfolg antwortet der ESP mit HTTP 200 und dem Text `alive`.
- `GET /button` liefert auf dem Taster-ESP `ja` oder `nein` als Klartext.
- `GET /button` liefert auf dem Durchfluss-/Spulen-ESP ebenfalls `ja` oder `nein`, wenn der optionale Taster an GPIO3 gedrückt wird.
- `GET /drehzahl` liefert auf dem Durchfluss-/Spulen-ESP die aktuelle Frequenz als Klartext, z. B. `12.0 Hz`.
- `GET /setcoil?state=on` schaltet das gemeinsame Magnetventil ein; `GET /setcoil?state=off` schaltet es aus. Die Antwort ist Klartext.
- `GET /status` liefert den Status für die interne Aktualisierung der Statusseite.

Die Frequenz wird als Impulse pro Sekunde (Hz) in Messintervallen von etwa einer Sekunde berechnet. Das ist noch kein Durchfluss in L/min; dafür wäre der Kalibrierfaktor des konkreten Sensors nötig.

Beispiele:

```text
curl http://<ESP-IP>/
curl http://<ESP-IP>/isAlive
curl http://<Taster-IP>/button
curl http://<Durchfluss-und-Ventil-IP>/drehzahl
curl "http://<Durchfluss-und-Ventil-IP>/setcoil?state=on"
curl "http://<Durchfluss-und-Ventil-IP>/setcoil?state=off"
```

## Pinbelegung und elektrische Sicherheit

- Tasterprofil, GPIO2: Taster gegen GND, interner Pull-up aktiviert.
- Durchfluss-/Spulenprofil, GPIO0: Durchflusssensor, Impulszählung an der fallenden Flanke; interner Pull-up aktiviert.
- Durchfluss-/Spulenprofil, GPIO2: gemeinsames Steuersignal für beide Spulen. Im Sketch gilt HIGH = EIN und LOW = AUS.
- Durchfluss-/Spulenprofil, GPIO3 (RX): optionaler Taster gegen GND; interner Pull-up aktiviert. Während des Betriebs wird GPIO3 als Eingang genutzt. Beim Flashen über die serielle Schnittstelle muss die externe Hardware den GPIO3-Eingang nicht stören.

GPIO0 und GPIO2 sind Boot-Strapping-Pins und müssen beim Reset HIGH sein. Das hat beim Durchfluss-/Spulenprofil eine wichtige Folge: Der aktiv-HIGH-Spulentreiber kann bereits während Reset und vor dem Start des Sketches ein HIGH an GPIO2 sehen. `setup()` setzt GPIO2 erst danach auf LOW (Spulen AUS). Eine externe Hardware-Sperre muss den Treiber deshalb während Reset/Start und bis zur Initialisierung sicher deaktivieren. Das lässt sich nicht allein durch Software garantieren. Prüfe den sicheren AUS-Zustand bei Einschalten und Reset, bevor die Spulen angeschlossen werden.

Spulen niemals direkt an einen GPIO anschließen. Der Treiber und die Versorgung müssen für den Gesamtstrom beider Spulen ausgelegt sein; bei DC-Spulen ist je Spule eine geeignete Freilaufdiode vorzusehen. Beim Tasterprofil darf der Taster an GPIO2 beim Einschalten nicht gedrückt sein. Beim Durchfluss-/Spulenprofil darf der Durchflusssensor GPIO0 beim Start nicht auf LOW ziehen, da das den ESP-Start verhindern kann. Der Sensorausgang muss ESP-kompatibel sein (maximal 3,3 V am GPIO); bei Open-Collector-Ausgang den Pull-up berücksichtigen. Je nach Sensor kann statt `FALLING` die Flanke `RISING` passend sein.

Eine Anschlussübersicht für das Durchfluss-/Spulengerät liegt unter [docs/schaltplan-flow-spulen.svg](docs/schaltplan-flow-spulen.svg). Sie zeigt die Signalzuordnung und das Boot-Verhalten, nicht die Dimensionierung oder ein vollständiges Treiberschaltbild.
