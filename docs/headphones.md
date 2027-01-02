# 3.5 mm headphones (patch 0442), untested

Manual switch, no plug detection yet. Create the empty file `/private/var/herolte/headphones`, then stop and start
playing: the sound goes to the jack, the speaker and earpiece go quiet. Delete the file to go back. iOS still
says "Speaker". Starts at -12 dB under iOS's volume: begin with the volume low, earphones out of your ears.

Log: `HEROLTE AUDIO: headphones on`. Not known: whether the jack needs anything beyond the codec's OUT1 (already
enabled), and whether mediaserverd may read the file.
