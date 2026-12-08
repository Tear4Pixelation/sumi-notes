"""OKLab/OKLCh, gamut, contrast and CVD helpers for the themes review (docs/agent/themes-review.md).

Analysis only, not part of any build.  Matches ulib/oklab.cpp's conversions (Ottosson's matrices,
sRGB transfer) closely enough for measurement; it is NOT bit-identical and must never be used to
regenerate cusp-walk-1 output - that comes from dump_palettes.cpp.
"""
import math


def srgb_to_linear(channel):
    return channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4


def linear_to_srgb(channel):
    return 12.92 * channel if channel <= 0.0031308 else 1.055 * channel ** (1 / 2.4) - 0.055


def hex_to_rgb(hex_color):
    hex_color = hex_color.lstrip('#')
    return tuple(int(hex_color[i:i + 2], 16) / 255 for i in (0, 2, 4))


def rgb_to_hex(rgb):
    return '#' + ''.join('%02x' % max(0, min(255, round(channel * 255))) for channel in rgb)


def linear_rgb_to_oklab(red, green, blue):
    long_ = 0.4122214708 * red + 0.5363325363 * green + 0.0514459929 * blue
    medium = 0.2119034982 * red + 0.6806995451 * green + 0.1073969566 * blue
    short = 0.0883024619 * red + 0.2817188376 * green + 0.6299787005 * blue
    long_, medium, short = (math.copysign(abs(value) ** (1 / 3), value) for value in (long_, medium, short))
    return (0.2104542553 * long_ + 0.7936177850 * medium - 0.0040720468 * short,
            1.9779984951 * long_ - 2.4285922050 * medium + 0.4505937099 * short,
            0.0259040371 * long_ + 0.7827717662 * medium - 0.8086757660 * short)


def oklab_to_linear_rgb(lightness, axis_a, axis_b):
    long_ = (lightness + 0.3963377774 * axis_a + 0.2158037573 * axis_b) ** 3
    medium = (lightness - 0.1055613458 * axis_a - 0.0638541728 * axis_b) ** 3
    short = (lightness - 0.0894841775 * axis_a - 1.2914855480 * axis_b) ** 3
    return (4.0767416621 * long_ - 3.3077115913 * medium + 0.2309699292 * short,
            -1.2684380046 * long_ + 2.6097574011 * medium - 0.3413193965 * short,
            -0.0041960863 * long_ - 0.7034186147 * medium + 1.7076147010 * short)


def hex_to_oklab(hex_color):
    return linear_rgb_to_oklab(*(srgb_to_linear(channel) for channel in hex_to_rgb(hex_color)))


def oklab_to_oklch(lab):
    lightness, axis_a, axis_b = lab
    return lightness, math.hypot(axis_a, axis_b), math.degrees(math.atan2(axis_b, axis_a)) % 360


def hex_to_oklch(hex_color):
    return oklab_to_oklch(hex_to_oklab(hex_color))


def oklch_to_linear(lightness, chroma, hue):
    radians = math.radians(hue)
    return oklab_to_linear_rgb(lightness, chroma * math.cos(radians), chroma * math.sin(radians))


def in_gamut(lightness, chroma, hue, eps=1e-6):
    return all(-eps <= channel <= 1 + eps for channel in oklch_to_linear(lightness, chroma, hue))


def max_chroma(lightness, hue):
    low, high = 0.0, 0.4
    for _ in range(30):
        mid = (low + high) / 2
        if in_gamut(lightness, mid, hue):
            low = mid
        else:
            high = mid
    return low


_cusp_cache = {}


def cusp(hue):
    key = round(hue, 1)
    if key not in _cusp_cache:
        best = (0, 0)
        for step in range(1, 100):
            lightness = step / 100
            chroma = max_chroma(lightness, hue)
            if chroma > best[1]:
                best = (lightness, chroma)
        _cusp_cache[key] = best
    return _cusp_cache[key]


def oklch_to_hex(lightness, chroma, hue):
    """Gamut-maps by reducing chroma at constant L and h (never clipping channels)."""
    chroma = min(chroma, max_chroma(lightness, hue))
    return rgb_to_hex(tuple(linear_to_srgb(max(0.0, min(1.0, channel)))
                            for channel in oklch_to_linear(lightness, chroma, hue)))


def rel_luminance(hex_color):
    red, green, blue = (srgb_to_linear(channel) for channel in hex_to_rgb(hex_color))
    return 0.2126 * red + 0.7152 * green + 0.0722 * blue


def contrast(hex_one, hex_two):
    lum_one, lum_two = rel_luminance(hex_one), rel_luminance(hex_two)
    return (max(lum_one, lum_two) + 0.05) / (min(lum_one, lum_two) + 0.05)


def delta_e(hex_one, hex_two):
    lab_one, lab_two = hex_to_oklab(hex_one), hex_to_oklab(hex_two)
    return math.dist(lab_one, lab_two)


def composite(fg_hex, alpha, bg_hex):
    fg, bg = hex_to_rgb(fg_hex), hex_to_rgb(bg_hex)
    return rgb_to_hex(tuple(alpha * fore + (1 - alpha) * back for fore, back in zip(fg, bg)))


# Machado et al. 2009 CVD matrices at full severity, applied in linear RGB
_CVD = {
    'deutan': ((0.367322, 0.860646, -0.227968), (0.280085, 0.672501, 0.047413), (-0.011820, 0.042940, 0.968881)),
    'protan': ((0.152286, 1.052583, -0.204868), (0.114503, 0.786281, 0.099216), (-0.003882, -0.048116, 1.051998)),
    'tritan': ((1.255528, -0.076749, -0.178779), (-0.078411, 0.930809, 0.147602), (0.004733, 0.691367, 0.303900)),
}


def simulate_cvd(hex_color, kind):
    linear = [srgb_to_linear(channel) for channel in hex_to_rgb(hex_color)]
    matrix = _CVD[kind]
    out = [sum(matrix[row][col] * linear[col] for col in range(3)) for row in range(3)]
    return rgb_to_hex(tuple(linear_to_srgb(max(0.0, min(1.0, channel))) for channel in out))


def min_pairwise(hex_colors, metric=delta_e):
    best = (9.0, None, None)
    for i in range(len(hex_colors)):
        for other in range(i + 1, len(hex_colors)):
            distance = metric(hex_colors[i], hex_colors[other])
            if distance < best[0]:
                best = (distance, i, other)
    return best


def count_pairs_below(hex_colors, threshold):
    return sum(1 for i in range(len(hex_colors)) for other in range(i + 1, len(hex_colors))
               if delta_e(hex_colors[i], hex_colors[other]) < threshold)
