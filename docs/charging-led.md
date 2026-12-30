# Charging light (patch 0423) — never run on a phone

Off unless boot-arg `heroled=1`.

- Charging: violet; another colour with `heroledrgb=0xRRGGBB` (blue: `0x0000ff`).
- Full: green.
- 15% or less and unplugged: red, blinking.

Updated with the 30 s charger check, so it lags plug and unplug by up to that. Dim on purpose. No notification
blinking. Log: `HEROLTE LED:`. Boot arguments must stay under 608 characters in all.
