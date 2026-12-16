#!/usr/bin/env python3
"""Extract smooth TrueType glyph outlines for digits '0'..'9' from
AtkinsonHyperlegible-Bold.ttf (SIL Open Font License 1.1) and generate
apps/csweb-tv/src/ui/theme/top10_digits.hpp with normalized Bezier-flattened
closed contours for hollow-stroked Top 10 rank numerals.
"""
import os
import struct
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
TTF_PATH = os.path.join(
    ROOT, "external", "webos-native-app-kit", "assets", "fonts", "AtkinsonHyperlegible-Bold.ttf"
)
OUT_PATH = os.path.join(ROOT, "apps", "csweb-tv", "src", "ui", "theme", "top10_digits.hpp")


def read_tables(data):
    num_tables = struct.unpack_from(">H", data, 4)[0]
    tables = {}
    for i in range(num_tables):
        off = 12 + i * 16
        tag = data[off : off + 4].decode("ascii", errors="replace")
        t_off, t_len = struct.unpack_from(">II", data, off + 8)
        tables[tag] = (t_off, t_len)
    return tables


def cmap_format4(data, cmap_off):
    num_sub = struct.unpack_from(">H", data, cmap_off + 2)[0]
    sub_off = None
    for i in range(num_sub):
        plat, enc, off = struct.unpack_from(">HHI", data, cmap_off + 4 + i * 8)
        if (plat == 3 and enc in (1, 10)) or plat == 0:
            fmt = struct.unpack_from(">H", data, cmap_off + off)[0]
            if fmt == 4:
                sub_off = cmap_off + off
                break
    if sub_off is None:
        raise RuntimeError("No cmap format 4 subtable found")
    seg_count = struct.unpack_from(">H", data, sub_off + 6)[0] // 2
    end_codes = struct.unpack_from(f">{seg_count}H", data, sub_off + 14)
    start_codes = struct.unpack_from(f">{seg_count}H", data, sub_off + 16 + seg_count * 2)
    id_deltas = struct.unpack_from(f">{seg_count}h", data, sub_off + 16 + seg_count * 4)
    id_range_offs = struct.unpack_from(f">{seg_count}H", data, sub_off + 16 + seg_count * 6)
    range_base = sub_off + 16 + seg_count * 6
    mapping = {}
    for ch in "0123456789":
        cp = ord(ch)
        for s in range(seg_count):
            if start_codes[s] <= cp <= end_codes[s]:
                if id_range_offs[s] == 0:
                    gid = (cp + id_deltas[s]) & 0xFFFF
                else:
                    addr = range_base + s * 2 + id_range_offs[s] + (cp - start_codes[s]) * 2
                    gid = struct.unpack_from(">H", data, addr)[0]
                    if gid != 0:
                        gid = (gid + id_deltas[s]) & 0xFFFF
                mapping[ch] = gid
                break
    return mapping


def parse_simple_glyph(data, glyf_off):
    num_contours = struct.unpack_from(">h", data, glyf_off)[0]
    if num_contours <= 0:
        return []
    end_pts = struct.unpack_from(f">{num_contours}H", data, glyf_off + 10)
    ins_len = struct.unpack_from(">H", data, glyf_off + 10 + num_contours * 2)[0]
    pos = glyf_off + 12 + num_contours * 2 + ins_len
    n_pts = end_pts[-1] + 1

    flags = []
    while len(flags) < n_pts:
        f = data[pos]
        pos += 1
        flags.append(f)
        if f & 0x08:
            rep = data[pos]
            pos += 1
            flags.extend([f] * rep)

    xs = []
    x = 0
    for f in flags:
        if f & 0x02:
            dx = data[pos]
            pos += 1
            x += dx if (f & 0x10) else -dx
        elif not (f & 0x10):
            x += struct.unpack_from(">h", data, pos)[0]
            pos += 2
        xs.append(x)

    ys = []
    y = 0
    for f in flags:
        if f & 0x04:
            dy = data[pos]
            pos += 1
            y += dy if (f & 0x20) else -dy
        elif not (f & 0x20):
            y += struct.unpack_from(">h", data, pos)[0]
            pos += 2
        ys.append(y)

    contours = []
    start = 0
    for end in end_pts:
        pts = [(xs[i], ys[i], bool(flags[i] & 0x01)) for i in range(start, end + 1)]
        contours.append(flatten_contour(pts))
        start = end + 1
    return contours


