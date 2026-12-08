"""Build src/map_data.cpp: US states, Canadian provinces and ARRL NTS regions for the Map tab.

Source: Natural Earth 1:50m (public domain) admin-1 states/provinces with lakes, plus
admin-0 countries for Puerto Rico, the US Virgin Islands, Mexico and Greenland.
  python3 tools/make_map.py ne_50m_admin_1_states_provinces_lakes.geojson ne_50m_admin_0_countries.geojson \\
      [ne_10m_admin_2_counties.geojson]

Regions follow the ARRL NTS routing table (Public Service Communications Manual, chapter 9).
Coordinates are a Lambert conformal conic projection in units of 0.5 km; Hawaii is moved
into an inset box south-west of California.
"""
import json
import math
import sys

import shapely
import shapely.affinity
from shapely.geometry import MultiPolygon, Polygon, box, shape
from shapely.ops import polylabel, transform, unary_union

REGIONS = {
    1: ("1RN", "Eastern", "CT ME MA NH RI VT"),
    2: ("2RN", "Eastern", "NY NJ"),
    3: ("3RN", "Eastern", "DE DC MD PA"),
    4: ("4RN", "Eastern", "FL GA NC PR SC VA VI"),
    5: ("RN5", "Central", "AL AR LA MS OK TN TX"),
    6: ("RN6", "Pacific", "CA HI NV"),
    7: ("RN7", "Pacific", "AK AB BC ID MT OR WA"),
    8: ("8RN", "Eastern", "MI OH WV"),
    9: ("9RN", "Central", "IL IN KY WI"),
    10: ("TEN", "Central", "IA KS MB MN MO NE ND SK SD"),
    11: ("ECN", "Eastern", "NB NL NS ON PE QC"),
    12: ("TWN", "Pacific", "AZ CO NM UT WY"),
}
# Where a region name sits (lon, lat) when the middle of its largest piece is a poor spot.
REGION_LABEL_AT = {7: (-121, 52.5), 6: (-119.6, 38.2), 11: (-80, 51), 10: (-101.5, 53), 1: (-64.5, 41.0),
                   2: (-68.8, 38.8), 3: (-72.8, 35.4), 8: (-84.7, 43.9), 9: (-88.6, 39.6), 12: (-109.8, 37.0),
                   5: (-98.5, 31.0), 4: (-77.5, 29.5)}
HI_SHIFT = (36, 6)  # degrees: Hawaii drawn near 121 W, 26 N
REGION_OF = {code: r for r, (_, _, codes) in REGIONS.items() for code in codes.split()}

LAT0, LON0, P1, P2 = math.radians(45), math.radians(-96), math.radians(33), math.radians(60)
R = 6371.0
N = math.log(math.cos(P1) / math.cos(P2)) / math.log(math.tan(math.pi / 4 + P2 / 2) / math.tan(math.pi / 4 + P1 / 2))
F = math.cos(P1) * math.tan(math.pi / 4 + P1 / 2) ** N / N
RHO0 = R * F / math.tan(math.pi / 4 + LAT0 / 2) ** N
UNIT = 0.5  # km per stored unit


def lcc(lon, lat):
    if lon > 0:
        lon -= 360
    lam, phi = math.radians(lon), math.radians(lat)
    rho = R * F / math.tan(math.pi / 4 + phi / 2) ** N
    th = N * (lam - LON0)
    return rho * math.sin(th), -(RHO0 - rho * math.cos(th))  # y grows downward (screen)


def proj(geom):
    return shapely.transform(geom, lambda xy: __import__("numpy").array([lcc(a, b) for a, b in xy]).reshape(-1, 2))


def polys(g):
    if g.is_empty:
        return []
    if isinstance(g, Polygon):
        return [g]
    if hasattr(g, "geoms"):
        out = []
        for p in g.geoms:
            out += polys(p)
        return out
    return []


