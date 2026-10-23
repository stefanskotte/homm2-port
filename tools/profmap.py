#!/usr/bin/env python3
"""Map a HoMM2 profiler dump (src/amiga/profile.c, make PROFILE=1) to functions.

Usage: tools/profmap.py <prof.txt> [<executable>] [-n N] [-a N] [-o OBJDUMP_OUT]
  <executable>  the profiled program (default build/hd/scroll); its symbols come from
                m68k-amigaos-nm (via tools/m68k-gcc) unless --nm FILE gives an nm -n listing,
                the static functions' from the objects named in <executable>.map (written by
                make PROFILE=1)
  -n N          functions to list (default 40)
  -a N          hottest 4-byte addresses to list, with their instruction (default 30, 0: none)

Samples outside the code hunk (ROM, libraries in RAM) are put to the nearest library function
entry at or below them (OS jump tables in the dump, names from NDK3.2's FD files); code there
that is not a library entry shows up under the entry before it ("~" marks these guesses).
"""
import argparse
import bisect
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FD_DIR = os.path.join(ROOT, "NDK3.2", "NDK3.2R4", "FD")
FD_FILES = {"exec.library": "exec_lib.fd", "graphics.library": "graphics_lib.fd", "dos.library": "dos_lib.fd",
            "intuition.library": "intuition_lib.fd", "layers.library": "layers_lib.fd",
            "utility.library": "utility_lib.fd"}


def tool(*args):
    return subprocess.run([os.path.join(ROOT, "tools", "m68k-gcc")] + list(args), capture_output=True, text=True,
                          check=True).stdout