def flatten_contour(pts):
    # Expand implied on-curve midpoints between consecutive off-curve points
    expanded = []
    n = len(pts)
    for i in range(n):
        x0, y0, on0 = pts[i]
        x1, y1, on1 = pts[(i + 1) % n]
        expanded.append((x0, y0, on0))
        if not on0 and not on1:
            expanded.append(((x0 + x1) * 0.5, (y0 + y1) * 0.5, True))
    # Rotate so first point is on-curve
    first_on = next((i for i, p in enumerate(expanded) if p[2]), 0)
    expanded = expanded[first_on:] + expanded[:first_on]

    out = []
    m = len(expanded)
    i = 0
    while i < m:
        x0, y0, on0 = expanded[i]
        nx, ny, on1 = expanded[(i + 1) % m]
        if on1:
            out.append((x0, y0))
            i += 1
        else:
            x2, y2, _ = expanded[(i + 2) % m]
            steps = 16
            for s in range(steps):
                t = s / steps
                u = 1.0 - t
                px = u * u * x0 + 2 * u * t * nx + t * t * x2
                py = u * u * y0 + 2 * u * t * ny + t * t * y2
                out.append((px, py))
            i += 2
    return out


def main():
    with open(TTF_PATH, "rb") as f:
        data = f.read()
    tables = read_tables(data)
    head_off = tables["head"][0]
    loca_fmt = struct.unpack_from(">h", data, head_off + 50)[0]
    cmap = cmap_format4(data, tables["cmap"][0])
    loca_off = tables["loca"][0]
    glyf_base = tables["glyf"][0]
    hmtx_off = tables["hmtx"][0]

    glyph_data = {}
    all_y_min = 1e9
    all_y_max = -1e9
    for ch in "0123456789":
        gid = cmap[ch]
        if loca_fmt == 0:
            o0, o1 = struct.unpack_from(">HH", data, loca_off + gid * 2)
            o0, o1 = o0 * 2, o1 * 2
        else:
            o0, o1 = struct.unpack_from(">II", data, loca_off + gid * 4)
        adv = struct.unpack_from(">H", data, hmtx_off + gid * 4)[0]
        contours = [] if o0 == o1 else parse_simple_glyph(data, glyf_base + o0)
        for c in contours:
            for _, y in c:
                all_y_min = min(all_y_min, y)
                all_y_max = max(all_y_max, y)
        glyph_data[ch] = (adv, contours)

    h_span = max(1.0, all_y_max - all_y_min)

    lines = [
        "// Auto-generated by tools/gen_top10_digits.py",
        "// Font: Atkinson Hyperlegible Bold (SIL Open Font License 1.1)",
        "#pragma once",
        "#include <vector>",
        "",
        "namespace csweb::ui::top10_digits {",
        "struct Pt { float x, y; };",
        "struct Glyph { float advance; std::vector<std::vector<Pt>> contours; };",
        "inline const Glyph &glyph(char d) {",
    ]
    for ch in "0123456789":
        adv, contours = glyph_data[ch]
        adv_n = round(adv / h_span, 4)
        lines.append(f"    static const Glyph g_{ch} = {{{adv_n}f, {{")
        for c in contours:
            pts_str = ", ".join(
                f"{{{round(x / h_span, 4)}f, {round((all_y_max - y) / h_span, 4)}f}}"
                for x, y in c
            )
            lines.append(f"        {{{pts_str}}},")
        lines.append("    }};")
    lines.append("    switch (d) {")
    for ch in "0123456789":
        lines.append(f"        case '{ch}': return g_{ch};")
    lines.append("        default: return g_0;")
    lines.append("    }")
    lines.append("}")
    lines.append("}  // namespace csweb::ui::top10_digits")

    os.makedirs(os.path.dirname(OUT_PATH), exist_ok=True)
    with open(OUT_PATH, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
    print(f"Generated {OUT_PATH} from {TTF_PATH}")


if __name__ == "__main__":
    main()
