# BMX Gate

Firmware for a BMX start and timing system. There are two systems, and no unit has
a number: **all units of a kind run the same firmware**.

| System | Device | Board | Source |
|---|---|---|---|
| Start | Gate controller | ESP32-C3 Super Mini | `src/gate_controller/` |
| Start | Light indicator | ESP-01 (ESP8266) | `src/light_indicator/` |
| Timing | Countdown timer | ESP32-C3 Super Mini | `src/countdown_timer/` |
| Timing | Check point | ESP32-C3 Super Mini | `src/check_point/` |

**Building the start system?** A simple guide for people who do not work with
microcontrollers walks through six missions, from the parts list to the first
start, and installs the firmware from the browser (Chrome or Edge, no PlatformIO):
<https://dviviantoro.github.io/bmx-gate/>. The technical guide for engineers
(full wiring tables, the simulation, command-line flashing, the complete test
list) is at <https://dviviantoro.github.io/bmx-gate/engineers.html>. The site
source is in `docs/`.

```
START SYSTEM: two couples, one per gate

  gate controller ◄────── RS-485 ──────► gate controller
     │  ▲ pedal, volume, battery            │
     │  └─ speaker, magnetic switch         │
   ESP-NOW                                ESP-NOW
     ▼                                      ▼
  light indicator                        light indicator


TIMING SYSTEM: one timer, two check points

  check point ──ESP-NOW──► countdown timer ◄──ESP-NOW── check point
   (VL53L1X)                (display, buttons)           (VL53L1X)
```

## How the start system works

The two gate controllers are identical. Neither is fixed as master or slave. **The
pedal that is held decides**, and both gates then run the same start.

1. Hold a pedal for **0.5 s**. That controller becomes the master of this run.
2. The master picks a random delay of 2 to 6 s and sends it to the other controller
   over RS-485. It repeats the message every 80 ms, up to 8 times, until the other
   controller confirms.
3. Both gates play the "ready" voice and wait for the random delay.
4. Go: the gate drops, the light indicator runs red, yellow, yellow, green (100 ms
   steps), and the "go" sound plays.
5. After 4 s the magnet is energized again. The light turns off 5 s after green.

Because either pedal can start the run, the next run can be started from the other
gate. The foot switch must be released before it can start another run.

