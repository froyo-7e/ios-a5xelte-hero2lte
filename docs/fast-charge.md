# Fast charging (9 V), patch 0422 — never run on a phone

Off unless boot-arg `herochgafc=1`. Tries Samsung AFC first, then Quick Charge 2.0 (e.g. a Redmi 33 W adapter); others stay
at 5 V. The sequence is Samsung's (GPL `max77854-muic-afc.c`), polled. Checked only against a fake adapter
on a computer.

It asks for 9 V when the SoC is under 50 C and goes back to 5 V at 50 C or above (checked every 30 s). The battery
temperature (0424) is taken from the fuel gauge: at 39.0 C it goes back to 5 V and 1000 mA input, until under 37.0 C;
without a reading there is no 9 V. That reading is not proven to follow the real battery -- compare the logged value
with a warm and a cold phone before trusting it. And the charge current limit is left as S-Boot set it. So: first tries with the phone on a
table, watched, warm to the touch = unplug. Log lines: `HEROLTE AFC:`.

On the lock screen, with `herosb=1` and this build's `libherosb.dylib`, `NN% Charged` reads `Fast Charge: NN%` while at
9 V (English only; `fastcharge.off` in the drop turns it off). The 9 V request happens at the next 30 s charger check,
so the text right at plug-in may still say `Charged`.

**Battery temperature (patch 0427, never run on a phone).** The gauge value above stays at 28.0 C under iOS, so 0427 reads
the battery's thermistor on the SoC's ADC (Samsung's channel 1 and conversion table) instead. It is on with `herochgafc=1`;
if the ADC gives no reading, there is no 9 V. `herobattadc=0` goes back to the gauge (then only the SoC 50 C limit is
real). `herobattadc=1` without fast charge only logs the reading: `HEROLTE BATT ADC:`. Do that first, and check that the
number is near room temperature when cold and rises when the phone is warm. The boot line must stay under 608 characters.
