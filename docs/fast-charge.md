# Fast charging (9 V), patch 0422 — never run on a phone

Off unless boot-arg `herochgafc=1`. Tries Samsung AFC first, then Quick Charge 2.0 (e.g. a Redmi 33 W adapter); others stay
at 5 V. The sequence is Samsung's (GPL `max77854-muic-afc.c`), polled. Checked only against a fake adapter
on a computer.

It asks for 9 V when the SoC is under 50 C and goes back to 5 V at 50 C or above (checked every 30 s). The battery
thermistor is **not** read, and the charge current limit is left as S-Boot set it. So: first tries with the phone on a
table, watched, warm to the touch = unplug. Log lines: `HEROLTE AFC:`.

On the lock screen, with `herosb=1` and this build's `libherosb.dylib`, `NN% Charged` reads `Fast Charge: NN%` while at
9 V (English only; `fastcharge.off` in the drop turns it off). The 9 V request happens at the next 30 s charger check,
so the text right at plug-in may still say `Charged`.