**Both pedals at once.** If both pedals reach 0.5 s at about the same moment, the
controller with the lower id stays master and the other follows it. The id comes
from the chip's MAC address and is printed at boot (`[BOOT] gate controller
1a2b3c4d`). This choice is arbitrary but always the same for the same two
controllers. A controller gives up its own start only before "go".

**Known limit of a tie.** The one case where the controllers can fail to agree is
both pedals reaching 0.5 s within the *same millisecond*. The first START messages
can then collide, and because the repeats have no random pause they can collide
every time. Each gate then runs on its own random delay, and the gates drop up to
about 4 s apart. The simulation (`./tools/run_simulation.sh --runs 5000 --pedal
both`) shows this in about 1 of 5 such exact ties. Pedals 1 ms apart never did it,
but a tie that close can leave the gates up to about 80 ms apart. This comes from
the simulation, not from hardware.

**Other gate missing.** If the other controller does not confirm, the master runs
its own gate alone. If the RS-485 cable is broken, each controller can still start
its own gate, and the gates are then **not** synchronized.

**Audio check.** If any sound file is missing or unreadable at boot, that
controller **disables starts** and keeps its gate held, because a gate must not
drop without the "ready" voice. It also stays silent on the bus, so the other
controller shows it as missing. The serial log says why.

**Volume.** 11 levels (0 to 10), kept through power cycles. Level 0 mutes the
"ready" voice too.

**Light indicator.** It lights up when its own gate controller sends "go". Which
controller that is, is set by pairing (below).

### Status LEDs of the gate controller

Three WS2818 LEDs. At boot all three show red, green, then blue.

| Color | LED 1: battery | LED 2: light indicator | LED 3: gate |
|---|---|---|---|
| Green | 11.4 V or more | answering | ready, the other gate answers |
| Yellow | 10.8 V or more | | ready, the other gate is **not** heard |
| Red | 10.2 V or more | **not** answering, or not paired | |
| Blinking red | below 10.2 V | | audio fault, starts disabled |
| White | | | this gate started the run |
| Blue | | | following the other gate's start |
| Purple | no reading (below 5 V) | not checked yet | just powered up, nothing heard yet |

## How the timing system works

One countdown timer and two check points. The check points are identical: **the
first one crossed starts the timer and the other one stops it**, so riders can go
in either direction.

**Check point.** A VL53L1X sensor looks across the track. Anything closer than the
set distance counts as a crossing. The distance is 1 to 5 m (default 3 m). The one
button steps 1, 2, 3, 4, 5 and back to 1, and the choice is kept through power
cycles.

An object must be seen twice in a row, and the zone must then be empty for 0.3 s
and 2 s must have passed before the next crossing counts. At power-up the check
point arms only after the zone is clear, so something always in view cannot
trigger it.

Each crossing is sent to the timer with a sequence number and retried up to 6
times, 10 ms apart, until the radio confirms delivery. The timer drops repeats of
the same number.

**Countdown timer.**

| Event | Result |
|---|---|
| A check point is crossed while ready | the timer starts |
| The **other** check point is crossed while running | the timer stops and shows the result |
| The same check point is crossed again while running | ignored |
| The count-down reaches zero | shows `00:00` blinking (expired) |
| Any crossing after it stopped or expired | ignored, until reset |

The display shows `SS:CC`, seconds and hundredths, up to 99.99 s.

| Button | While ready | While running or finished |
|---|---|---|
| Reset | stays ready | back to ready |
| Mode | switches between counting down from the preset (shows `dn`) and counting up (shows `UP`) | ignored |
| Time + / Time − | changes the preset by 1 s, 1 to 99 s (hold to repeat); default 30 s | ignored |

Preset and mode are kept through power cycles. When counting up, the display stops
at 99.99 and blinks.

The timer learns its two check points by their ids: the first one it hears is
check point A, the next one B. A third check point sending to the same timer is
ignored.

### Status LEDs of the timing devices

Three WS2818 LEDs on each device. At boot all three show red, green, then blue.

| Color | Check point LED 1: battery | Check point LED 2: sensor | Check point LED 3: timer link |
|---|---|---|---|
| Green | 11.4 V or more | armed, nothing inside the set distance | timer answers |
| Yellow | 10.8 V or more | **blocked**: something stays inside the set distance, so lower it or aim elsewhere | |
| Red | 10.2 V or more | sensor not answering | timer does **not** answer, or not paired |
| Blinking red | below 10.2 V | | |
| White | | object inside the zone, or a crossing being sent | |
| Blue, blinking | | the set distance: N blinks for N metres, after the button is pressed | |
| Purple | no reading | starting, or waiting for the zone to clear | not checked yet |

| Color | Timer LED 1: check point A | Timer LED 2: check point B | Timer LED 3: state |
|---|---|---|---|
| Green | heard recently | heard recently | ready |
| Blue | | | running |
| White | | | stopped, result shown |
| Blinking red | | | expired |
| Red | not heard for 3.5 s | not heard for 3.5 s | |
| Purple | not heard yet (first 5 s) | not heard yet (first 5 s) | |

The timer has no battery indicator. The check point battery thresholds are for a
3S lithium-ion pack; change `BAT_*_V` in `config.h` for other batteries.

### Accuracy and limits of the timing system

- **The accuracy is about ±0.05 s, not 0.01 s.** The display shows hundredths, but
  the sensor reads every 33 ms and the radio adds a few milliseconds, at each
  check point. Do not use it for official timing.
- **5 m is beyond what the sensor is specified for.** The VL53L1X reaches about 4 m
  at best, in the dark, and far less in bright sunlight. Test the reading at your
  real distance and light, and use a shorter distance if it is unreliable.
- A crossing the sensor misses, such as a fast or small target, starts or stops
  nothing. If delivery fails 6 times the crossing is lost, and the timer does not
  tell you. Watch LED 3 on the check point and the serial log.
- The sensor detects anything inside the set distance, including people.
- If the second check point misses the rider, the timer keeps running until reset
  or expiry.

## Build and flash

Needs [PlatformIO](https://platformio.org). There is one environment per kind of
device, so every unit of a kind gets the same firmware:

| Device | Environment |
|---|---|
| Gate controller | `gate_controller` |
| Light indicator | `light_indicator` |
| Countdown timer | `countdown_timer` |
| Check point | `check_point` |

```sh
pio run                                        # build all four

