"""108.1: turns field recordings into the ambient loops of the worlds.

Reads RawAssets/Ambience/<source file> (not in git, see SOURCES for the pages), cuts one or more pieces, evens
out their loudness, joins them into a ring that repeats without a seam and writes Assets/Ambience/<name>.opus (tracked in
git, like the music). Scripts/import_music.py imports these into /Game/Ambience.
Every recording is CC0; CREDITS.md names them. Places in the world are mono: a stereo sound has no direction.

  python3 -I Scripts/make_ambience.py [name ...]     needs ffmpeg with libopus
  python3 -I Scripts/make_ambience.py --selftest
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RAW = os.path.join(ROOT, "RawAssets", "Ambience")
OUT = os.path.join(ROOT, "Assets", "Ambience")
FADE = 5.0      # seconds one piece is faded over the next, and the end of a loop over its beginning
LUFS = -20.0    # all loops sound equally loud, the mix in WLAmbience.h sets the balance
RATE = 48000

FS = "https://freesound.org/s/%d/"
OGA = "https://opengameart.org/content/%s"
AUSTRAL = OGA % "cc0-nature-rain-water-ambiences-11-long-field-recordings-%C2%B7-52-min"
COMPUTED = "computed here"  # no recording: bell() writes the file
# name: (channels, [(start s, length s, file in RAW, page[, extra ffmpeg filter]), ...]): the pieces follow each other, faded over, and
# the last one runs into the first. Two recordings in turn hide the repetition. The lengths differ on purpose:
# two loops played together (wind and cowbells) never line up the same way again
SOURCES = {
    # beds, stereo
    "jungle_day": (2, [(50, 85, "freesound_737513.ogg", FS % 737513), (5, 65, "freesound_507156.ogg", FS % 507156)]),
    "jungle_night": (2, [(100, 120, "australwaves_04.mp3", AUSTRAL)]),
    "crickets": (2, [(2, 80, "freesound_431519.ogg", FS % 431519)]),
    "cicadas": (2, [(2, 26, "082526-cicadasounds2_0.ogg", OGA % "cicada-sounds"),
                    (1, 18, "082526-cicadasounds_0.ogg", OGA % "cicada-sounds")]),
    "birds": (2, [(2, 54, "amb_morning_0.ogg", OGA % "amb-morning-sounds-perfect-loop"),
                  (5, 85, "freesound_812609.ogg", FS % 812609)]),
    "farm": (2, [(1, 66, "freesound_567523.ogg", FS % 567523), (2, 80, "freesound_724215.ogg", FS % 724215)]),
    "cowbells": (2, [(0, 43, "freesound_646637.ogg", FS % 646637), (4, 80, "freesound_401724.ogg", FS % 401724)]),
    "mountain_wind": (2, [(4, 95, "freesound_574284.ogg", FS % 574284), (2, 58, "freesound_577265.ogg", FS % 577265)]),
    "desert_wind": (2, [(0, 52, "wind1.wav", OGA % "wind1"), (2, 72, "freesound_688899.ogg", FS % 688899)]),
    "ice_wind": (2, [(5, 150, "storm_arwen_2022.flac", OGA % "storm-arwen-2022")]),
    "city": (2, [(10, 80, "freesound_572530.ogg", FS % 572530), (10, 75, "freesound_385104.ogg", FS % 385104)]),
    "neon": (2, [(0, 22, "busy_cyberworld.ogg", OGA % "scifi-city-ambient-loop"),
                 (5, 75, "drone53.wav", OGA % "droning-sound-effects")]),
    "station": (2, [(0, 21, "sfx_zonec_largefanloop.wav", OGA % "sound-effect-large-fan-loop"),
                    (2, 70, "deep_rumble.ogg", OGA % "underwater-or-space-engine-rumble")]),
    "rain": (2, [(60, 110, "amb_rain2.ogg", OGA % "amb-rain-loop-2")]),
    # places, mono
    "sea": (1, [(100, 120, "australwaves_05.mp3", AUSTRAL)]),
    "river": (1, [(110, 80, "australwaves_02.mp3", AUSTRAL)]),
    "waterfall": (1, [(1, 54, "freesound_463265.ogg", FS % 463265), (2, 36, "freesound_698306.ogg", FS % 698306)]),
    "harbor": (1, [(2, 95, "freesound_208074.ogg", FS % 208074)]),
    "crowd": (1, [(0, 25, "freesound_455659.ogg", FS % 455659), (0, 45, "freesound_675102.ogg", FS % 675102)]),
    "monkeys": (1, [(1, 22, "freesound_812933.ogg", FS % 812933), (10, 70, "freesound_490315.ogg", FS % 490315)]),
    # a few seconds of groans, then silence
    "camel": (1, [(0, 18, "camel_02.flac", OGA % "camel-groan"), (0, 14, "camel_01.flac", OGA % "camel-groan")]),
    # 117.4: Neon; the bar is the world's own bed behind a wall
    "market": (1, [(5, 58, "freesound_165178.ogg", FS % 165178)]),
    "train": (1, [(7, 38, "freesound_413387.ogg", FS % 413387)]),
    "hum": (1, [(3, 40, "freesound_637727.ogg", FS % 637727)]),
    "bar": (1, [(0, 22, "busy_cyberworld.ogg", OGA % "scifi-city-ambient-loop", "lowpass=f=320")]),
    # 121.5: the places of the Villages: three strokes and a long silence, and a rooster of a Polish village
    "church_bell": (1, [(0, 60, "church_bell.wav", COMPUTED)]),
    "rooster": (1, [(1, 33, "freesound_815127.ogg", FS % 815127)]),
    # 124: the space station: hum of the reactors, thrusters of the ship that lands
    "reactor": (1, [(10, 60, "drone53.wav", OGA % "droning-sound-effects")]),
    "ship": (1, [(5, 45, "deep_rumble.ogg", OGA % "underwater-or-space-engine-rumble")]),
}

# 118.4: single events in silence, mono: name: (seconds of the loop, file in RAW, page, [(at s, start s, length s), ...]).
# Leveled to their peak: LUFS over the whole loop would lift the few booms far above everything else
PEAK_DB = -3.0
SPARSE = {
    # the ice of a lake breaks and booms
    "ice_lake": (91, "freesound_737896.ogg", FS % 737896,
                 [(6, 22.6, 5.4), (25, 39.4, 3.4), (38, 52.0, 4.0), (57, 43.2, 5.2), (76, 16.8, 3.6)]),
}


def run(args):
    done = subprocess.run(["ffmpeg", "-hide_banner", "-nostats", "-y"] + args, capture_output=True, text=True)
    if done.returncode:
        raise RuntimeError("ffmpeg: " + done.stderr.strip()[-600:])
    return done.stderr


def bell(path, strokes=3, every=2.4, seconds=66):
    """A church bell as the sum of its partials (hum, prime, tierce, quint, nominal, twelfth, double octave) of G4,
    each with a decay of its own, the first stroke 6 s in so that the ring closes in silence."""
    partials = ((0.5, 7.0, 0.5), (1.0, 5.0, 0.6), (1.2, 4.0, 0.7), (1.5, 3.0, 0.3), (2.0, 3.5, 0.9), (2.5, 2.0, 0.35),
                (3.0, 1.5, 0.3))
    tone = "+".join("%g*exp(-T/%g)*sin(2*PI*%g*T)" % (0.09 * gain, decay, 392.0 * ratio) for ratio, decay, gain in partials)
    text = "+".join("gte(t,{0:g})*min(1,(t-{0:g})*400)*({1})".format(6 + i * every, tone.replace("T", "(t-%g)" % (6 + i * every)))
                    for i in range(strokes))
    run(["-f", "lavfi", "-i", "aevalsrc='%s':s=%d:d=%g" % (text, RATE, seconds), "-c:a", "pcm_s16le", path])


def piece_filter(start, length, channels, extra="anull"):
    return (extra + ",aresample=%d,aformat=channel_layouts=%s,highpass=f=40,apad=whole_dur=%g,atrim=%g:%g,asetpts=PTS-STARTPTS"
            % (RATE, "mono" if channels == 1 else "stereo", start + length + FADE, start, start + length + FADE))


def ring_filter(count):
    """Joins the pieces and closes the ring: the first one gives its lead-in to the end, so the last sample runs
    on into the first."""
    fade = "acrossfade=d=%g:c1=qsin:c2=qsin" % FADE
    text = ("[0:a]asplit[a][b];[a]atrim=start=%g,asetpts=PTS-STARTPTS[j0];[b]atrim=end=%g,asetpts=PTS-STARTPTS[head];"
            % (FADE, FADE))
    for i in range(1, count):
        text += "[j%d][%d:a]%s[j%d];" % (i - 1, i, fade, i)
    return text + "[j%d][head]%s" % (count - 1, fade)


def loudness(path):
    text = run(["-i", path, "-af", "ebur128", "-f", "null", "-"])
    return float(re.findall(r"I:\s+(-?[\d.]+) LUFS", text)[-1])


def make(pieces, dst, channels):
    """pieces: [(start, length, path[, filter]), ...]"""
    # a plain gain, no loudnorm: that one pumps, and a pumping loop gives its seam away
    level = "volume=%.2fdB,alimiter=limit=0.7:level=false:latency=true"
    with tempfile.TemporaryDirectory() as tmp:
        inputs = []
        for i, (start, length, src, *extra) in enumerate(pieces):
            raw, wav = os.path.join(tmp, "raw%d.wav" % i), os.path.join(tmp, "%d.wav" % i)
            run(["-i", src, "-af", piece_filter(start, length, channels, *extra), "-c:a", "pcm_f32le", raw])
            run(["-i", raw, "-af", level % (LUFS - loudness(raw)), "-c:a", "pcm_f32le", wav])
            inputs += ["-i", wav]
        run(inputs + ["-filter_complex", ring_filter(len(pieces)), "-c:a", "libopus",
                      "-b:a", "64k" if channels == 1 else "112k", dst])


def peak(path):
    return float(re.findall(r"max_volume: (-?[\d.]+) dB", run(["-i", path, "-af", "volumedetect", "-f", "null", "-"]))[-1])


def make_sparse(seconds, src, events, dst):
    """The events at their times on a silent loop. The highs are taken off, a boom is heard from far across the lake."""
    text = "[0:a]aresample=%d,aformat=channel_layouts=mono,highpass=f=40,lowpass=f=3500,asplit=%d%s;" % (
        RATE, len(events), "".join("[s%d]" % i for i in range(len(events))))
    for i, (at, start, length) in enumerate(events):
        text += ("[s%d]atrim=%g:%g,asetpts=PTS-STARTPTS,afade=t=in:d=0.08,afade=t=out:st=%g:d=1,adelay=%d[e%d];"
                 % (i, start, start + length, length - 1.0, at * 1000, i))
    text += "anullsrc=r=%d:cl=mono:d=%g[still];[still]%samix=inputs=%d:duration=first:normalize=0" % (
        RATE, seconds, "".join("[e%d]" % i for i in range(len(events))), len(events) + 1)
    with tempfile.TemporaryDirectory() as tmp:
        raw = os.path.join(tmp, "raw.wav")
        run(["-i", src, "-filter_complex", text, "-c:a", "pcm_f32le", raw])
        run(["-i", raw, "-af", "volume=%.2fdB" % (PEAK_DB - peak(raw)), "-c:a", "libopus", "-b:a", "64k", dst])


def seam(path):
    """Step from the last to the first sample, relative to the largest step inside the loop."""
    import array
    pcm = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-ac", "1", "-f", "s16le", "-"],
                         capture_output=True, check=True).stdout
    data = array.array("h", pcm)
    inside = max(abs(a - b) for a, b in zip(data, data[1:]))
    return abs(data[0] - data[-1]) / max(inside, 1), len(data) / RATE


def selftest():
    for name, (channels, pieces) in SOURCES.items():
        assert channels in (1, 2) and pieces, name
        for start, length, _, page, *_ in pieces:
            assert start >= 0 and 2 * FADE < length <= 150, name
            assert page == COMPUTED or page.startswith(("https://freesound.org/s/", "https://opengameart.org/content/")), name
    for name, (seconds, _, page, events) in SPARSE.items():
        assert name not in SOURCES and page.startswith("https://freesound.org/s/"), name
        ends = [at + length for at, _, length in events]
        assert all(end + 3 < at for end, (at, _, _) in zip(ends, events[1:])) and ends[-1] < seconds and events[0][0] > 0, name
    if not shutil.which("ffmpeg"):
        print("selftest ok (table only, no ffmpeg)")
        return
    with tempfile.TemporaryDirectory() as tmp:
        glide, other, dst = (os.path.join(tmp, n) for n in ("a.wav", "b.wav", "d.opus"))
        # a glide never meets itself again: without the fold the loop would jump
        run(["-f", "lavfi", "-i", "aevalsrc='0.3*sin(2*PI*(200*t+3*t*t))':s=48000:d=25", glide])
        run(["-f", "lavfi", "-i", "aevalsrc='0.02*sin(2*PI*500*t)':s=48000:d=25", other])  # far quieter
        for pieces, want in (([(1, 15, glide)], 15), ([(1, 15, glide), (0, 12, other)], 27)):
            make(pieces, dst, 1)
            step, seconds = seam(dst)
            assert step <= 1.0 and abs(seconds - want) < 0.05, (step, seconds)
            assert abs(loudness(dst) - LUFS) < 1.0, loudness(dst)
        make_sparse(12, glide, [(2, 1, 3), (7, 5, 2)], dst)
        step, seconds = seam(dst)
        assert step < 0.05 and abs(seconds - 12) < 0.05 and abs(peak(dst) - PEAK_DB) < 1.5, (step, seconds, peak(dst))
    print("selftest ok")


def main(names):
    os.makedirs(OUT, exist_ok=True)
    unknown = set(names) - set(SOURCES) - set(SPARSE)
    if unknown:
        sys.exit("unknown: %s" % ", ".join(sorted(unknown)))
    for name in names or list(SOURCES) + list(SPARSE):
        if name in SPARSE:
            seconds, source, _, events = SPARSE[name]
            dst = os.path.join(OUT, name + ".opus")
            make_sparse(seconds, os.path.join(RAW, source), events, dst)
            print("%-14s %5.1f s  mono    %d events  peak %.1f dB  %4d KB" % (name, seam(dst)[1], len(events), peak(dst),
                                                                              os.path.getsize(dst) // 1024))
            continue
        channels, pieces = SOURCES[name]
        for _, _, source, page, *_ in pieces:
            if page == COMPUTED:
                bell(os.path.join(RAW, source))
        dst = os.path.join(OUT, name + ".opus")
        make([(start, length, os.path.join(RAW, source), *extra) for start, length, source, _, *extra in pieces], dst, channels)
        step, seconds = seam(dst)
        print("%-14s %5.1f s  %s  %d recording(s)  %.1f LUFS  seam %.2f  %4d KB" % (name, seconds,
              "mono  " if channels == 1 else "stereo", len(pieces), loudness(dst), step, os.path.getsize(dst) // 1024))


if __name__ == "__main__":
    selftest() if "--selftest" in sys.argv else main(sys.argv[1:])
