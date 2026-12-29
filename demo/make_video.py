#!/usr/bin/env python3
"""画面の絵と、いま鳴っている音の線を並べた動画を作る。numpy、Pillow、imageio-ffmpeg が要る。

使い方: make_video.py <WAV> <音符表> <画面の PNG> <出力 mp4>
"""
import subprocess
import sys
import wave

import imageio_ffmpeg
import numpy as np
from PIL import Image, ImageDraw, ImageFont

W, H, FPS = 1280, 720, 60
LEAD = 0.2                       # render.cpp が頭に置く間
PX = 480                         # 線の 1 秒あたりの幅
STRIP_Y, STRIP_H = 578, 104
BG, LANE, HELD, LINE = (47, 50, 57), (38, 40, 46), (98, 96, 92), (255, 196, 92)
TEXT, SOFT = (235, 229, 217), (163, 155, 140)
FONTS = "/mnt/c/Windows/Fonts/"


def sounding(samples, rate, held_at):
    """波形の反転の間隔から、実際に鳴っている音程を読む。(開始, 終了, 音程) の列。"""
    sign = samples > 0
    loud = np.abs(samples) > 2000
    flips = np.flatnonzero(sign[1:] != sign[:-1])
    a, b = samples[flips].astype(float), samples[flips + 1].astype(float)
    times = (flips + a / (a - b)) / rate
    runs = []
    for t0, t1, i in zip(times[:-1], times[1:], flips[:-1]):
        if t1 - t0 > .02 or not loud[i:i + 12].any():
            continue
        note = 69 + 12 * np.log2(1 / (2 * (t1 - t0)) / 440)
        near = min(held_at((t0 + t1) / 2), key=lambda p: abs(p - note), default=None)
        if near is None or abs(near - note) > .6:
            continue             # 切り替えの瞬間をまたいだ半周期
        if runs and runs[-1][2] == near and t0 - runs[-1][1] < .004:
            runs[-1][1] = t1
        else:
            runs.append([t0, t1, near])
    return runs


def main():
    wav, table, screen, output = sys.argv[1:]
    with wave.open(wav) as w:
        rate, count = w.getframerate(), w.getnframes()
        samples = np.frombuffer(w.readframes(count), dtype="<i2")
    seconds = count / rate

    notes, open_notes = [], {}
    for row in open(table):
        t, kind, p = row.split()
        t, p = float(t) + LEAD, int(p)
        if kind == "on":
            open_notes[p] = t
        elif p in open_notes:
            notes.append((open_notes.pop(p), t, p))
    starts, ends, pitches = (np.array(v) for v in zip(*notes))

    def held_at(t):
        return pitches[(starts - .001 <= t) & (t <= ends + .001)].tolist()

    runs = sounding(samples, rate, held_at)
    low, high = pitches.min(), pitches.max()
    y = lambda p: round(STRIP_H - 9 - (p - low) / (high - low) * (STRIP_H - 18))

    # 左右に画面 1 枚ぶんの余白を付けた長い絵を作り、毎フレーム切り出す
    strip = Image.new("RGB", (round(seconds * PX) + 2 * W, STRIP_H), LANE)
    draw = ImageDraw.Draw(strip)
    for t0, t1, p in notes:
        draw.rectangle((W + t0 * PX, y(p) - 2, W + t1 * PX, y(p) + 2), fill=HELD)
    last = None
    for t0, t1, p in runs:
        if last and t0 - last[1] < .02:
            draw.line((W + t0 * PX, y(last[2]), W + t0 * PX, y(p)), fill=(150, 118, 66))
        draw.rectangle((W + t0 * PX, y(p) - 2, W + t1 * PX, y(p) + 2), fill=LINE)
        last = (t0, t1, p)
    strip = np.asarray(strip)

    base = Image.new("RGB", (W, H), BG)
    base.paste(Image.open(screen).convert("RGB").resize((900, 540), Image.LANCZOS), (190, 20))
    draw = ImageDraw.Draw(base)
    small = ImageFont.truetype(FONTS + "tahoma.ttf", 17)
    draw.text((24, 690), "Mozart: Rondo alla Turca  (3 voices)", font=small, fill=TEXT)
    draw.text((W - 24, 690), "1 beep, switching every 20 ms", font=small, fill=SOFT, anchor="ra")
    base = np.asarray(base)

    head = 400                   # いま鳴っている位置
    ffmpeg = subprocess.Popen(
        [imageio_ffmpeg.get_ffmpeg_exe(), "-y", "-loglevel", "error",
         "-f", "rawvideo", "-pix_fmt", "rgb24", "-s", f"{W}x{H}", "-r", str(FPS), "-i", "-",
         "-i", wav, "-c:v", "libx264", "-preset", "medium", "-crf", "18", "-pix_fmt", "yuv420p",
         "-c:a", "aac", "-b:a", "256k", "-ac", "2", "-movflags", "+faststart", output],
        stdin=subprocess.PIPE)
    for n in range(int(seconds * FPS)):
        frame = base.copy()
        x = W + round(n / FPS * PX) - head
        frame[STRIP_Y:STRIP_Y + STRIP_H] = strip[:, x:x + W]
        frame[STRIP_Y:STRIP_Y + STRIP_H, head:head + 2] = TEXT
        ffmpeg.stdin.write(frame.tobytes())
    ffmpeg.stdin.close()
    if ffmpeg.wait():
        sys.exit("ffmpeg が失敗した")
    covered = sum(b - a for a, b, _ in runs)
    print(f"{seconds:.1f} 秒、鳴っている音 {len(runs)} 区間、計 {covered:.1f} 秒")


main()
