# XMasLights_v2 wiring: SN74AHCT125N level shifter

The ESP32 drives the WS2811 string's data line at 3.3 V (about 3 V on the scope). When the string
runs from the external 5 V supply, the WS2811 chips need the data signal to reach about 70% of their
supply voltage (about 3.5 V), so 3.3 V doesn't register and the lights stay dark. It only worked from
USB because the ESP32's 5 V pin is closer to 4.6 V, which lowers that threshold.

An SN74AHCT125N between the ESP32 and the string converts the data signal to 5 V. No code changes
are needed: the sketch still drives **GPIO 19**.

## Parts

| Part | Notes |
|---|---|
| SN74AHCT125N | DIP-14. It must be **AHC*T***125, not AHC125: the T version accepts 3.3 V as a valid input while running on 5 V. |
| 0.1 µF ceramic capacitor | Across the chip's power pins (14 and 7), as close to the chip as possible. |
| 330 Ω resistor (300–500 Ω is fine) | In series on the data line to the string; reduces ringing. |
| Hookup wire | Including a ground wire between the ESP32 and the light supply. |

## Chip pinout

The notch or dot marks pin 1. Pins 1–7 run down the left side and 8–14 come back up the right side.

```
              ┌─────U─────┐
        1OE  1│           │14  VCC
        1A   2│           │13  4OE
        1Y   3│           │12  4A
        2OE  4│ 74AHCT125 │11  4Y
        2A   5│           │10  3OE
        2Y   6│           │9   3A
        GND  7│           │8   3Y
              └───────────┘
```

Only channel 1 (pins 1–3) is used. The OE (output enable) pins are active low: GND enables the
channel and +5 V disables it.

## Connections

| Chip pin | Name | Connect to | Why |
|---|---|---|---|
| 14 | VCC | **+5 V from the light supply** | Sets the output level to 5 V. Don't use the ESP32's 3V3 pin. |
| 7 | GND | **Common ground** | |
| 1 | 1OE | GND | Enables channel 1 |
| 2 | 1A | **ESP32 GPIO 19** | 3.3 V data in |
| 3 | 1Y | **330 Ω → string DATA in** | 5 V data out |
| 4, 10, 13 | 2OE, 3OE, 4OE | +5 V | Disables the unused channels |
| 5, 9, 12 | 2A, 3A, 4A | GND | Stops the unused inputs floating |
| 6, 8, 11 | 2Y, 3Y, 4Y | Nothing | |

Plus the **0.1 µF capacitor between pin 14 and pin 7**.

## Whole system

```
 5 V light supply
   (+) ──┬──────────────────────────────────────────── String +5V
         ├──── 74AHCT125 pin 14 (VCC), pins 4/10/13
         │
   (−) ──┴──┬───────────────────────────────────────── String GND
            ├──── 74AHCT125 pin 7 (GND), pins 1/5/9/12
            └──── ESP32 GND

 ESP32 GPIO 19 ──── 74AHCT125 pin 2 (1A)
 74AHCT125 pin 3 (1Y) ──[ 330 Ω ]──── String DATA in
```

### Rules

- **One common ground.** The supply's (−), the ESP32's GND, the chip's pin 7 and the string's GND
  must all be connected. Without a shared ground the data signal has no reference and the lights
  won't respond.
- **Never connect 5 V to the ESP32's 3V3 pin.** That pin is for 3.3 V only.
- **Powering the ESP32:** use USB, or connect the supply's +5 V to the board's **5V/VIN** pin. Do one
  or the other unless you know your board has a diode between USB and VIN.
- **Keep the chip near the string.** A short 5 V data run to the first LED is more reliable than a
  long one. The 3.3 V side (GPIO 19 to pin 2) can be longer.

## Checking it

With a scope on **pin 3** (or the string side of the resistor) while a pattern is running, you
should see the same pulse train as on GPIO 19, now reaching about **5 V** with sharp edges.

If the lights still don't light:

1. Check the common ground first.
2. Check for 5 V on pin 14 and 0 V on pins 1 and 7.
3. Confirm the chip is the AHC*T* version and is oriented correctly (pin 1 at the notch/dot).
4. Make sure the wire goes to the string's **input** end. Data only flows one way along the string.
   The input end is usually marked with an arrow or DI/DIN.

## Notes

- The sketch is set for WS2811, GRB colour order, 100 LEDs, brightness 60, data on GPIO 19.
- The first ESP32 tried with this project browned out (reset in a loop) as soon as its WiFi radio
  started, even with the lights disconnected. That board has a power fault; don't reuse it here.
