"""Mix the channels recorded by stems.c into stereo previews.

  python sfc/preview/mix.py STEMS_FOLDER OUT_FOLDER SONG...

Pulse 1 goes left and pulse 2 right. Bass (triangle and low pulse notes), noise
and samples (drums) stay in the centre. Writes each song at 80 % width, and
mono and 100 % versions of the first one to compare.
"""
import pathlib, sys, wave
import numpy as np

RATE, FADE = 32000, 3
CENTRE = [2, 3, 4, 5, 6]      # low notes of both pulses, triangle, noise, samples


def mix(stems, width):
    """width 0 = mono, 1 = pulses on one side only; loudness stays the same."""
    near, far = np.cos((1 - width) * np.pi / 4), np.sin((1 - width) * np.pi / 4)
    mid = stems[:, CENTRE].sum(1) * np.sqrt(.5)
    return np.stack([mid + near * stems[:, 0] + far * stems[:, 1],
                     mid + far * stems[:, 0] + near * stems[:, 1]], 1)


def save(path, x):
    n = FADE * RATE
    x = x.copy()
    x[-n:] *= np.linspace(1, 0, n)[:, None]
    x *= .89 / abs(x).max()
    with wave.open(str(path), "wb") as w:
        w.setparams((2, 2, RATE, 0, "NONE", ""))
        w.writeframes((x * 32767).round().astype("<i2").tobytes())


def main():
    src, out = map(pathlib.Path, sys.argv[1:3])
    out.mkdir(parents=True, exist_ok=True)
    for i, song in enumerate(sys.argv[3:]):
        stems = np.fromfile(src / f"s{song}.f32", "<f4").reshape(-1, 7).astype(float)
        for name, width in [("stereo", .8)] + [("mono", 0), ("full_width", 1)] * (i == 0):
            save(out / f"song{song}_{name}.wav", mix(stems, width))


if __name__ == "__main__":
    main()
