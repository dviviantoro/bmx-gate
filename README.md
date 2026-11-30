# BMX Gate

Firmware for a two-gate BMX start system. Each gate has two devices.

| Device | Board | Source |
|---|---|---|
| Gate controller | ESP32-C3 Super Mini | `src/gate_controller/` |
| Light indicator | ESP-01 (ESP8266) | `src/light_indicator/` |

```
foot switch ──► gate controller ──► MOSFET ──► magnetic switch (gate)
volume +/-  ──►       │         ──► I2S DAC ──► amplifier ──► speaker
other gate ◄─RS-485─►─┘         ──ESP-NOW──► light indicator ──► LED strip
```

## Layout

```
src/gate_controller/    controller firmware, settings in config.h
src/light_indicator/    light firmware, settings in config.h
lib/gate_protocol/      messages shared by both devices
assets/                 source audio (MP3)
data/                   audio as flashed to the controller (WAV)
tools/convert_audio.sh  rebuilds data/ from assets/
docs/                   wiring diagram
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

![Gate controller wiring on the ESP32-C3 Super Mini](docs/gate-controller-wiring.svg)

Pin positions follow the
[Random Nerd Tutorials ESP32-C3 Super Mini guide](https://randomnerdtutorials.com/getting-started-esp32-c3-super-mini/).
The layout can differ between manufacturers, so check the labels printed on your
board. The diagram shows signals and the board's own power pins. Connect power
and ground to every module as well.

| Signal | Pin | Wiring |
|---|---|---|
| Foot switch | GPIO3 | HIGH = pressed, external 10k pull-down |
| MOSFET gate | GPIO4 | HIGH = gate held, LOW = gate drops; add a gate pull-down |
| Volume up | GPIO2 | button to GND, 10k pull-up |
| Volume down | GPIO8 | button to GND, 10k pull-up |
| RS-485 RO / DI | GPIO0 / GPIO1 | for a module without auto direction, enable `DE_485` (GPIO21) |
| I2S BCLK / LRC / DIN | GPIO5 / GPIO6 / GPIO10 | to the DAC |

Board notes:

- **Strapping pins.** GPIO2, GPIO8 and GPIO9 affect how the board boots. Do not
  hold a volume button while powering up or resetting.
- **Onboard LED.** It shares GPIO8 with volume down and is active low, so it
  should light while that button is pressed. The firmware does not otherwise
  use it.
- **BOOT button (GPIO9).** Not used by the firmware. If an upload does not start,
  hold BOOT, press and release RESET, then release BOOT.
- **GPIO21** is also the default UART TX pin and may toggle during boot. Check
  this if you use it for `DE_485`.
- **Build profile.** `platformio.ini` uses the `lolin_c3_mini` board profile.

> **Do not connect USB-C while the 5V pin is powered from the stepdown.** Turn
> off or disconnect the external 5 V before flashing or using the serial monitor.

Power follows the system diagram: USB-C or the 12 V PSU (through a 12 V to 5 V
stepdown) feeds the 5 V to 12 V charger and the 12 V battery. The switched 12 V
output feeds the 12 V to 5 V stepdown for the controller. The MOSFET takes 12 V
to drive the magnetic switch. Fit a flyback diode across the magnet coil, and
join all grounds.

### Light indicator

| Signal | Pin | Wiring |
|---|---|---|
| LED data | GPIO2 | 330 Ω in series, no pull-down |
| CH_PD, RST, GPIO0 | | 10k pull-up to 3.3 V |
| Power | VCC | 3.3 V regulator, 500 mA or more |

The 64-LED strip takes 5 V directly (3 A or more) with a 1000 µF capacitor, and
shares ground with the ESP-01.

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
| RS-485, 115200 8N1 | `bmx_gate_N,you_are_slave,` | master heartbeat, every 1 s |
| RS-485, 115200 8N1 | `bmx_gate_N,<ms>,` | start a run with this delay |

## Safety and known limits

Read these before putting riders on the gate.

- **The gate drops when the magnet loses power.** That includes a flat battery,
  a reset, a crash, a firmware upload and the moment of power-up. Treat the gate
  as unsafe to load unless the controller has finished booting, or add a
  mechanical lock. This firmware has no loop watchdog, because with this wiring a
  watchdog reset would itself drop the gate.
- **No abort.** Once started, a run cannot be cancelled from a button.
- **No retry or confirmation on the light.** If the ESP-NOW packet is lost, the
  gate still drops and the light stays dark.
- **RS-485 messages have no checksum.** Format, sender and delay range are
  checked.
- **A run does not confirm the other gate.** If the cable is broken, each
  controller becomes master and the gates start independently.
- **ESP-NOW is not encrypted or authenticated.** Anyone nearby with an ESP board
  could trigger the light. They cannot trigger the gate this way.
- **No battery monitoring.**

## Checklist before use

Run with no rider on the gate.

- [ ] MOSFET polarity is correct: gate held after boot, drops on "go"
- [ ] What the gate does on power-up, power loss and reset is acceptable
- [ ] All three sounds play, and volume buttons work
- [ ] Each controller triggers its own light, in the right segment order
- [ ] Both gates drop together; check with slow-motion video
- [ ] With both powered up together, only gate 1 ends up master
- [ ] Unplugging and replugging RS-485 recovers to one master
- [ ] Repeated starts on battery, with the magnet connected, cause no resets
