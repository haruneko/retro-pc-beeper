#!/usr/bin/env python3
"""トルコ行進曲の冒頭 64 小節を、同時に 3 音までに絞る。

使い方: arrange.py <元の MIDI> <出力 MIDI> <出力の音符表>
音符表は render.cpp 用で、1 行が「秒 on/off 音程」。
"""
import struct
import sys

BPM = 130
BARS = 64
VOICES = 3
OUT_DIV = 480


def read_midi(path):
    data = open(path, "rb").read()
    _, _, _, count, div = struct.unpack(">4sIHHH", data[:14])
    pos, tracks = 14, []
    for _ in range(count):
        size = struct.unpack(">I", data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        pos += 8 + size
        i = tick = status = 0
        held, notes = {}, []

        def varlen():
            nonlocal i
            value = 0
            while True:
                c = body[i]
                i += 1
                value = value << 7 | c & 127
                if c < 128:
                    return value

        while i < len(body):
            tick += varlen()
            if body[i] >= 128:
                status = body[i]
                i += 1
            if status == 0xFF:
                i += 1
                size = varlen()
                i += size
            elif status in (0xF0, 0xF7):
                size = varlen()
                i += size
            else:
                args = body[i:i + (1 if status >> 4 in (12, 13) else 2)]
                i += len(args)
                if status >> 4 == 9 and args[1]:
                    held.setdefault(args[0], []).append(tick)
                elif status >> 4 in (8, 9) and held.get(args[0]):
                    notes.append((held[args[0]].pop(0) / div, tick / div, args[0]))
        tracks.append(sorted(notes))
    return tracks


def arrange(tracks):
    """(開始, 終了, 音程) を四分音符単位で返す。"""
    end = BARS * 2
    notes = []
    for hand, keep in ((1, .9), (2, .7)):  # 左手は短めに切り、伴奏の刻みを出す
        for a, b, p in tracks[hand]:
            if a < end - .1:
                notes.append([a, a + (min(b, end) - a) * keep, p, hand])
    notes.sort()
    # 多すぎる瞬間は、一番上(旋律)と一番下(低音)を残し、間の低い方から落とす。
    kept = []
    for note in notes:
        kept.append(note)
        while True:
            now = sorted((n for n in kept if n[0] <= note[0] < n[1]), key=lambda n: n[2])
            if len(now) <= VOICES:
                break
            drop = now[1]
            if drop[0] < note[0]:
                drop[1] = note[0]  # 前から鳴っている音は、ここまでで切る
            else:
                kept.remove(drop)
    return [(a, b, p) for a, b, p, _ in kept if b > a]


def events(notes):
    out = [(a, 1, p) for a, _, p in notes] + [(b, 0, p) for _, b, p in notes]
    return sorted(out)


def write_midi(path, notes):
    def varlen(v):
        out = [v & 127]
        while v := v >> 7:
            out.insert(0, v & 127 | 128)
        return bytes(out)

    body = b"\x00\xff\x51\x03" + round(60e6 / BPM).to_bytes(3, "big")
    body += b"\x00\xff\x58\x04\x02\x02\x18\x08"
    last = 0
    for t, on, p in events(notes):
        tick = round(t * OUT_DIV)
        body += varlen(tick - last) + bytes([0x90 if on else 0x80, p, 100 if on else 0])
        last = tick
    body += b"\x00\xff\x2f\x00"
    with open(path, "wb") as f:
        f.write(struct.pack(">4sIHHH", b"MThd", 6, 0, 1, OUT_DIV))
        f.write(struct.pack(">4sI", b"MTrk", len(body)) + body)


def main():
    source, midi, table = sys.argv[1:]
    notes = arrange(read_midi(source))
    count = peak = 0
    for _, on, _ in events(notes):
        count += 1 if on else -1
        peak = max(peak, count)
    assert peak <= VOICES, peak
    write_midi(midi, notes)
    with open(table, "w") as f:
        for t, on, p in events(notes):
            f.write(f"{t * 60 / BPM:.6f} {'on' if on else 'off'} {p}\n")
    print(f"{len(notes)} 音、同時に最大 {peak} 音、{max(b for _, b, _ in notes) * 60 / BPM:.1f} 秒")


main()
