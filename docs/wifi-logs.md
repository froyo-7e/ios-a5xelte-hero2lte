# Logs over Wi-Fi (hero-logd) — never run on a phone

Read the kernel log and crash reports from a browser while iOS runs, with no reboot. After a freeze or a panic, use
TWRP and `tools/herolte-log-pull.py` as before.

Setup, with the `mesa-ios` artifact unpacked in `M/`. Write a long random key (letters and digits, 8 or more) in
`key.txt`, then drop it from TWRP along with the usual `autorun`:

    python3 tools/herolte-drop.py adb autorun=M/hero-run logd=M/hero-logd logd.key=key.txt

The drop replaces the whole drop zone list, so add your other usual files to the same command. Boot iOS, find the
phone's address in Settings, Wi-Fi, (i), then open on the PC:

- `http://ADDRESS:8080/KEY` kernel log
- `http://ADDRESS:8080/KEY/crashes` crash report names
- `http://ADDRESS:8080/KEY/crash/NAME` one report

Plain HTTP, so only on a Wi-Fi you trust. Off unless `logd.key` is in the drop zone.