def fd_names(lib):
    names = {}
    path = os.path.join(FD_DIR, FD_FILES.get(lib, ""))
    if not os.path.isfile(path):
        return names
    bias = 30
    for line in open(path, errors="replace"):
        line = line.strip()
        if line.startswith("##bias"):
            bias = int(line.split()[1])
        elif line.startswith("*") or line.startswith("##") or not line:
            continue
        else:
            m = re.match(r"(\w+)\s*\(", line)
            if m:
                names[bias] = m.group(1)
                bias += 6
    return names


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("dump")
    ap.add_argument("exe", nargs="?", default=os.path.join(ROOT, "build", "hd", "scroll"))
    ap.add_argument("-n", type=int, default=40)
    ap.add_argument("-a", type=int, default=30)
    ap.add_argument("--nm")
    a = ap.parse_args()

    head, text, hist, other, lvos = {}, None, {}, {}, []
    for line in open(a.dump):
        f = line.split()
        if not f:
            continue
        if f[0] == "PROF":
            head = {f[i]: int(f[i + 1]) for i in range(2, len(f) - 1, 2)}
        elif f[0] == "TEXT":
            text = (int(f[1], 16), int(f[2], 16))
        elif f[0] == "H":
            hist[int(f[1], 16)] = int(f[2])
        elif f[0] == "X":
            other[int(f[1], 16)] = int(f[2])
        elif f[0] == "L":
            lvos.append((int(f[3], 16), f[1], int(f[2])))
    total = head.get("samples", 0) or 1

    # The program's symbols: hunk 0's text symbols (the music player's hunk is left out).
    nm = open(a.nm).read() if a.nm else tool("m68k-amigaos-nm", "-n", a.exe)
    skip = set()
    pt = os.path.join(ROOT, "build", "obj", "ptplayer_os.o")
    if os.path.isfile(pt):
        for l in tool("m68k-amigaos-nm", pt).splitlines():
            p = l.split()
            if p:
                skip.add(p[-1])
    syms = {}
    for l in nm.splitlines():
        p = l.split()
        if len(p) == 3 and p[1] in "Tt" and p[2] not in skip and not p[2].startswith("."):
            syms[int(p[0], 16)] = p[2]
    # The static functions: from the objects, placed by the linker map (make PROFILE=1 links
    # build/hd/<prog> from objects and writes build/hd/<prog>.map).
    mapf = a.exe + ".map"
    if os.path.isfile(mapf):
        starts = {}
        for l in open(mapf, errors="replace"):
            m = re.match(r"\s*\.text\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S+\.o)$", l)
            if m and m.group(3) not in starts and os.path.isfile(m.group(3)):
                starts[m.group(3)] = (int(m.group(1), 16), int(m.group(2), 16))
        if starts:
            cur = None
            for l in tool("m68k-amigaos-objdump", "-t", *sorted(starts)).splitlines():
                m = re.match(r"(\S+\.o):\s+file format", l)
                if m:
                    cur = starts.get(m.group(1))
                    continue
                p = l.split()
                if cur and len(p) >= 6 and p[2] == ".text" and p[1] in ("l", "g"):
                    off = int(p[0], 16)
                    if off < cur[1]:
                        syms[cur[0] + off] = p[-1]
    syms = sorted(syms.items())
    saddr = [s[0] for s in syms]

    def sym_of(off):
        i = bisect.bisect_right(saddr, off) - 1
        return (syms[i][1], off - syms[i][0]) if i >= 0 else ("?", off)

    funcs = {}
    for off, n in hist.items():
        name, _ = sym_of(off)
        funcs[name] = funcs.get(name, 0) + n

    names = {lib: fd_names(lib) for lib in FD_FILES}
    lvos.sort()
    laddr = [l[0] for l in lvos]
    for addr, n in other.items():
        i = bisect.bisect_right(laddr, addr + 15) - 1
        rom = 0xF80000 <= addr < 0x1000000
        if i >= 0 and addr - lvos[i][0] < 0x4000:
            ent, lib, bias = lvos[i]
            fn = names.get(lib, {}).get(bias, "LVO-%d" % bias)
            name = "%s%s/%s" % ("" if addr - ent < 0x40 else "~", lib.split(".")[0], fn)
        else:
            name = "[ROM $%06x]" % (addr & ~0xFFF) if rom else "[RAM $%08x]" % (addr & ~0xFFF)
        funcs[name] = funcs.get(name, 0) + n

    print("%s: %d samples at %d Hz (%.1f s), %d outside the program's code, %d in supervisor mode, %d lost"
          % (a.dump, head.get("samples", 0), head.get("hz", 0), head.get("samples", 0) / max(head.get("hz", 1), 1),
             head.get("other", 0), head.get("super", 0), head.get("lost", 0)))
    print("\n%7s %6s  function" % ("samples", "%"))
    for name, n in sorted(funcs.items(), key=lambda x: -x[1])[:a.n]:
        print("%7d %5.1f%%  %s" % (n, 100.0 * n / total, name))

    if a.a > 0 and hist:
        hot = sorted(hist.items(), key=lambda x: -x[1])[:a.a]
        lo, hi = min(o for o, _ in hot), max(o for o, _ in hot) + 8
        # The instructions at the hottest addresses (hunk-relative, as objdump shows them).
        dis = {}
        try:
            out = tool("m68k-amigaos-objdump", "-d", "-j", ".text", "--start-address=0x%x" % lo,
                       "--stop-address=0x%x" % hi, a.exe)
            for l in out.splitlines():
                m = re.match(r"\s*([0-9a-f]+):\s+(?:[0-9a-f]{4} )+\s*(.*)", l)
                if m:
                    dis[int(m.group(1), 16)] = m.group(2).strip()
        except subprocess.CalledProcessError:
            pass
        print("\n%7s %6s  address (hunk offset)" % ("samples", "%"))
        for off, n in hot:
            name, d = sym_of(off)
            ins = "; ".join(dis[o] for o in range(off, off + 4) if o in dis)
            print("%7d %5.1f%%  %06x %s+%#x  %s" % (n, 100.0 * n / total, off, name, d, ins))


if __name__ == "__main__":
    sys.exit(main())
