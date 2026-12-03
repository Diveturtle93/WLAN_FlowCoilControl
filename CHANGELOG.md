# Changelog

Alle nennenswerten Änderungen an diesem Projekt werden hier dokumentiert.
Format nach [Keep a Changelog](https://keepachangelog.com/de/1.1.0/),
Versionierung nach [Semantic Versioning](https://semver.org/lang/de/).

## [Unveröffentlicht]

### Hinzugefügt
- Konkretes Intervall-Trainingsprogramm mit Aufwärm-, Belastungs-, Pausen- und Abkühlungsabschnitten.
- Live-Trainingsstatus mit Abschnitt, Zyklus und verbleibender Intervallzeit.
- Wiederkehrenden Zufallsmodus mit zufälliger Ein- und Ausschaltzeit für das Magnetventil.
- Einstellbaren Zufallsfaktor für die Gewichtung von Einschaltzeit und Pause.
- Dedizierte HTTP-Route `/setzufall` zum Starten des Zufallsmodus mit Faktor.

### Geändert
- Trainingsoberfläche und Zeitplan auf die vorgegebenen Wiederholungszyklen umgestellt.
- Trainingszyklen halten die programmierten Aus-Zeiten ein, ohne die allgemeine Neustartsperre zu verändern.
- README und Projektdokumentation an den Diveturtle93-Coding-Styleguide angepasst.
- Festen IP-Adressbereich und HTTP-Befehle in der Dokumentation beschrieben.

## [1.0.0] - 2026-12-01

### Hinzugefügt
- PlatformIO-Profile fuer ESP-01S-Taster und Durchfluss-/Magnetventilbetrieb.
- WLAN-Anbindung mit festen IP-Adressen und Status-Webseite.
- Durchflussimpulserfassung, Magnetventiltimer und 60-sekuendige Neustartsperre.
- HTTP-Endpunkte fuer Erreichbarkeit, Taster, Durchfluss und Magnetventil.

[Unveröffentlicht]: https://github.com/Diveturtle93/WLAN_FlowCoilControl/compare/1.0.0...HEAD
[1.0.0]: https://github.com/Diveturtle93/WLAN_FlowCoilControl/releases/tag/1.0.0
