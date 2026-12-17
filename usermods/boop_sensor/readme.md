# Boop sensor

Tap the lamp to switch it on or off, step to the next pattern, or load a preset. Made for bare 2-leg
spring shock switches (SW-18010P / SW-18020P style) on the Newsheen puck.

| Place | Legs | Next to I2S parts on J3 |
|---|---|---|
| Back pads | `02 CHG_CNTRL` (GPIO2) + the `GND` pad beside it | any: mic, amp or both |
| J3 header | `35_SDA` + `36_SCL` (GPIO36 is driven low) | mic only |

Both places can be watched at once. The WLEDkitty puck build watches only the back pads, so set `header-pin`
to 35 for a sensor on J3. Either leg can go in either hole or pad. No resistor is needed.

Settings are under Config > Usermods > BoopSensor: `action`, `preset`, `pause-ms` (how long the sensor is
ignored after a boop), `min-edges` (sensitivity) and the pins (-1 = not used). The Info page shows the boop
count and each input's edge count, which helps when finding the best spot for the sensor.

Test the action without a sensor: send `{"boop":{"test":true}}` to `/json/state`.

Trigger rules: `boop_trigger.h`. Check them on a computer with
`c++ -std=c++11 -I. test/test_boop_trigger.cpp -o /tmp/t && /tmp/t`.
