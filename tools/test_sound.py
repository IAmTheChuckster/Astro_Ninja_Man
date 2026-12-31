"""Record the CV1000 build's sound in MAME and check the music.

  python tools/test_sound.py NAME COUNT

Replays work/compare/NAME/inputs.txt for COUNT frames. Writes out.wav and
sound.txt (per frame: frame, video frame, sounds asked for, last one, then the
recording on each channel, +1000 when looping, and 1 while the game's own
driver has a song running) to work/sound_test/NAME/.
Fails if the music is ever missing while the game's driver plays a looping song.
"""
import pathlib, shutil, subprocess, sys, wave
import numpy as np

ROOT = pathlib.Path(__file__).resolve().parent.parent


def main():
    name, count = sys.argv[1], int(sys.argv[2])
    d = ROOT / "work/sound_test" / name
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir(parents=True)
    pads = np.zeros(count + 8, np.uint8)
    for line in (ROOT / f"work/compare/{name}/inputs.txt").read_text().splitlines():
        t, v = map(int, line.split())
        pads[t:] = v
    pads.tofile(d / "pads.bin")
    (d / "job.lua").write_text(f"JOB={{count={count}}}\n")
    subprocess.run([ROOT / "emulators/mame/mame.exe", "dsmbl", "-noreadconfig", "-rompath", ROOT / "work/roms",
                    "-video", "none", "-sound", "none", "-nothrottle", "-skip_gameinfo", "-samplerate", "48000",
                    "-seconds_to_run", str(count // 60 + 40), "-wavwrite", "out.wav", "-autoboot_delay", "0",
                    "-autoboot_script", ROOT / "tools/test_sound.lua"], cwd=d, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    rows = [l.split() for l in (d / "sound.txt").read_text().splitlines()]
    w = wave.open(str(d / "out.wav"))
    pcm = np.frombuffer(w.readframes(w.getnframes()), "<i2") / 32768
    song, since, looped, missing, effects = None, 0, 0, 0, 0
    last = "0"
    stuck = 0
    for r in rows:
        if r[2] != last:
            effects += int(r[2]) - int(last)
            last = r[2]
            if int(r[3]) < 19:
                song, since = int(r[3]), int(r[0])
        music = [c for c in r[4:7] if c != "-"]
        if song is not None and 2 <= song <= 11 and int(r[0]) > since + 8 and r[12] == "1":
            looped += 1
            missing += not music
            # an intro may never loop: MiSTer would repeat it for ever
            stuck += str(1000 + 2 * song) in music
    print(f"{name}: {len(rows)} frames, {effects} sounds started; {looped} frames of looping songs, "
          f"music missing in {missing}, intro looping in {stuck}; peak {abs(pcm).max():.2f}, clipped {int((abs(pcm) > .999).sum())}")
    return 1 if missing or stuck or len(rows) < count else 0


if __name__ == "__main__":
    sys.exit(main())
