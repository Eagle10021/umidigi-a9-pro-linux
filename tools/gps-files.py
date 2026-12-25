#!/usr/bin/env python3
"""Collects MediaTek's position program from your own backup of Android into out/gps.tar, for docs/gps.md. Nothing of it is in this repository,
because it is not free to pass on. usage: tools/gps-files.py [SUPER.img]      Needs lpunpack, debugfs, readelf, and clang with lld."""
import pathlib, re, subprocess, sys, tarfile, tempfile, zipfile
HERE = pathlib.Path(__file__).resolve().parent.parent; SUPER = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else HERE / "backup/super.img"
run = lambda *c: subprocess.run([str(x) for x in c], capture_output=True, text=True)
if not SUPER.is_file(): sys.exit(f"{SUPER} is missing: run tools/backup.sh first")
(HERE / "out").mkdir(exist_ok=True)

with tempfile.TemporaryDirectory(dir=HERE / "out") as t:
    T = pathlib.Path(t); R = T / "root"
    for part in ("system", "vendor"):
        r = run("lpunpack", "-p", part, SUPER, T)
        if not (T / f"{part}.img").exists(): sys.exit(f"{part} is not in there: {r.stderr.strip()}")
    system, vendor, apex = T / "system.img", T / "vendor.img", {}

    def dump(image, there, here):
        here.parent.mkdir(parents=True, exist_ok=True); run("debugfs", "-R", f'dump {there} "{here}"', image)
        return here.is_file() and here.stat().st_size > 0

    for name in ("com.android.runtime", "com.android.vndk.current", "com.android.i18n", "com.google.android.conscrypt", "com.android.art.release"):
        if dump(system, f"/system/apex/{name}.apex", T / f"{name}.apex"):
            with zipfile.ZipFile(T / f"{name}.apex") as z: apex[name] = T / f"{name}.img"; apex[name].write_bytes(z.read("apex_payload.img"))
    if "com.android.runtime" not in apex: sys.exit("this Android keeps its libraries elsewhere; only the version in docs/install.md is known")
    # where Android's own loader would look, in that order
    places = [(vendor, "/lib"), (apex["com.android.runtime"], "/lib/bionic"), (apex.get("com.android.vndk.current"), "/lib"), (system, "/system/lib")] + [(i, "/lib") for n, i in apex.items() if "vndk" not in n]
    have = {}
    for image, folder in places:
        for line in run("debugfs", "-R", f"ls -p {folder}", image).stdout.splitlines() if image else []:
            f = line.split("/")
            if len(f) > 5 and f[5].endswith(".so"): have.setdefault(f[5], (image, folder))

    if not dump(vendor, "/bin/mnld", R / "mnld"): sys.exit("mnld is not in vendor/bin")
    if not dump(apex["com.android.runtime"], "/bin/linker", R / "system/bin/linker"): sys.exit("the 32-bit linker is missing")
    dump(vendor, "/etc/MNL_Config.xml", R / "vendor/etc/MNL_Config.xml")
    todo, seen, missing = [R / "mnld"], set(), []
    while todo:
        for n in re.findall(r"NEEDED.*\[(.*?)\]", run("readelf", "-d", todo.pop()).stdout):
            if n in seen: continue
            seen.add(n)
            if n in have and dump(have[n][0], f"{have[n][1]}/{n}", R / "lib" / n): todo.append(R / "lib" / n)
            else: missing.append(n)
    if missing: sys.exit("missing: " + ", ".join(missing))
    r = run("clang", "--target=armv7a-linux-androideabi29", "-mthumb", "-O2", "-fPIC", "-ffreestanding", "-fno-builtin", "-nostdlib", "-shared", "-Wl,--hash-style=both,-soname,answers.so", "-fuse-ld=lld", "-o", R / "lib/answers.so", HERE / "apps/gps-answers.c")
    if r.returncode: sys.exit("answers.so was not built: " + r.stderr.strip())
    for d in ("data/vendor/gps", "data/vendor/log/gps", "dev", "proc", "sys"): (R / d).mkdir(parents=True, exist_ok=True)

    def plain(i): i.uid = i.gid = 0; i.uname = i.gname = "root"; i.mode = 0o755 if i.isdir() or i.name in ("root/mnld", "root/system/bin/linker") else 0o644; return i
    with tarfile.open(HERE / "out/gps.tar", "w") as z: z.add(R, "root", filter=plain)
    print(len(seen), "libraries. Next, on the phone: sudo tar -C /usr/local/lib/a9/gps -xf gps.tar")
