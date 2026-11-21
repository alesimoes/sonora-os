#!/usr/bin/env python3
"""Regenerates the setup's wizard bitmaps and icon (original art: a waveform
motif drawn here, no third-party asset, ADR-0011). Needs Pillow.

    python3 packaging/windows/make-wizard-art.py
"""
import math
import os

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
AMBER = (232, 150, 40)


def wizard(w, h, name, big):
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        t = y / h
        d.line([(0, y), (w, y)], fill=(int(18 + 10 * t), int(22 + 14 * t), int(30 + 30 * t)))
    n = w // 4 if big else w // 3
    for i in range(n):
        x = i * (w / n) + 1
        a = abs(math.sin(i * 0.55) * 0.6 + math.sin(i * 0.17 + 1) * 0.4)
        bh = (h * 0.18 if big else h * 0.45) * a + 2
        cy = h * 0.62 if big else h * 0.5
        d.rectangle([x, cy - bh, x + (w / n) - 2, cy + bh], fill=AMBER)
    im.save(os.path.join(HERE, name), "BMP")


def icon():
    s = 256
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    d.rounded_rectangle([8, 8, s - 8, s - 8], 40, fill=(18, 22, 30, 255))
    for i in range(9):
        h = 20 + 90 * abs(math.sin(i * 0.9 + 0.4))
        x = 36 + i * 20
        d.rounded_rectangle([x, 128 - h, x + 12, 128 + h], 5, fill=AMBER + (255,))
    im.save(os.path.join(HERE, "sonora.ico"), sizes=[(16, 16), (32, 32), (48, 48), (256, 256)])


wizard(164, 314, "wizard-large.bmp", True)
wizard(55, 58, "wizard-small.bmp", False)
icon()