pio run -e gate_controller -t uploadfs         # audio, once per gate controller
pio run -e gate_controller -t upload           # firmware
pio run -e light_indicator -t upload
pio run -e countdown_timer -t upload
pio run -e check_point -t upload               # for both check points

pio device monitor                             # serial log, 115200 baud
./tools/run_host_tests.sh                      # logic checks, no hardware needed
./tools/run_simulation.sh                      # one start of both gates, as a timeline
./tools/build_web_firmware.sh                  # rebuild docs/firmware for the browser installer
node --test tools/web_tests/serial_helper.test.mjs   # the guide's USB helper, against a fake board
```

### Browser installer

The guide's install buttons flash `docs/firmware/` with
[ESP Web Tools](https://github.com/esphome/esp-web-tools) (a copy of version 10.5.2
is in `docs/vendor/`). **That folder holds compiled firmware, so it goes stale
whenever the firmware changes.** After a firmware change run
`./tools/build_web_firmware.sh` and commit `docs/firmware/` with it. The script
builds the three images (light indicator, gate controller, speaker test), takes
the flash offsets from PlatformIO and the compiled partition table, and refuses
to write images that overlap, do not fit their partition or have the wrong
ESP-01 flash mode. It does not erase the board, so a gate controller keeps its
saved pairing.

The light indicator is built with flash mode DOUT (`platformio.ini`), because the
`esp01` board profile defaults to QIO, which some ESP-01 flash chips cannot boot.

The buttons that read the light's address and pair the gate controller
(`docs/site/serial-helper.js`) are tested only against a fake serial port, and the
installer has not been run on real boards.

### Testing the audio output

`gate_controller_test` is a separate bench firmware for a gate controller. It
needs only the DAC, amplifier and speaker, with no buttons or foot switch.

```sh
pio run -e gate_controller_test -t uploadfs    # sounds, including the test tone
pio run -e gate_controller_test -t upload
pio device monitor
```

It plays every sound at volume 1, then all of them again one step louder, up to
volume 10, and then starts over:

1. test tone (1 kHz, 2 s)
2. "ready"
3. "go"
4. "master"

One volume step takes about 16 s and the whole run under 3 minutes. The serial
monitor shows the volume and file being played. The pins and the volume curve
are the same as in the real firmware.

**The magnet stays released while the test runs**, so keep riders off the gate.
Afterwards, put the real firmware back with `pio run -e gate_controller -t upload`.
The sounds can stay as they are.

Volume 1 is very quiet. If the monitor shows the volume going up but you still
hear nothing, check the DAC and amplifier power, the common ground, the three I2S
wires and the speaker.

### Pairing

Units that send to one specific device are paired once, from the serial monitor
(115200 baud). The address is kept through power cycles, so the same firmware
works on every unit. Each device prints its own MAC address at boot, as
`MAC AA:BB:CC:DD:EE:FF`.

| Unit | Pair it with | Type on that unit's serial monitor |
|---|---|---|
| Gate controller | its light indicator | `pair <light indicator MAC>` |
| Check point (both) | the countdown timer | `pair <countdown timer MAC>` |

Other commands: `peer` shows the saved address, `unpair` forgets it. A controller
or check point that is not paired shows red on its link LED. A gate controller
that is not paired still drops its gate, but its light stays dark.

The light indicator and the countdown timer need no pairing. Each gate controller
sends only to its own light indicator, and each timer receives only from the
check points that were paired with it, so several sets can work side by side.

### Setting up a timing set

1. Flash the timer. Note the MAC it prints at boot.
2. Flash both check points and run `pair <timer MAC>` on each.
3. Mount each check point so the sensor looks across the track, set the distance
   with the button, and check that LED 2 is green with nothing in front of it.
4. Both check point LEDs on the timer turn green.

### Setting up a gate

1. Flash the gate controller and upload its audio. Flash the light indicator and
   note the MAC it prints.
2. On the gate controller, run `pair <light indicator MAC>`.
3. Connect the two gate controllers with RS-485. LED 3 on each turns green.

### Changing the sounds

Replace the MP3 in `assets/`, run `tools/convert_audio.sh` (needs `ffmpeg`), then
run `-t uploadfs` on each gate controller.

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

The colors are in [Status LEDs of the gate controller](#status-leds-of-the-gate-controller).
If red and green are swapped at boot, change `STATUS_LED_ORDER` in `config.h`. Power
the LEDs at the voltage your LED module is rated for (the diagram assumes a 5 V
module).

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

## Safety and known limits

Read these before putting riders on the gate.

- **The gate drops when the magnet loses power.** That includes a flat battery,
  a reset, a crash, a firmware upload and the moment of power-up. Treat the gate
  as unsafe to load unless the controller has finished booting, or add a
  mechanical lock. This firmware has no loop watchdog, because with this wiring a
  watchdog reset would itself drop the gate.
- **Either pedal starts both gates.** Anyone at either pedal can start a run, and
  the other gate drops too. There is no abort once a run has started.
- **Two pedals in the same millisecond can leave the gates seconds apart.** See
  "Known limit of a tie" above.
- **If the RS-485 link fails, the gates are not synchronized.** Each controller
  then starts its own gate from its own pedal. LED 3 turns yellow when the other
  gate is not heard.
- **No retry on the light.** If the "go" packet is lost, the gate still drops and
  the light stays dark. LED 2 shows the link state but does not block a start.
- **RS-485 messages have no checksum.** Format, sender and delay range are
  checked.
- **ESP-NOW is not encrypted or authenticated.** Anyone nearby with an ESP board
  could trigger a light indicator or send crossings to a timer. They cannot drop
  a gate this way.
- **A low battery does not block starts.** LED 1 only warns. A battery that runs
  flat drops the gate.
- **Pairing needs a computer.** The address can only be changed over USB.
- Nothing here has been tested on hardware.

## Checklist before use

Run with no rider on the gate.

- [ ] MOSFET polarity is correct: gate held after boot, drops on "go"
- [ ] What the gate does on power-up, power loss and reset is acceptable
- [ ] All three sounds play, and volume buttons work
- [ ] Each gate controller is paired with its own light indicator
- [ ] Holding a pedal for 0.5 s starts both gates, from either gate
- [ ] Holding both pedals together still gives one start, and both gates drop together
- [ ] Both gates drop together; check with slow-motion video
- [ ] Each controller triggers its own light: red, yellow, yellow, green rings
- [ ] All 48 ring LEDs show the correct color, with no flicker over many runs
- [ ] Status LEDs show the right colors, with no flicker
- [ ] Battery voltage is calibrated against a multimeter
- [ ] LED 2 turns red when the light indicator is off, green when it is back
- [ ] LED 3 turns yellow when RS-485 is unplugged, green when it is back
- [ ] Unplugging RS-485: each pedal starts only its own gate
- [ ] Repeated starts on battery, with the magnet connected, cause no resets

Timing system, also without a rider:

- [ ] Both check points are paired with the timer, and both timer link LEDs are green
- [ ] A hand through one check point starts the timer; the other check point stops it
- [ ] The same in the other direction
- [ ] A hand through the same check point twice does nothing
- [ ] Reset, mode and time buttons work, and settings survive a power cycle
- [ ] LED 2 on each check point turns white when crossed and yellow when blocked
- [ ] The distance button blinks the right number of times, and the sensor detects
      at that distance in your real light
- [ ] Switching a check point off turns its timer LED red within 4 s
- [ ] Run 100 crossings: none is missed or counted twice

## Project layout

```
src/gate_controller/    gate controller firmware, settings in config.h
src/light_indicator/    light indicator firmware, settings in config.h
src/countdown_timer/    timer firmware, settings in config.h
src/check_point/        check point firmware, settings in config.h
src/gate_controller_test/  bench test of the gate controller's audio output
lib/gate_protocol/      gate and light messages, and the logic that decides who starts
lib/timing_core/        check point messages, timer state machine, crossing detector
lib/device_status/      battery monitor, status LEDs, buttons and pairing, shared by the ESP32-C3 devices
lib/tm1637_display/     driver for the 4-digit 7-segment display
lib/wav_file/           WAV header reader for the gate controller and its audio test
assets/                 source audio (MP3)
data/                   audio as flashed to the gate controller (WAV)
tools/                  convert_audio.sh, run_host_tests.sh, run_simulation.sh, build_web_firmware.sh, web_tests/ and the code behind them
docs/                   build guide website (GitHub Pages): simple guide (index.html), engineers' guide, firmware/ for the
                        browser installer, vendor/esp-web-tools, wiring diagrams (PNG, with editable SVG) and module photos
```
