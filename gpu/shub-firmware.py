#!/usr/bin/env python3
# (0437/0438) The sensor hub's firmware patch, out of Samsung's GPL kernel release, as the binary the kernel reads:
#   python3 shub-firmware.py bbd_patch_file_lucky.h patch.bin
# The input is drivers/sensorhub/brcm/bbdpl/o_os/bbd_patch_file_lucky.h (Galaxy S7). It is Broadcom's firmware:
# keep it and the output out of git.
import re, sys

text = open(sys.argv[1]).read()
joined = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', text)).replace("\\n", "")
blob = re.search(r"<Blob=([0-9A-Fa-f\s]*)", joined)
data = bytes.fromhex("".join(blob.group(1).split()))
at, writes, other = 0, 0, {}
while at + 3 <= len(data):
    kind, n = data[at], data[at + 1] | data[at + 2] << 8
    if kind == 0xF1:
        writes += 1
    else:
        other[kind] = other.get(kind, 0) + 1
    at += 3 + n
print("%d bytes, %d writes, other records %s, ends at %d" % (len(data), writes, other, at))
open(sys.argv[2], "wb").write(data)
