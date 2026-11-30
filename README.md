# BMX Gate

Firmware for a two-gate BMX start system. Each gate has two devices.

| Device | Board | Source |
|---|---|---|
| Gate controller | ESP32-C3 Super Mini | `src/gate_controller/` |
| Light indicator | ESP-01 (ESP8266) | `src/light_indicator/` |

```
foot switch ──► gate controller ──► MOSFET ──► magnetic switch (gate)
volume +/-  ──►       │         ──► I2S DAC ──► amplifier ──► speaker
other gate ◄─RS-485─►─┤         ──ESP-NOW──► light indicator ──► 4 LED rings
battery     ─────────►─┘         ──► 3 status LEDs
```

## Layout

```
src/gate_controller/    controller firmware, settings in config.h
src/light_indicator/    light firmware, settings in config.h
lib/gate_protocol/      messages shared by both devices
assets/                 source audio (MP3)
data/                   audio as flashed to the controller (WAV)
tools/convert_audio.sh  rebuilds data/ from assets/
docs/                   wiring diagrams (PNG, with editable SVG)
docs/images/            reference photos of the modules
```

## Build and flash

Needs [PlatformIO](https://platformio.org). Each physical device has its own
environment. The number is the gate it belongs to.

| Device | Gate 1 | Gate 2 |
|---|---|---|
| Gate controller | `gate_controller_1` | `gate_controller_2` |
| Light indicator | `light_indicator_1` | `light_indicator_2` |

```sh
pio run                                        # build all four

pio run -e gate_controller_1 -t uploadfs       # audio, once per controller
pio run -e gate_controller_1 -t upload         # firmware

pio run -e light_indicator_1 -t upload
pio device monitor -e gate_controller_1        # serial log, 115200 baud
```

The two controllers must be flashed with different gate numbers. With the same
number they ignore each other.

### Pairing a light indicator

1. Flash it and open the serial monitor. It prints its MAC address at boot.
2. Put that address in `LIGHT_MAC` for the same gate in
   `src/gate_controller/config.h`.
3. Flash that gate's controller again.

### Changing the sounds

Replace the MP3 in `assets/`, run `tools/convert_audio.sh` (needs `ffmpeg`), then
run `-t uploadfs` on each controller.

## Wiring

### Gate controller

![Gate controller wiring on the ESP32-C3 Super Mini](docs/gate-controller-wiring.png)

The board is shown from the **component side**, with USB-C at the top
([SVG](docs/gate-controller-wiring.svg)). Manufacturers vary, so check each pin
against the labels on your board. The diagram shows signals and the main power
connections; every module also needs its own power and ground.

| Signal | Pin | Wiring |
|---|---|---|
| Battery voltage | GPIO0 | divider from the switched 12 V: 100k on top, 20k to GND, 100 nF across the 20k |
| RS-485 DI | GPIO1 | through level converter channel 2 |
| Volume up | GPIO2 | button to GND, 10k pull-up to 3.3 V |
| Foot switch | GPIO3 | HIGH = pressed, external 10k pull-down |
| MOSFET gate | GPIO4 | direct; HIGH = gate held, LOW = gate drops; add a gate pull-down |
| I2S BCLK / LRC / DIN | GPIO5 / GPIO6 / GPIO10 | direct to the DAC |
| Status LED data | GPIO7 | through level converter channel 1 |
| Volume down | GPIO8 | button to GND, 10k pull-up to 3.3 V |
| RS-485 RO | GPIO20 | through level converter channel 3 |
| RS-485 DE + RE (optional) | GPIO21 | through level converter channel 4; enable `DE_485` in `config.h` |

#### Logic level converter

Both devices use this 4-channel board:

<img src="docs/images/logic-level-converter.png" alt="4-channel logic level converter, HV pins on top and LV pins on the bottom" width="300">

In the wiring diagrams it is turned so the LV pins are on the left and the HV
pins on the right. Connect LV to 3.3 V, HV to 5 V and both GND pins to the
common ground. On the gate controller the channels are:

| Channel | 3.3 V side | 5 V side | Direction |
|---|---|---|---|
| 1 | GPIO7 | status LED DIN | to 5 V |
| 2 | GPIO1 | RS-485 DI | to 5 V |
| 3 | GPIO20 | RS-485 RO | to 3.3 V |
| 4 | GPIO21 | RS-485 DE + RE | to 5 V |

- This assumes a **5 V RS-485 module**. Channel 3 keeps its 5 V output off the
  ESP32-C3.
- The DAC and MOSFET are connected directly. Check that your MOSFET module
  switches fully from a 3.3 V signal.
- **Check the LED data channel.** See [LED data through the
  converter](#led-data-through-the-converter).
- The board pulls idle lines HIGH. If you use channel 4, RS-485 transmit
  may be enabled while the ESP32-C3 boots, which can disturb the other gate.
  A module with automatic direction control avoids this.

#### LED data through the converter

This applies to the status LEDs and to the light indicator rings. The board in
the photo has 10k pull-up resistors (marked 103) and small transistors marked J1,
typically BSS138. The 5 V side rises only as fast as the pull-up can charge the
line, which is marginal for the 800 kHz LED signal.

1. Add a **2.2k resistor from HV1 to 5 V**, as drawn in both diagrams. It makes
   the rising edge faster. Keep the data wire short.
2. If LEDs still flicker, stay dark or show wrong colors, replace this channel
   with a **74AHCT125** buffer powered from 5 V.

Neither option has been tested on this hardware.

#### Status LEDs

Three WS2818 LEDs. At boot all three show red, green, then blue. If red and
green are swapped, change `STATUS_LED_ORDER` in `config.h`. Power them at the
voltage your LED module is rated for (the diagram assumes a 5 V module).

| Color | LED 1: battery | LED 2: light indicator | LED 3: gate |
|---|---|---|---|
| Green | 11.4 V or more | answering | master, other gate answering |
| Blue | | | slave, following the master |
| Yellow | 10.8 V or more | | master, other gate **not** heard |
| Red | 10.2 V or more | **not** answering | |
| Blinking red | below 10.2 V | | audio fault, starts disabled |
| White | | | start in progress |
| Purple | no reading (below 5 V) | not checked yet | waiting for a master |

On LED 3, the foot switch works only when this controller is master (green or
yellow). LED 2 shows that the light indicator's radio receives packets. It
cannot tell whether the LED rings work.

#### Battery monitor

The default thresholds suit a **3S lithium-ion pack** (12.6 V full). Change
`BAT_*_V` in `config.h` for lead-acid or other batteries. They are approximate,
because voltage sags under load and rises while charging.

To calibrate (no rider on the gate):

1. Disconnect the stepdown output from the board's 5V pin. Leave the battery
   divider and the grounds connected.
2. Connect the board's USB-C to the computer and open the serial monitor.
3. Compare the `[BATTERY]` voltage (logged every 30 s) with a multimeter on the
   switched 12 V.
4. Set `BAT_CALIBRATION` in `config.h` to its current value × multimeter volts ÷
   logged volts, then flash again.

#### Board notes

- **Strapping pins.** GPIO2, GPIO8 and GPIO9 affect how the board boots. Do not
  hold a volume button while powering up or resetting.
- **Onboard LED.** It shares GPIO8 with volume down and is active low, so it
  should light while that button is pressed. The firmware does not otherwise
  use it.
- **BOOT button (GPIO9).** Not used by the firmware. If an upload does not start,
  hold BOOT, press and release RESET, then release BOOT.
- **GPIO21** is also the default UART TX pin and may toggle during boot. Check
  this if you use it for `DE_485`.
- Board behavior is from the
  [Random Nerd Tutorials ESP32-C3 Super Mini guide](https://randomnerdtutorials.com/getting-started-esp32-c3-super-mini/).
- **Build profile.** `platformio.ini` uses the `lolin_c3_mini` board profile.

> **Do not connect USB-C while the 5V pin is powered from the stepdown.** Turn
> off or disconnect the external 5 V before flashing or using the serial monitor.

Power follows the system diagram: USB-C or the 12 V PSU (through a 12 V to 5 V
stepdown) feeds the 5 V to 12 V charger and the 12 V battery. The switched 12 V
output feeds the 12 V to 5 V stepdown for the controller. The MOSFET takes 12 V
to drive the magnetic switch. Fit a flyback diode across the magnet coil, and
join all grounds.

### Light indicator

![Light indicator wiring: ESP-01, logic level converter and four LED rings](docs/light-indicator-wiring.png)

The ESP-01 is drawn from the component side with the antenna to the left
([SVG](docs/light-indicator-wiring.svg)). It is a drawing, not a photo; its
header follows this pinout:

![ESP-01 pinout by mischianti.org](docs/images/esp01-pinout-mischianti.png)

*ESP-01 pinout by [mischianti.org](https://www.mischianti.org), licensed CC
BY-NC-ND and shown unmodified.*

| ESP-01 pin | Wiring |
|---|---|
| 3V3 | 3.3 V regulator, 500 mA or more |
| GND | common ground |
| GPIO2 | LED data, to level converter LV1; no pull-down |
| EN (CH_PD), RST, GPIO0 | each 10k pull-up to 3.3 V |
| TX (GPIO1), RX (GPIO3) | 3.3 V USB serial adapter, for flashing and the log |

To flash, hold GPIO0 to GND while powering up.

| Level converter pin | Wiring |
|---|---|
| LV | 3.3 V from the regulator |
| HV | 5 V supply |
| GND (both) | common ground |
| LV1 | ESP-01 GPIO2 |
| HV1 | 2.2k to 5 V, then 330 Ω in series to ring 1 DIN |

Channels 2 to 4 are not used.

**LED rings.** Four WS2818 12-bit rings, 48 LEDs in total. Chain DOUT of each
ring to DIN of the next:

| Ring | Color | LEDs |
|---|---|---|
| 1 | red | 0–11 |
| 2 | yellow | 12–23 |
| 3 | yellow | 24–35 |
| 4 | green | 36–47 |

Connect each ring's 5V and GND to the supply (3 A or more), with a 1000 µF
capacitor close to ring 1. The wiring assumes **5 V rings**. Check the rating of
yours before applying power. If red and green are swapped, change `LED_ORDER` in
`src/light_indicator/config.h`.

## How it works

**Roles.** A controller that hears nothing on RS-485 becomes master: gate 1 after
5 s, gate 2 after 7 s. If both are master, gate 2 steps down. Only the master's
foot switch starts a run.

**Start sequence.** Hold the foot switch for 0.5 s.

1. The master picks a delay of 2–6 s and sends it to the other gate.
2. Both play the "ready" voice.
3. Both wait for the random delay.
4. Go: the gate drops, the light runs red → yellow → yellow → green (100 ms
   steps), and the "go" sound plays.
5. After 4 s the magnet is energized again. The light turns off 5 s after green.

The foot switch must be released before it can start another run.

**Audio check.** If any sound file is missing or unreadable at boot, the
controller **disables starts** and keeps the gate held, because a gate must not
drop without the "ready" voice. The serial log says why. That controller never
becomes master, so in a two-gate setup the other gate can still run on its own.

**Volume.** 11 levels (0–10), kept through power cycles. Level 0 mutes the
"ready" voice too.

**Messages** (defined in `lib/gate_protocol/gate_protocol.h`):

| Link | Message | Meaning |
|---|---|---|
| ESP-NOW, channel 1 | `bmx_gate_N,1,` | run the light sequence |
| ESP-NOW, channel 1 | `bmx_gate_N,0,` | link check every 1 s, no action |
| RS-485, 115200 8N1 | `bmx_gate_N,you_are_slave,` | master heartbeat, every 1 s |
| RS-485, 115200 8N1 | `bmx_gate_N,<ms>,` | start a run with this delay |
| RS-485, 115200 8N1 | `bmx_gate_N,ack,` | slave's answer to a heartbeat; not sent if its audio failed |

## Safety and known limits

Read these before putting riders on the gate.

- **The gate drops when the magnet loses power.** That includes a flat battery,
  a reset, a crash, a firmware upload and the moment of power-up. Treat the gate
  as unsafe to load unless the controller has finished booting, or add a
  mechanical lock. This firmware has no loop watchdog, because with this wiring a
  watchdog reset would itself drop the gate.
- **No abort.** Once started, a run cannot be cancelled from a button.
- **No retry on the light.** If the "go" packet is lost, the gate still drops and
  the light stays dark. LED 2 shows the link state but does not block a start.
- **RS-485 messages have no checksum.** Format, sender and delay range are
  checked.
- **A run does not need the other gate.** If the cable is broken, each
  controller becomes master (LED 3 yellow) and the gates start independently.
- **ESP-NOW is not encrypted or authenticated.** Anyone nearby with an ESP board
  could trigger the light. They cannot trigger the gate this way.
- **A low battery does not block starts.** LED 1 only warns. A battery that runs
  flat drops the gate.

## Checklist before use

Run with no rider on the gate.

- [ ] MOSFET polarity is correct: gate held after boot, drops on "go"
- [ ] What the gate does on power-up, power loss and reset is acceptable
- [ ] All three sounds play, and volume buttons work
- [ ] Status LEDs show the right colors, with no flicker
- [ ] Battery voltage is calibrated against a multimeter
- [ ] LED 2 turns red when the light indicator is off, green when it is back
- [ ] LED 3 turns yellow on the master when RS-485 is unplugged
- [ ] Each controller triggers its own light: red, yellow, yellow, green rings
- [ ] All 48 ring LEDs show the correct color, with no flicker over many runs
- [ ] Both gates drop together; check with slow-motion video
- [ ] With both powered up together, only gate 1 ends up master
- [ ] Unplugging and replugging RS-485 recovers to one master
- [ ] Repeated starts on battery, with the magnet connected, cause no resets
