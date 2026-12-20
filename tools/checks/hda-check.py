#!/usr/bin/env python3
"""Intel HD Audio on the PC, sound out and in (28's gate): a tone played into the virtual microphone comes back at the
right pitch.

Boots the i386 kernel headless with `-device intel-hda -device hda-duplex` and no Sound Blaster.
1. `beep`: the recording of the speaker holds half a second of 440 Hz, the same in both channels.
2. `mictest`, with 1000 Hz going into the microphone: the kernel records a second of it, says the pitch it counted, and
   plays the second back. The pitch it says and the pitch of what came out of the speaker are both 1000 Hz, within 1%.
3. `mictest` again in a second boot at 625 Hz, so no fixed answer can pass.
4. A silent microphone gives pitch 0.
The virtual microphone is ALSA's file plugin over its null device (no sound card, no daemon): QEMU reads the tone from a
file, and its own monitor (wavcapture) records the speaker. Where QEMU has no ALSA (a Mac), steps 2 to 4 are skipped and say so, unless
JT_QEMU_MIC names a QEMU whose wav microphone plays JT_MIC_HZ.
Discriminating: send the recording's rate wrong by one step (rrate in drivers/hda.c) and 2 fails; leave the ADC's path
unset in find_path and the microphone is silent or missing.
Usage: tools/checks/hda-check.py   (from the repo root)
"""
import math, os, struct, subprocess, sys, time
from pathlib import Path

root = Path(__file__).resolve().parents[2]; os.chdir(root)
sys.path.insert(0, str(root / "tools/checks"))
from scratch import scratch_dir
tmp = Path(scratch_dir("hda"))
subprocess.run(["make", "-s", "kernel.elf"], check=True, stdout=subprocess.DEVNULL)
drivers = subprocess.run(["qemu-system-i386", "-audiodev", "help"], capture_output=True, text=True).stdout.split()
ALSA, MIC = "alsa" in drivers, os.environ.get("JT_QEMU_MIC")
fails = []
def check(name, ok, detail=""):
    print(("  ok: " if ok else "  FAIL: ") + name + ("" if ok else "  (%s)" % (detail,))); ok or fails.append(name)

