#!/usr/bin/env python3
"""Draw the launcher icon: a horned mask with two eyes, drawn here from plain shapes. usage: make-icon.py <res dir>   needs Pillow"""
import os, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter

N = 1024
def mask(draw): m = Image.new('L', (N, N), 0); draw(ImageDraw.Draw(m)); return m
def blend(im, colour, m): return Image.composite(Image.new('RGB', (N, N), colour), im, m)

shade = Image.radial_gradient('L').resize((N * 2, N * 2)).crop((N // 2, N // 2, N * 3 // 2, N * 3 // 2))
im = blend(Image.new('RGB', (N, N), (44, 62, 104)), (10, 13, 26), shade.point(lambda v: min(255, v * 2)))
def horn(d, side):   # a crescent: outer curve up, inner curve back
    def curve(a, b, c, e): return [tuple((1 - t) ** 3 * a[k] + 3 * (1 - t) ** 2 * t * b[k] + 3 * (1 - t) * t * t * c[k] + t ** 3 * e[k] for k in (0, 1)) for t in (i / 60 for i in range(61))]
    pts = curve((300, 560), (130, 430), (170, 200), (400, 130)) + curve((400, 130), (290, 250), (330, 380), (480, 470))
    d.polygon([(x if side < 0 else N - x, y) for x, y in pts], fill=255)
def head(d):
    horn(d, -1); horn(d, 1)
    d.rounded_rectangle([272, 430, N - 272, 880], 105, fill=255)      # a square head with round corners
face = mask(head).filter(ImageFilter.GaussianBlur(9)).point(lambda v: max(0, min(255, (v - 118) * 12)))   # round the joins
eyes = mask(lambda d: [d.ellipse([x - 66, 580, x + 66, 745], fill=255) for x in (398, N - 398)])
halo = face.filter(ImageFilter.GaussianBlur(45))
im = blend(blend(im, (110, 145, 215), halo.point(lambda v: v // 2)), (240, 243, 248), face)
im = blend(im, (10, 13, 26), eyes)
shapes = {'app_icon': mask(lambda d: d.rounded_rectangle([24, 24, N - 24, N - 24], 210, fill=255)),
          'app_icon_round': mask(lambda d: d.ellipse([8, 8, N - 8, N - 8], fill=255))}
for name, px in dict(ldpi=36, mdpi=48, hdpi=72, xhdpi=96, xxhdpi=144, xxxhdpi=192).items():
    d = os.path.join(sys.argv[1], 'mipmap-' + name); os.makedirs(d, exist_ok=True)
    for file, m in shapes.items():
        out = im.convert('RGBA'); out.putalpha(m); out.resize((px, px), Image.LANCZOS).save(f'{d}/{file}.png')
