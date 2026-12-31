#!/usr/bin/env python3
"""Draw the launcher icon: two glowing eyes, original artwork. usage: make-icon.py <res dir>   needs Pillow"""
import os, sys
from PIL import Image, ImageChops, ImageDraw, ImageFilter

N = 1024
def mask(draw): m = Image.new('L', (N, N), 0); draw(ImageDraw.Draw(m)); return m
def blend(im, colour, m): return Image.composite(Image.new('RGB', (N, N), colour), im, m)

shade = Image.radial_gradient('L').resize((N * 2, N * 2)).crop((N // 2, N // 2, N * 3 // 2, N * 3 // 2))
im = blend(Image.new('RGB', (N, N), (44, 62, 104)), (10, 13, 26), shade.point(lambda v: min(255, v * 2)))
eyes = mask(lambda d: [d.ellipse([x - 88, 362, x + 88, 662], fill=255) for x in (322, 702)])
halo = ImageChops.lighter(eyes.filter(ImageFilter.GaussianBlur(60)), eyes.filter(ImageFilter.GaussianBlur(24)))
im = blend(blend(im, (150, 190, 255), halo.point(lambda v: v * 3 // 4)), (246, 250, 255), eyes)
shapes = {'app_icon': mask(lambda d: d.rounded_rectangle([24, 24, N - 24, N - 24], 210, fill=255)),
          'app_icon_round': mask(lambda d: d.ellipse([8, 8, N - 8, N - 8], fill=255))}
for name, px in dict(ldpi=36, mdpi=48, hdpi=72, xhdpi=96, xxhdpi=144, xxxhdpi=192).items():
    d = os.path.join(sys.argv[1], 'mipmap-' + name); os.makedirs(d, exist_ok=True)
    for file, m in shapes.items():
        out = im.convert('RGBA'); out.putalpha(m); out.resize((px, px), Image.LANCZOS).save(f'{d}/{file}.png')
