#!/usr/bin/env python3
"""
air_inspect.py - first stage of the AIR -> NIR -> Midgard pipeline (roadmap Level 3).

Takes a .metallib (or a bare LLVM bitcode file), finds every embedded LLVM
bitcode module WITHOUT relying on the metallib header layout (it scans for the
bitcode magics: raw 'BC' C0 DE, and the 0x0B17C0DE wrapper), disassembles each
with llvm-dis and reports: triple, entry points (air.vertex / air.fragment /
air.kernel metadata), and the set of air.* intrinsics used (what a NIR
frontend must implement).

Honest limits: container offsets/function names from the metallib tag table are
NOT parsed (header layout unverified without a real sample); the scan finds the
bitcode, which is the part that matters. Needs llvm-dis on PATH.

usage: air_inspect.py FILE [--json] [--dump-dir DIR]
"""
import json, os, re, struct, subprocess, sys, tempfile

RAW = b"BC\xc0\xde"
WRAP = struct.pack("<I", 0x0B17C0DE)


def find_modules(blob):
    """Return list of (offset, bytes) bitcode modules."""
    out, i, n = [], 0, len(blob)
    while i < n:
        w = blob.find(WRAP, i)
        r = blob.find(RAW, i)
        cands = [x for x in (w, r) if x >= 0]
        if not cands:
            break
        o = min(cands)
        if o == w and o + 20 <= n:
            _, _, off, size, _ = struct.unpack_from("<5I", blob, o)
            if off >= 20 and o + off + size <= n:
                out.append((o, blob[o:o + off + size]))
                i = o + off + size
                continue
            i = o + 4
            continue
        # raw bitcode: no length field; take until next magic or end
        nxt = [x for x in (blob.find(WRAP, o + 4), blob.find(RAW, o + 4)) if x >= 0]
        end = min(nxt) if nxt else n
        out.append((o, blob[o:end]))
        i = end
    return out


def disassemble(bc):
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, "m.bc")
        open(p, "wb").write(bc)
        r = subprocess.run(["llvm-dis", p, "-o", "-"], capture_output=True, text=True)
        if r.returncode:
            return None, r.stderr.strip()
        return r.stdout, None


def analyze(ll):
    info = {"triple": None, "entry_points": [], "air_intrinsics": []}
    m = re.search(r'^target triple = "([^"]*)"', ll, re.M)
    info["triple"] = m.group(1) if m else None
    for kind in ("vertex", "fragment", "kernel"):
        m = re.search(r'^!air\.%s = !\{(.*)\}' % kind, ll, re.M)
        if not m:
            continue
        for ref in re.findall(r'!(\d+)', m.group(1)):
            nm = re.search(r'^!%s = !\{ptr @([\w.$]+)|^!%s = !\{[^@\n]*@([\w.$]+)' % (ref, ref), ll, re.M)
            if nm:
                info["entry_points"].append({"kind": kind, "name": nm.group(1) or nm.group(2)})
    names = set(re.findall(r'@(air\.[\w.]+)', ll))
    info["air_intrinsics"] = sorted(names)
    return info


def main(argv):
    if len(argv) < 2:
        print(__doc__)
        return 2
    path, as_json = argv[1], "--json" in argv
    dump = argv[argv.index("--dump-dir") + 1] if "--dump-dir" in argv else None
    blob = open(path, "rb").read()
    mods = find_modules(blob)
    res = []
    for k, (off, bc) in enumerate(mods):
        ll, err = disassemble(bc)
        ent = {"offset": off, "size": len(bc)}
        if ll is None:
            ent["error"] = err
        else:
            ent.update(analyze(ll))
            if dump:
                os.makedirs(dump, exist_ok=True)
                open(os.path.join(dump, "module%d.ll" % k), "w").write(ll)
        res.append(ent)
    if as_json:
        print(json.dumps(res, indent=1))
    else:
        if not res:
            print("no LLVM bitcode found")
        for k, e in enumerate(res):
            print("module %d @%#x (%d bytes)" % (k, e["offset"], e["size"]))
            if "error" in e:
                print("  llvm-dis failed:", e["error"])
                continue
            print("  triple:", e["triple"])
            for ep in e["entry_points"]:
                print("  entry: %s %s" % (ep["kind"], ep["name"]))
            print("  air intrinsics (%d):" % len(e["air_intrinsics"]))
            for n in e["air_intrinsics"]:
                print("    ", n)
    return 0 if res else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
