# ESP Zigbee On/Off Light — ESP32-H2 Super Mini

Lumière Zigbee On/Off basée sur le profil **HA (Home Automation)** pour l'**ESP32-H2 Super Mini**.
HA affiche un **bouton on/off** qui commande directement une sortie GPIO (MOSFET → LEDs).

## Fonctionnalités

| Action | Comportement |
|---|---|
| **Bouton on/off dans HA** | Allume / éteint les LEDs via le MOSFET |
| **Bouton physique (GPIO9)** | Toggle on/off local (synchronisé avec HA) |
| **Appui long >5s (GPIO9)** | Factory Reset (quitte le réseau, efface la config) |

Le Network Steering (rejoindre un réseau) se fait **automatiquement au démarrage** si le device n'est pas connecté.

## Matériel

- **ESP32-H2 Super Mini** (radio 802.15.4 native)
- Bouton BOOT sur **GPIO9** (actif bas, pull-up interne)
- MOSFET + LEDs sur **GPIO8** (sortie, actif haut) — *modifiable dans le header*

## Câblage

```
ESP32-H2 Super Mini
┌──────────┐
│     GPIO8 ├──── Gate MOSFET ──── LEDs
│          │
│     GPIO9 ├──── Bouton BOOT (intégré)
│          │
│      GND  ├──── Source MOSFET / LEDs GND
│      3V3  ├──── Alimentation
└──────────┘
```

## Architecture du projet

```
├── CMakeLists.txt              # Projet ESP-IDF
├── partitions.csv              # Table de partitions (NVS + Zigbee storage)
├── sdkconfig.defaults          # Config par défaut (target H2, Zigbee ZED)
├── main/
│   ├── CMakeLists.txt          # Sources du composant main
│   ├── esp_zb_switch.h         # Defines (GPIO, timings, Zigbee)
│   └── esp_zb_switch.c         # Code principal
└── README.md
```

## Configuration Zigbee

| Paramètre | Valeur |
|---|---|
| Rôle | End Device (ZED) |
| Profil | HA (Home Automation) |
| Device type | On/Off Light |
| Endpoint | 1 |
| Canaux | 11–26 (tous) |
| Radio | Native 802.15.4 |

## Paramètres

| Define | Valeur | Description |
|---|---|---|
| `LED_GPIO` | GPIO8 | Sortie MOSFET / LEDs |
| `BUTTON_GPIO` | GPIO9 | Bouton BOOT |
| `BUTTON_DEBOUNCE_MS` | 50 ms | Anti-rebond |
| `BUTTON_LONG_PRESS_MS` | 5000 ms | Seuil appui long (factory reset) |

Ces valeurs sont modifiables dans `main/esp_zb_switch.h`.

## Dépendances

Définies dans `main/idf_component.yml` :

- **ESP-IDF** >= 5.5.0
- **espressif/esp-zboss-lib** 1.6.4
- **espressif/esp-zigbee-lib** 1.6.4

Les composants sont téléchargés automatiquement au premier build.

## Build & Flash

```bash
# Configurer la cible
idf.py set-target esp32h2

# Compiler
idf.py build

# Flasher et monitorer (adapter le port)
idf.py -p /dev/ttyUSB0 flash monitor
```

> Sous Windows, remplacer `/dev/ttyUSB0` par le port COM correspondant (ex: `COM3`).

## Utilisation avec un coordinateur

1. **Flasher** le firmware sur l'ESP32-H2 Super Mini
2. **Ouvrir le réseau** sur votre coordinateur (Zigbee2MQTT, ZHA, deCONZ, etc.)
3. L'ESP32-H2 rejoint automatiquement le réseau (Network Steering)
4. Le device apparaît comme une **lumière on/off** avec un bouton toggle dans HA
5. Appuyer dans HA ou sur le bouton physique pour allumer/éteindre les LEDs

## Licence

MIT