# Graphics slowdown when hot (patch 0430) — never run on a phone

With the hottest SoC sensor at 80 C or above, each GPU job from userland is followed by a pause as long as the job
(at most 30 ms), until the SoC is under 75 C. No clock or voltage changes. `herogpuhot=N` sets the limit, `herogpuhot=0`
turns it off. Needs the sensor readings (not with `herotmu=0` or `heropower=0`). Log: `HEROLTE GPU: hot` / `cooled`.
To test without heating the phone: `herogpuhot=40`, then check that the UI slows and the log line appears.
