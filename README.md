# BMX Gate

Firmware for a two-gate BMX start system. Each gate has two devices.

| Device | Board | Source |
|---|---|---|
| Gate controller | ESP32-C3 Super Mini | `src/gate_controller/` |
| Light indicator | ESP-01 (ESP8266) | `src/light_indicator/` |
| Countdown timer | ESP32-C3 Super Mini | `src/countdown_timer/` |
| Check point | ESP32-C3 Super Mini | `src/check_point/` |

The gate controller and light indicator start riders. The countdown timer and two
check points time them: [Timing system](#timing-system).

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
src/countdown_timer/    timer firmware, settings in config.h
src/check_point/        check point firmware, settings in config.h
lib/gate_protocol/      gate controller and light messages
lib/timing_core/        check point messages, timer state machine, crossing detector
lib/device_status/      battery monitor, status LEDs and buttons used by the ESP32-C3 devices
lib/tm1637_display/     driver for the 4-digit 7-segment display
assets/                 source audio (MP3)
data/                   audio as flashed to the controller (WAV)
tools/convert_audio.sh  rebuilds data/ from assets/
tools/run_host_tests.sh checks the hardware-free logic on a computer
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

The timing devices have one timer and two check points (1 starts, 2 stops):

| Device | Environment |
|---|---|
| Countdown timer | `countdown_timer` |
| Check point 1, start | `check_point_1` |
| Check point 2, stop | `check_point_2` |

```sh
pio run                                        # build all four

pio run -e gate_controller_1 -t uploadfs       # audio, once per controller
pio run -e gate_controller_1 -t upload         # firmware

pio run -e light_indicator_1 -t upload
pio run -e countdown_timer -t upload
pio run -e check_point_1 -t upload
./tools/run_host_tests.sh                      # logic checks, no hardware needed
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

### Countdown timer

Wiring diagram: not drawn yet.

| Signal | Pin | Wiring |
|---|---|---|
| Reset button | GPIO0 | between the pin and GND |
| Mode button | GPIO1 | between the pin and GND |
| Time + button | GPIO3 | between the pin and GND |
| Time − button | GPIO4 | between the pin and GND |
| Status LED data | GPIO5 | through the level converter, as on the gate controller |
| Display CLK | GPIO6 | TM1637 module CLK |
| Display DIO | GPIO7 | TM1637 module DIO |

The buttons use the internal pull-ups. Power the **display module from 3.3 V**,
so its pull-ups match the ESP32-C3's 3.3 V pins. The three WS2818 LEDs and the
board's 5V pin come from 5 V, with the same level converter channel and 2.2k
pull-up as in [LED data through the
converter](#led-data-through-the-converter). The pins are a proposal; check them
against your board before wiring.

### Check point

Wiring diagram: not drawn yet.

| Signal | Pin | Wiring |
|---|---|---|
| Battery voltage | GPIO0 | divider from the battery: 100k on top, 20k to GND, 100 nF across the 20k |
| Distance button | GPIO3 | between the pin and GND |
| Status LED data | GPIO5 | through the level converter, as on the gate controller |
| Sensor SDA | GPIO6 | VL53L1X SDA |
| Sensor SCL | GPIO7 | VL53L1X SCL |

Power the **VL53L1X from 3.3 V**. Most breakout boards have their own I2C
pull-ups; if yours does not, add 4.7k pull-ups on SDA and SCL to 3.3 V. The
default I2C pins (GPIO8, GPIO9) are boot strapping pins, so others are used.
The battery divider assumes a battery of up to about 16 V (3S lithium-ion here).
**Do not connect a higher voltage to it.**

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

## Timing system

One countdown timer and two check points work together. Check point 1 starts the
timer and check point 2 stops it. Each check point sends its crossings to the
timer by ESP-NOW.

```
check point 1 ─┐
 (VL53L1X)     ├──ESP-NOW──► countdown timer ──► 4-digit display, 3 status LEDs
check point 2 ─┘
```

**Check point.** The sensor looks across the track. Anything closer than the set
distance counts as a crossing. The distance is 1 to 5 m (default 3 m). The one
button steps 1, 2, 3, 4, 5 and back to 1, and the choice is kept through power
cycles.

An object must be seen twice in a row, and the zone must then be empty for 0.3 s
and 2 s must have passed before the next crossing counts. At power-up the
check point arms only after the zone is clear, so something always in view cannot
trigger it.

Each crossing is sent with a sequence number and retried up to 6 times, 10 ms
apart, until the radio confirms delivery. The timer drops repeats of the same
number.

**Countdown timer.**

| Event | Result |
|---|---|
| Check point 1 crossed while ready | timer starts |
| Check point 2 crossed while running | timer stops and shows the result |
| Count-down reaches zero | shows `00:00` blinking (expired) |
| Any other crossing | ignored, until reset |

The display shows `SS:CC`, seconds and hundredths, up to 99.99 s.

| Button | Ready | While running or finished |
|---|---|---|
| Reset | stays ready | back to ready |
| Mode | switches between counting down from the preset (shows `dn`) and counting up (shows `UP`) | ignored |
| Time + / Time − | changes the preset by 1 s, 1 to 99 s (hold to repeat); default 30 s | ignored |

Preset and mode are kept through power cycles. When counting up, the display
stops at 99.99 and blinks.

#### Status LEDs of the timing devices

Three WS2818 LEDs on each device. At boot all three show red, green, then blue.

| Color | Check point LED 1: battery | Check point LED 2: sensor | Check point LED 3: timer link |
|---|---|---|---|
| Green | 11.4 V or more | armed, nothing inside the set distance | timer answers |
| Yellow | 10.8 V or more | **blocked**: something stays inside the set distance, so lower it or aim elsewhere | |
| Red | 10.2 V or more | sensor not answering | timer does **not** answer, or `TIMER_MAC` not set |
| Blinking red | below 10.2 V | | |
| White | | object inside the zone, or a crossing being sent | |
| Blue, blinking | | the set distance: N blinks for N metres, after the button is pressed | |
| Purple | no reading | starting, or waiting for the zone to clear | not checked yet |

| Color | Timer LED 1: check point 1 | Timer LED 2: check point 2 | Timer LED 3: state |
|---|---|---|---|
| Green | heard recently | heard recently | ready |
| Blue | | | running |
| White | | | stopped, result shown |
| Blinking red | | | expired |
| Red | not heard for 3.5 s | not heard for 3.5 s | |
| Purple | not heard yet (first 5 s) | not heard yet (first 5 s) | |

The timer has no battery indicator. The check point battery thresholds are for a
3S lithium-ion pack; change `BAT_*_V` in `config.h` for other batteries.

#### Setting up a set

1. Flash the timer. It prints its MAC address at boot.
2. Put that address in `TIMER_MAC` in `src/check_point/config.h`.
3. Flash `check_point_1` and `check_point_2`.
4. Mount each check point so the sensor looks across the track, set the distance
   with the button, and check LED 2 is green with nothing in front of it.

Several sets can work side by side, because each check point sends only to its own
timer's address.

#### Accuracy and limits

- **The accuracy is about ±0.05 s, not 0.01 s.** The display shows hundredths, but
  the sensor reads every 33 ms and the radio adds a few milliseconds, at each
  check point. Do not use it for official timing.
- **5 m is beyond what the sensor is specified for.** The VL53L1X reaches about
  4 m at best, in the dark, and far less in bright sunlight. Test the reading at
  your real distance and light, and use a shorter distance if it is unreliable.
- A crossing the sensor misses, such as a fast or small target, starts or stops
  nothing. If delivery fails 6 times the crossing is lost, and the timer does not
  tell you. Watch LED 3 on the check point and the serial log.
- The sensor detects anything inside the set distance, including people.
- Neither check point checks that the other is working. If check point 2 misses
  the rider, the timer keeps running until reset or expiry.
- Nothing here has been tested on hardware.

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

Timing system, also without a rider:

- [ ] Timer and both check points show green links, and the display reads the preset
- [ ] A hand through check point 1 starts the timer; check point 2 stops it
- [ ] A hand through check point 2 first, or twice through 1, does nothing
- [ ] Reset, mode and time buttons work, and settings survive a power cycle
- [ ] LED 2 on each check point turns white when crossed and yellow when blocked
- [ ] The distance button blinks the right number of times, and the sensor detects
      at that distance in your real light
- [ ] Switching a check point off turns its timer LED red within 4 s
- [ ] Run 100 crossings: none is missed or counted twice
