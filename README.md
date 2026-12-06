# Kyosho RC 2,4 GHz - commande radio Arduino

Commande radio pour véhicule Kyosho composée d'un Arduino Nano émetteur,
d'un Arduino Nano récepteur et de deux modules NRF24L01.

![Télécommande RC](docs/images/telecommande-rc.png)

## Matériel

- 2 Arduino Nano
- 2 modules NRF24L01 2,4 GHz
- 2 potentiomètres dans la télécommande
  - A0 : accélération/frein
  - A1 : direction
- 1 servo de direction
- 1 servo ou ESC compatible PWM pour la propulsion
- Une alimentation de puissance adaptée aux servos ou à l'ESC
- Une alimentation stable de 3,3 V pour chaque NRF24L01
- En option : condensateur de 47 à 100 µF entre VCC et GND du NRF24L01

![Module NRF24L01](docs/images/nrf24l01.png)
![Arduino Nano](docs/images/arduino-nano.png)

Le NRF24L01 n'est pas un module Wi-Fi. Il utilise une liaison radio propriétaire
2,4 GHz, à courte portée, avec une faible latence.

## Projets

| Dossier | Rôle |
| --- | --- |
| `kyoshoinoTX` | Télécommande et émetteur radio |
| `kyoshoinoRX` | Récepteur dans le véhicule |

Le TX lit les deux potentiomètres, calcule les impulsions de commande en
microsecondes puis les envoie au RX. Le RX applique directement ces impulsions
au servo de direction et au servo/ESC de propulsion.

## Branchement identique des NRF24L01 sur TX et RX

| NRF24L01 | Arduino Nano |
| --- | --- |
| VCC | 3,3 V uniquement |
| GND | GND |
| CE | D7 |
| CSN | D8 |
| MOSI | D11 |
| MISO | D12 |
| SCK | D13 |

Ne jamais alimenter le NRF24L01 en 5 V. Le module doit être placé au plus près
de son alimentation et un condensateur de 47 à 100 µF est recommandé entre
VCC et GND.

## Émetteur TX

### Entrées

| Fonction | Broche |
| --- | --- |
| Potentiomètre accélération/frein | A0 |
| Potentiomètre direction | A1 |
| Servo local direction, facultatif | D9 |
| Servo/ESC local accélération, facultatif | D10 |

### Sorties radio

Les deux impulsions calculées sont envoyées 50 fois par seconde environ :

- Impulsion direction
- Impulsion accélération/frein
- Numéro de séquence sur 8 bits

### Jumpers d'amplitude

Les jumpers sont facultatifs et indépendants.

| Fonction | Jumper | Course normale | Course étendue |
| --- | --- | --- | --- |
| Accélération/frein | D4-D5 | 1000-2000 µs | 500-2500 µs |
| Direction | A2-A3 | 1000-2000 µs | 500-2500 µs |

Le neutre reste à 1500 µs dans tous les cas. Avec un jumper, l'amplitude autour
du neutre est doublée jusqu'aux limites de 500-2500 µs.

## Récepteur RX

| Fonction | Broche |
| --- | --- |
| Servo direction | D9 |
| Servo/ESC propulsion | D10 |
| LED de statut externe | D6 |

### LED de statut

Brancher une LED sur D6 avec une résistance série :

```text
D6 -> résistance 220 ohms -> anode LED
cathode LED -> GND
```

- Clignotement toutes les 100 ms : aucune trame valide ou NRF24 absent
- Clignotement toutes les 1000 ms : liaison radio active

La LED intégrée du Nano n'est pas utilisée, car D13 sert à SCK pour le NRF24.

## Alimentation des servos

Ne pas alimenter les servos moteurs depuis la broche 5 V du Nano. Le courant
au démarrage peut faire redémarrer l'Arduino.

Utiliser une alimentation ou un BEC adapté :

```text
Alimentation servo 5-6 V -> câble rouge servo/ESC
Alimentation GND ---------> câble marron/noir servo/ESC
Nano GND ----------------> même GND
Nano D9/D10 -------------> signaux des servo/ESC
```

Le servo 180 degrés utilisé accepte :

- 500 µs : 0 degrés
- 1500 µs : neutre à 90 degrés
- 2500 µs : 180 degrés

