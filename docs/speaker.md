# Speaker loudness (SM-G935)

The amplifier (MAX98506, gain 0x14, boost 8.5 V) and the codec's AIF4 mixers (0 dB) already run at
Samsung's levels, so the registers are left alone.

Opt-in: create the empty file `/private/var/herolte/loud`, then reboot. The audio plug-in then plays
5 dB up with a soft limiter. Delete the file to turn it off. Untested on the phone. There is no speaker
protection tuned for this speaker: turn it off if it crackles or the speaker gets hot.