def boot(name, hz, command, done, secs, first=()):
    """The serial log and the speaker's left and right, with hz (0: silence) at the microphone."""
    serial, out, env, qemu = tmp / (name + ".serial"), tmp / (name + ".out"), dict(os.environ), "qemu-system-i386"
    if ALSA:
        tone = b"".join(struct.pack("<hh", v, v) for v in (int(12000 * math.sin(2 * math.pi * hz * i / 48000)) for i in range(48000)))
        (tmp / "mic.raw").write_bytes(tone * 60)   # whole cycles in a second, so it joins up
        (tmp / "asound.conf").write_text('pcm.jtout { type null }\n'
                                         'pcm.jtin { type file slave { pcm { type null } } file "/dev/null" infile "%s" format "raw" }\n' % (tmp / "mic.raw"))
        env["ALSA_CONFIG_PATH"] = str(tmp / "asound.conf")
        fixed = ",out.fixed-settings=on,out.frequency=48000,out.channels=2,out.format=s16,in.fixed-settings=on,in.frequency=48000,in.channels=2,in.format=s16"
        audio = "alsa,id=snd,out.dev=jtout,in.dev=jtin,out.try-poll=off,in.try-poll=off" + fixed   # the null device never wakes a poll: polled, the speaker stays silent and the microphone runs short
    else:
        audio = "wav,id=snd,path=%s,out.frequency=48000" % out
        if MIC: qemu, env["JT_MIC_HZ"] = MIC, str(hz)
    q = subprocess.Popen([qemu, "-nic", "none", "-kernel", "kernel.elf", "-display", "none", "-monitor", "stdio", "-serial", "file:%s" % serial,
                          "-audiodev", audio, *first, "-device", "intel-hda,id=jt", "-device", "hda-duplex,bus=jt.0,audiodev=snd"],
                         stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=open(tmp / (name + ".err"), "w"), text=True, env=env)
    log = lambda: serial.read_text(errors="replace") if serial.exists() else ""
    def keys(*ks):
        for k in ks: q.stdin.write("sendkey %s\n" % k); q.stdin.flush(); time.sleep(0.08)
    try:
        for _ in range(300):
            if "desktop: up" in log() or "GUI" in log(): break
            time.sleep(0.1)
        time.sleep(4)
        if ALSA: q.stdin.write("wavcapture %s snd 48000 16 2\n" % out); q.stdin.flush()
        for again in range(3):   # 30.0.0: the shell logs nothing when it is up, and on a slow runner the desktop was still drawing: the letters opened its Apps, and no beep. So out to the shell and the command again
            keys(*(["esc"] if again else []), "ctrl-alt-backspace"); time.sleep(1 + 2 * again); keys(*command, "ret")
            end = time.time() + secs
            while time.time() < end and done not in log(): time.sleep(0.2)
            if done in log(): break
        time.sleep(1); q.stdin.write("stopcapture 0\nquit\n" if ALSA else "quit\n"); q.stdin.flush(); q.wait(timeout=15)
    finally:
        if q.poll() is None: q.kill()
    raw = out.read_bytes() if out.exists() else b""
    raw = raw[44:]
    v = struct.unpack("<%dh" % (len(raw) // 4 * 2), raw[:len(raw) // 4 * 4])
    return log() + (tmp / (name + ".err")).read_text()[-400:], v[::2], v[1::2]

def pitch(v):
    """(Hz, seconds) of the loud stretch, by rises through a band round the middle."""
    loud = [i for i, x in enumerate(v) if abs(x) > 1000]
    if not loud: return 0, 0
    v = v[loud[0]:loud[-1] + 1]; amp = max(v) / 3; low = False; at = []
    for i, x in enumerate(v):
        if x < -amp: low = True
        elif low and x > amp: low = False; at.append(i)
    return ((len(at) - 1) * 48000 / (at[-1] - at[0]) if len(at) > 2 else 0), len(v) / 48000

log, left, right = boot("beep", 0, "beep", "hda: rest", 8)
check("the kernel finds the card, a way out and a microphone", "hda: found, sound out and a microphone" in log, log[-400:])
hz, secs = pitch(left)
check("beep plays 440 Hz for half a second (%.1f Hz, %.2f s)" % (hz, secs), abs(hz - 440) < 4 and abs(secs - .5) < .03, log[-300:])
check("the same in both channels", left == right and len(left) > 0)
log, left, right = boot("second", 0, "beep", "hda: rest", 8, ("-device", "intel-hda,id=empty"))   # as a PC whose HDMI sound comes first on the bus
check("a first controller with nothing to play on is passed over for the second", "hda: no codec" in log and "hda: found, sound out" in log and abs(pitch(left)[0] - 440) < 4, log[-400:])
if ALSA or MIC:
    for name, want in (("mic1000", 1000), ("mic625", 625)):
        log, left, right = boot(name, want, "mictest", "hda: rest", 12)
        said = [l for l in log.splitlines() if l.startswith("mictest: samples")]
        got = int(said[0].split("pitch ")[1].split()[0]) if said else -1
        check("%d Hz into the microphone: the kernel hears %d Hz" % (want, got), abs(got - want) <= want / 100, log[-400:])
        hz, secs = pitch(left)
        check("... and plays back a second of %.1f Hz (%.2f s)" % (hz, secs), abs(hz - want) <= want / 100 and .9 < secs < 1.05, log[-300:])
    log, left, right = boot("silent", 0, "mictest", "hda: rest", 12)
    check("a silent microphone has no pitch", "loudest 0, pitch 0 Hz" in log, log[-300:])
elif os.environ.get("CI"):
    check("CI's QEMU has ALSA for the microphone (the qemu-system-gui package)", False, drivers)   # a skip there would pass 28's gate unproved
else:
    print("  SKIP: this QEMU has no microphone to play a tone into (ALSA, on Linux); the speaker half ran")
if fails: print("FAIL: %d: %s" % (len(fails), "; ".join(fails))); sys.exit(1)
print("PASS: Intel HD Audio plays, and " + ("a tone played into the microphone comes back at the right pitch (28's gate)" if ALSA or MIC else "the microphone half waits for CI"))