def main(admin1, admin0):
    clip = box(-180, 13, -50, 84)
    a1 = json.load(open(admin1, encoding="utf-8"))
    a0 = json.load(open(admin0, encoding="utf-8"))
    shapes = []  # code, name, kind, geometry (projected)
    for f in a1["features"]:
        p = f["properties"]
        if p.get("iso_a2") not in ("US", "CA"):
            continue
        g = shape(f["geometry"])
        # Aleutians cross 180: move the eastern-hemisphere parts west.
        g = MultiPolygon([Polygon([(x - 360 if x > 0 else x, y) for x, y in q.exterior.coords],
                                  [[(x - 360 if x > 0 else x, y) for x, y in i.coords] for i in q.interiors])
                          for q in polys(g)])
        if p["postal"] == "HI":
            g = MultiPolygon([shapely.affinity.translate(q, HI_SHIFT[0], HI_SHIFT[1])
                              for q in polys(g) if q.centroid.x > -161])
        kind = 0 if p["iso_a2"] == "US" else (2 if p["postal"] in ("YT", "NT", "NU") else 1)
        name = {"Québec": "Quebec"}.get(p["name"], p["name"])
        shapes.append([p["postal"], name, kind, proj(g.intersection(clip)).buffer(0)])
    for f in a0["features"]:
        p = f["properties"]
        iso = p.get("ISO_A2")
        if iso in ("PR", "VI"):
            name = {"PR": "Puerto Rico", "VI": "U.S. Virgin Islands"}[iso]
            shapes.append([iso, name, 0, proj(shape(f["geometry"]).intersection(clip)).buffer(0)])
        elif iso in ("MX", "GL"):
            shapes.append([iso, p["NAME"], 3, proj(shape(f["geometry"]).intersection(clip)).buffer(0)])

    hi = next(s[3] for s in shapes if s[0] == "HI")
    hb = hi.bounds
    inset = (hb[0] - 70, hb[1] - 70, hb[2] + 70, hb[3] + 70)

    full_states = {s[0]: s[3] for s in shapes if s[2] == 0}
    us_ca = [s for s in shapes if s[2] != 3]
    simp = shapely.coverage_simplify([s[3] for s in us_ca], tolerance=2.5, simplify_boundary=True)
    for s, g in zip(us_ca, simp):
        s[3] = g.buffer(0)
    for s in shapes:
        if s[2] == 3:
            s[3] = s[3].simplify(4)
    # Drop specks smaller than about 20 km².
    for s in shapes:
        s[3] = MultiPolygon([p for p in polys(s[3]) if p.area > 20])

    def ring(coords):
        pts = [(round(x / UNIT), round(y / UNIT)) for x, y in coords]
        out = []
        for q in pts:
            if not out or out[-1] != q:
                out.append(q)
        if len(out) > 1 and out[0] == out[-1]:
            out.pop()
        return out if len(out) >= 3 else None

    points, rings = [], []

    def add_rings(geoms, closed=True):
        first = len(rings)
        for poly in geoms:
            for coords in [poly.exterior.coords] + [i.coords for i in poly.interiors]:
                r = ring(coords)
                if r:
                    rings.append((len(points), len(r)))
                    points.extend(r)
        return first, len(rings) - first

    shape_rows = []
    for code, name, kind, g in shapes:
        ps = polys(g)
        if not ps:
            continue
        big = max(ps, key=lambda p: p.area)
        lab = polylabel(big, tolerance=2)
        if code == "FL":
            lab = shapely.Point(lab.x + 60, lab.y)
        if code == "MI":  # lower peninsula
            big = max(ps, key=lambda p: p.area)
        bx = big.bounds
        r0, rn = add_rings(ps)
        region = REGION_OF.get(code, 0) if kind != 3 else -1
        shape_rows.append((code, name, kind, region, r0, rn, lab.x / UNIT, lab.y / UNIT,
                           (bx[2] - bx[0]) / UNIT, (bx[3] - bx[1]) / UNIT))

    region_rows = []
    for r in REGIONS:
        parts = [s[3] for s in shapes if REGION_OF.get(s[0]) == r and s[2] != 3]
        u = unary_union([p.buffer(1.5) for p in parts]).buffer(-1.5)
        u = u.simplify(1.0)
        ps = [p for p in polys(u) if p.area > 20]
        big = max(ps, key=lambda p: p.area)
        anchor = polylabel(big, tolerance=2)
        lab = shapely.Point(*lcc(*REGION_LABEL_AT[r])) if r in REGION_LABEL_AT else anchor
        # A label set outside its region gets a leader line to the region's middle.
        if u.contains(lab):
            anchor = lab
        elif r in (1, 2, 3):
            anchor = polylabel(big, tolerance=2)
        r0, rn = add_rings(ps)
        region_rows.append((r, r0, rn, lab.x / UNIT, lab.y / UNIT, anchor.x / UNIT, anchor.y / UNIT))

    xs = [p[0] for p in points]
    ys = [p[1] for p in points]
    assert max(map(abs, xs + ys)) < 32767

    out = ["// Generated by tools/make_map.py from Natural Earth 1:50m (public domain). Do not edit.",
           '#include "map.h"', "namespace mapdata {",
           f"const int POINT_COUNT = {len(points)};",
           "const short POINTS[] = {"]
    flat = [v for p in points for v in p]
    for i in range(0, len(flat), 24):
        out.append(",".join(map(str, flat[i:i + 24])) + ",")
    out.append("};")
    out.append(f"const int RING_COUNT = {len(rings)};")
    out.append("const int RINGS[][2] = {")
    for i in range(0, len(rings), 8):
        out.append(" ".join("{%d,%d}," % r for r in rings[i:i + 8]))
    out.append("};")
    out.append(f"const int SHAPE_COUNT = {len(shape_rows)};")
    out.append("const MapShape SHAPES[] = {")
    for c, n, k, reg, r0, rn, lx, ly, w, h in shape_rows:
        out.append('{"%s", "%s", %d, %d, %d, %d, %.1ff, %.1ff, %.1ff, %.1ff},' % (c, n, k, reg, r0, rn, lx, ly, w, h))
    out.append("};")
    out.append("const MapRegion REGIONS[] = {")
    for r, r0, rn, lx, ly, ax, ay in region_rows:
        net, area, codes = REGIONS[r]
        out.append('{%d, "%s", "%s Area", "%s", %d, %d, %.1ff, %.1ff, %.1ff, %.1ff},'
                   % (r, net, area, codes, r0, rn, lx, ly, ax, ay))
    out.append("};")
    out.append("const int REGION_COUNT = %d;" % len(region_rows))
    out.append("const float HAWAII_INSET[4] = {%.1ff, %.1ff, %.1ff, %.1ff};" % tuple(v / UNIT for v in inset))
    out.append("} // namespace mapdata")
    open("src/map_data.cpp", "w").write("\n".join(out) + "\n")
    print(len(points), "points", len(rings), "rings", len(shape_rows), "shapes")
    return full_states




