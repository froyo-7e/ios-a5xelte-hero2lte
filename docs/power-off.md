# Power off and restart (patch 0425) — never run on a phone

Off unless boot-arg `heropoweroff=1` (from wardevsa's 9195, their S7 on iOS 18). With it, iOS's "slide to power off"
drops PS_HOLD and the phone switches off; a restart is a SoC reset. With a cable in, expect it to stay powered or come
back up. Without it, as before: the screen goes dark and a core spins until the battery is empty (hold the buttons).
Not with `heropower=0`. Boot arguments must stay under 608 characters in all.
