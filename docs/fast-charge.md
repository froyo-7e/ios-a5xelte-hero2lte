# Fast charging (9 V 1.67 A), patch 0422 — never run on a phone

Off unless boot-arg `herochgafc=1`. Needs an AFC ("Adaptive Fast Charging") adapter; Quick Charge-only ones are
left at 5 V. The sequence is Samsung's (GPL `max77854-muic-afc.c`), polled. Checked only against a fake adapter
on a computer.

It asks for 9 V when the SoC is under 50 C and goes back to 5 V at 50 C or above (checked every 30 s). The battery
thermistor is **not** read, and the charge current limit is left as S-Boot set it. So: first tries with the phone on a
table, watched, warm to the touch = unplug. Log lines: `HEROLTE AFC:`.