def counties(path, states):
    """Build src/county_data.cpp: US county outlines (Natural Earth 1:10m admin-2)."""
    data = json.load(open(path, encoding="utf-8"))
    rows = []
    for f in data["features"]:
        p = f["properties"]
        st = p.get("REGION")
        if p.get("ISO_A2") != "US" or not st or st in ("PR", "VI", "GU", "AS", "MP"):
            continue
        g = shape(f["geometry"])
        g = MultiPolygon([Polygon([(x - 360 if x > 0 else x, y) for x, y in q.exterior.coords],
                                  [[(x - 360 if x > 0 else x, y) for x, y in i.coords] for i in q.interiors])
                          for q in polys(g)])
        if st == "HI":
            g = MultiPolygon([shapely.affinity.translate(q, HI_SHIFT[0], HI_SHIFT[1])
                              for q in polys(g) if q.centroid.x > -161])
            if g.is_empty:
                continue
        name = p.get("NAME_EN") or p.get("NAME")
        kind = p.get("TYPE") or "County"
        g = proj(g).buffer(0)
        if st in states:  # keep counties out of the Great Lakes and other water the state map leaves out
            g = g.intersection(states[st].buffer(0.3))
        if g.is_empty:
            continue
        rows.append([st, name, kind, g])
    simp = shapely.coverage_simplify([r[3] for r in rows], tolerance=0.6, simplify_boundary=True)
    points, rings, out_rows = [], [], []
    for r, g in zip(rows, simp):
        ps = [q for q in polys(g.buffer(0)) if q.area > 0.5]
        if not ps:
            continue
        first = len(rings)
        for q in ps:
            for coords in [q.exterior.coords] + [i.coords for i in q.interiors]:
                pts = []
                for x, y in coords:
                    v = (round(x / UNIT), round(y / UNIT))
                    if not pts or pts[-1] != v:
                        pts.append(v)
                if len(pts) > 1 and pts[0] == pts[-1]:
                    pts.pop()
                if len(pts) >= 3:
                    rings.append((len(points), len(pts)))
                    points.extend(pts)
        big = max(ps, key=lambda q: q.area)
        lab = polylabel(big, tolerance=1)
        bx = big.bounds
        out_rows.append((r[0], r[1].replace('"', "'"), r[2], first, len(rings) - first, lab.x / UNIT, lab.y / UNIT,
                         (bx[2] - bx[0]) / UNIT, (bx[3] - bx[1]) / UNIT))
    out_rows.sort(key=lambda r: (r[0], r[1]))
    out = ["// Generated by tools/make_map.py from Natural Earth 1:10m admin-2 counties (public domain). Do not edit.",
           '#include "map.h"', "namespace mapdata {", f"const int COUNTY_POINT_COUNT = {len(points)};",
           "const short COUNTY_POINTS[] = {"]
    flat = [v for p in points for v in p]
    for i in range(0, len(flat), 24):
        out.append(",".join(map(str, flat[i:i + 24])) + ",")
    out += ["};", f"const int COUNTY_RING_COUNT = {len(rings)};", "const int COUNTY_RINGS[][2] = {"]
    for i in range(0, len(rings), 8):
        out.append(" ".join("{%d,%d}," % r for r in rings[i:i + 8]))
    out += ["};", f"const int COUNTY_COUNT = {len(out_rows)};", "const MapCounty COUNTIES[] = {"]
    for st, n, k, r0, rn, lx, ly, w, h in out_rows:
        out.append('{"%s", "%s", "%s", %d, %d, %.1ff, %.1ff, %.1ff, %.1ff},' % (st, n, k, r0, rn, lx, ly, w, h))
    out += ["};", "} // namespace mapdata"]
    open("src/county_data.cpp", "w", encoding="utf-8").write("\n".join(out) + "\n")
    print(len(points), "county points", len(out_rows), "counties")


if __name__ == "__main__":
    full = main(sys.argv[1], sys.argv[2])
    if len(sys.argv) > 3:
        counties(sys.argv[3], full)