Les servos standards peuvent avoir des limites mécaniques ou électriques plus
faibles. Tester hors charge avant de rechercher les positions extrêmes.

## Configuration radio

TX et RX utilisent exactement les mêmes paramètres :

| Paramètre | Valeur |
| --- | --- |
| Canal | 64 |
| Adresse pipe | `0xF0F0F0F0E1` |
| Débit | 250 kbps |
| Puissance | `RF24_PA_LOW` |
| Paquet | 5 octets |
| Timeout RX | 500 ms |

## Calibration actuelle

### Accélération/frein A0

| Position | Valeur ADC | Commande |
| --- | ---: | --- |
| Frein maximum | 735 | 1000 µs |
| Début frein | 500 | 1500 µs |
| Neutre | 460-500 | 1500 µs |
| Début accélération | 460 | 1500 µs |
| Accélération maximum | 216 | 2000 µs |

La calibration du TX est enregistrée dans l'EEPROM. Envoyer `C` dans le
moniteur série à 115200 bauds lance une recalibration manuelle avec validation
`V` à chaque étape.

### Direction A1

| Position | Valeur ADC | Commande |
| --- | ---: | --- |
| Droite maximum | 112 | 1000 µs |
| Neutre | 550 | 1500 µs |
| Gauche maximum | 968 | 2000 µs |

Le sens de la direction peut être inversé en modifiant
`REVERSE_STEERING` dans le TX. Le sens d'accélération peut être inversé avec
`REVERSE_THROTTLE`.

## Failsafe

Si le RX ne reçoit aucune trame valide pendant 500 ms :

- La direction revient à 1500 µs.
- L'accélération/frein revient à 1500 µs.
- La LED D6 passe au clignotement rapide.

Le RX rejette les paquets dont les impulsions sont hors de 500-2500 µs.

## Compilation et téléversement

Arduino CLI :

```powershell
$cli = "$env:LOCALAPPDATA\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe"

# Émetteur ATmega168
& $cli compile --fqbn "arduino:avr:nano:cpu=atmega168" ".\kyoshoinoTX"
& $cli upload -p COM3 --fqbn "arduino:avr:nano:cpu=atmega168" ".\kyoshoinoTX"

# Récepteur ATmega328P, ancien bootloader
& $cli compile --fqbn "arduino:avr:nano:cpu=atmega328old" ".\kyoshoinoRX"
& $cli upload -p COM19 --fqbn "arduino:avr:nano:cpu=atmega328old" ".\kyoshoinoRX"
```

Adapter les ports COM et le type de processeur au matériel réellement
connecté.

## Bibliothèques

- `Servo`
- `RF24`
- `SPI`
- `EEPROM` sur le TX

Installation RF24 :

```powershell
& $cli lib install RF24
```

## Diagnostic

Ouvrir le moniteur série à 115200 bauds.

Émetteur attendu :

```text
NRF24 émetteur prêt.
Acceleration A0: 482 | Direction A1: 550
```

Récepteur avec liaison :

```text
NRF24 récepteur prêt.
Direction: 1500 us | Acceleration: 1500 us | Liaison: OK
```

Récepteur sans liaison :

```text
Direction: 1500 us | Acceleration: 1500 us | Liaison: PERDUE
```

Si `NRF24 non détecté` apparaît, la liaison radio n'est pas encore en cause :
le Nano ne communique pas électriquement avec le module. Vérifier 3,3 V, GND,
CE, CSN, MOSI, MISO, SCK et ajouter le condensateur.

## Ordre de test recommandé

1. Tester le TX seul et vérifier `NRF24 émetteur prêt`.
2. Tester le RX seul et vérifier `NRF24 récepteur prêt`.
3. Brancher les deux cartes et confirmer `Liaison: OK`.
4. Faire tourner les deux servos sans charge mécanique.
5. Tester frein, neutre et accélération.
6. Tester la direction gauche et droite.
7. Tester chaque jumper séparément.
8. Éteindre le TX et vérifier le retour automatique du RX au neutre.

## Sécurité

- Éloigner les roues du sol lors des premiers essais.
- Ne pas toucher une tringlerie de direction pendant un essai.
- Vérifier les masses communes.
- Utiliser une source de courant adaptée aux servos.
- Éviter un dépassement mécanique des tringleries.
- Vérifier systématiquement le failsafe avant une utilisation réelle.
