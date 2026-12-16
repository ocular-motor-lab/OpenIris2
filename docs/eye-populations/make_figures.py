#!/usr/bin/env python3
"""Draws each species' eye model to scale from its eye population entry (populations/species.json, plus the human's from populations/eye-models.json).

    python3 docs/eye-populations/make_figures.py            # all species and the comparison
    python3 docs/eye-populations/make_figures.py mouse      # one

Writes docs/images/eye-populations/<name>.svg and comparison.svg. Plain Python, no libraries. Run it again when an entry
changes (the figure is the entry's numbers drawn, nothing else): like docs/images/eye-model.svg, which `openiris2-render
--eye-model-figure` draws for the human eye.

What a figure shows (README, "What an entry says"): the right eye from above, a horizontal section, looking along its optic
axis, forward to the right and the nose up. Everything is in the entry's own terms (version 2: PLUGINS-SPEC 8.5.4): the sclera (the sphere about B through the limbus, radius R, the entry's
scale, what the renderer draws and what turns about B), the cornea's sphere out to the limbus, the iris in the limbus's plane, the pupil's smallest and
largest real size, the entrance pupil (the pupil as the camera sees it, `pupil_offset` behind the limbus's plane: in front of it when negative), the rest center B, alpha. Parts whose numbers are stand-ins (the human's, carried over) are orange and dashed.
Not from the species, said in the figure: the lids (the renderer's human lids, scaled by R / 12.33) and the iris's root (0.94 of the
limbus's radius, Le Grand's). The second panel puts the two eyes in the head, the eyes' distance apart, each turned by alpha from
the line of sight (looking straight ahead): how lateral the eyes look.
"""
import json
import math
import pathlib
import sys

N_AQ = 1.336
HERE = pathlib.Path(__file__).resolve().parent
OUT = HERE.parent / "images" / "eye-populations"

# Colors
INK, MUTED, FAINT = "#1f2937", "#6b7280", "#d1d5db"
MEAS, STAND = "#1f3a5f", "#c2410c"
OPTIC, SIGHT, PUPIL, LID = "#2563eb", "#15803d", "#b91c1c", "#9ca3af"


LE_GRAND_R = 12.3347  # Le Grand's globe radius in populations/eye-models.json: the renderer's lids are drawn for it


def derive(e):
    """Everything the figure draws, in mm and degrees, from an entry (version 2: the scale R is the globe's radius, as typed; the cornea's center follows it)."""
    R = e["radius"]["mean_mm"]
    Rc = e["cornea_radius"]["mean"] * R
    W2 = e["iris_radius"]["mean"] * R              # the limbus's radius
    assert W2 < Rc and W2 < R, "the limbus must fit on the cornea and on the globe"
    # The cornea's center follows R, the cornea's radius and the iris's width (the core's derive_cornea_center): the cornea's sphere goes through the
    # ring of the iris's width on the globe's sphere. The entry has no mean for it (a file that still has one is checked against this).
    c1 = math.sqrt(R * R - W2 * W2) - math.sqrt(Rc * Rc - W2 * W2)
    if "mean" in e["cornea_offset"]:
        assert abs(e["cornea_offset"]["mean"] * R - c1) < 1e-3 * R, "cornea_offset's mean is not the one R, the cornea's radius and the iris make"
    DB = c1 + Rc                                   # B to the apex
    xl = c1 + math.sqrt(Rc * Rc - W2 * W2)         # the limbus's plane: the iris is in it
    delta = e["pupil_offset"]["mean"] * R          # the entrance pupil behind the limbus's plane (negative: in front of it)
    ent = DB - (xl - delta)                        # the entrance pupil's depth behind the apex
    d = dict(R=R, Rc=Rc, DB=DB, c1=c1, e=ent, delta=delta, M=1.0 + (N_AQ - 1.0) * ent / Rc, W2=W2, xl=xl,
             phi=math.degrees(math.asin(W2 / Rc)), theta=math.degrees(math.atan2(W2, xl)),
             ah=e["alpha_deg"]["h"], av=e["alpha_deg"]["v"],
             pmin=e["pupil_min"]["mean"] * R, pmax=e["pupil_max"]["mean"] * R,
             ied=e["eye_distance"]["mean"] * R if "eye_distance" in e else None, s=R / LE_GRAND_R,
             stand=set(e.get("stand_ins", [])))
    o = e.get("optics")
    if o:
        d.update(lens_depth=o["lens_depth"]["mean"] * R, lens_t=o["lens_thickness"]["mean"] * R,
                 lens_r3=o["lens_front_radius"]["mean"] * R, lens_r4=o["lens_back_radius"]["mean"] * R)
        d["c4"] = DB - (d["lens_depth"] + d["lens_t"] - d["lens_r4"])
        d["lens_eq"], d["lens_closed"] = lens_equator(d["lens_t"], d["lens_r3"], d["lens_r4"])
    return d


def lens_equator(t, r3, r4):
    """The lens's equatorial radius: where the front and back spherical caps meet, for a thickness t. (radius, True) when the two
    caps can make a lens that thick; otherwise the widest they can (their smaller radius) and False."""
    def thick(a):
        return (r3 - math.sqrt(max(r3 * r3 - a * a, 0))) + (r4 - math.sqrt(max(r4 * r4 - a * a, 0)))
    amax = min(r3, r4)
    if thick(amax) < t:
        return amax, False
    lo, hi = 0.0, amax
    for _ in range(60):
        mid = (lo + hi) / 2
        if thick(mid) < t:
            lo = mid
        else:
            hi = mid
    return (lo + hi) / 2, True


# ---- SVG helpers ----

def f(x):
    return f"{x:.1f}"


def line(x1, y1, x2, y2, color=INK, w=1.2, dash=None, op=1.0):
    da = f' stroke-dasharray="{dash}"' if dash else ""
    return (f'<line x1="{f(x1)}" y1="{f(y1)}" x2="{f(x2)}" y2="{f(y2)}" stroke="{color}" stroke-width="{w}"{da}'
            f' stroke-opacity="{op}" stroke-linecap="round"/>')


def poly(pts, color=INK, w=1.6, dash=None, fill="none"):
    da = f' stroke-dasharray="{dash}"' if dash else ""
    p = " ".join(f"{f(x)},{f(y)}" for x, y in pts)
    return f'<polyline points="{p}" fill="{fill}" stroke="{color}" stroke-width="{w}"{da} stroke-linejoin="round" stroke-linecap="round"/>'


def text(x, y, s, size=13, color=INK, anchor="start", weight=None, italic=False):
    wt = f' font-weight="{weight}"' if weight else ""
    it = ' font-style="italic"' if italic else ""
    s = s.replace("&", "&amp;").replace("<", "&lt;")
    return f'<text x="{f(x)}" y="{f(y)}" font-size="{size}" fill="{color}" text-anchor="{anchor}"{wt}{it}>{s}</text>'


def arc_pts(cx, cy, r, a0, a1, n=120):
    """Points on a circle (SVG coordinates, angles in degrees, counter-clockwise as drawn: y flipped)."""
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / n)), cy - r * math.sin(math.radians(a0 + (a1 - a0) * i / n)))
            for i in range(n + 1)]


def dim(x1, y, x2, label, color=INK, tick=5, size=12, above=False):
    """A horizontal dimension line from x1 to x2 at height y with its label."""
    out = [line(x1, y, x2, y, color, 1.0), line(x1, y - tick, x1, y + tick, color, 1.0), line(x2, y - tick, x2, y + tick, color, 1.0)]
    out.append(text((x1 + x2) / 2, y - 6 if above else y + 16, label, size, color, "middle"))
    return out


def stand_color(d, key):
    return STAND if key in d["stand"] else MEAS


def stand_dash(d, key):
    return "6 4" if key in d["stand"] else None


# ---- the section ----

def section(d, xa, yc, px, annotate=True, simple=False):
    """The right eye from above: B at the origin, forward to the right (+x), nasal up (+y). The apex is at x = xa."""
    xB = xa - d["DB"] * px

    def X(x):
        return xB + x * px

    def Y(y):
        return yc - y * px

    o = []
    R, Rc, DB = d["R"], d["Rc"], d["DB"]
    # The renderer's lids (the human's, scaled by R / 12.33): a sphere 0.3 s outside the apex, the corners at 55 deg either side.
    rl = DB + 0.3 * d["s"]
    if not simple:
        o.append(poly(arc_pts(X(0), Y(0), rl * px, -55, 55), LID, 2.6))
        for sign in (-1, 1):
            ang = math.radians(55 * sign)
            x1, y1 = X(rl * math.cos(ang)), Y(rl * math.sin(ang))
            o.append(line(x1, y1, x1 + 40 * math.cos(ang), y1 - 40 * math.sin(ang), LID, 2.6))
    # The sclera as the renderer draws it: the sphere about B through the limbus. It is the eye's surface, and what turns about B.
    # Its radius is R, the entry's scale (the loader checks it against the cornea and the iris).
    o.append(f'<circle cx="{f(X(0))}" cy="{f(Y(0))}" r="{f(R * px)}" fill="#f9fafb" stroke="{MEAS}" stroke-width="1.8"/>')
    # The cornea: its sphere's cap out to the limbus.
    ccx = DB - Rc
    phi = d["phi"]
    ck = "cornea_radius"
    o.append(poly(arc_pts(X(ccx), Y(0), Rc * px, -phi, phi), stand_color(d, ck), 3.2, stand_dash(d, ck)))
    # The limbus.
    ik = "iris_radius"
    ic = stand_color(d, ik)
    for sign in (-1, 1):
        o.append(f'<circle cx="{f(X(d["xl"]))}" cy="{f(Y(sign * d["W2"]))}" r="4.2" fill="white" stroke="{ic}" stroke-width="2"/>')
    # The lens (from the entry's optics block): front vertex at lens_depth behind the apex, thickness t, the radii the entry gives.
    if "lens_t" in d:
        xf = DB - d["lens_depth"]
        xb = xf - d["lens_t"]
        ae = d["lens_eq"]
        r3, r4 = d["lens_r3"], d["lens_r4"]
        af = math.degrees(math.asin(min(ae / r3, 1)))
        ab = math.degrees(math.asin(min(ae / r4, 1)))
        front = [(X(xf - r3 + r3 * math.cos(math.radians(t))), Y(r3 * math.sin(math.radians(t)))) for t in [af - 2 * af * i / 60 for i in range(61)]]
        back = [(X(xb + r4 - r4 * math.cos(math.radians(t))), Y(r4 * math.sin(math.radians(t)))) for t in [-ab + 2 * ab * i / 60 for i in range(61)]]
        lc = INK if d["lens_closed"] else "#b91c1c"
        sk = "lens_front_radius" in d["stand"] or "lens_back_radius" in d["stand"]
        o.append(poly(front + back, STAND if sk else "#a16207", 1.6, "6 4" if (sk or not d["lens_closed"]) else None, fill="#fef9c3"))
        # the two mirrors' centers of curvature, on the optic axis: P1's (the cornea's) and P4's (the posterior lens surface's)
        for key, lab in (("c1", "c1"), ("c4", "c4")):
            cxm = X(d[key])
            o.append(f'<circle cx="{f(cxm)}" cy="{f(Y(0))}" r="3.4" fill="{OPTIC}"/>')
            if annotate:
                o.append(text(cxm, Y(0) - 10, lab, 12, OPTIC, "middle", "600"))
    xp = d["xl"]  # the iris is in the limbus's plane (the renderer's)
    root = 0.94 * d["W2"]
    pm = d["pmax"] / 2
    for sign in (-1, 1):
        o.append(line(X(xp), Y(sign * pm), X(xp), Y(sign * root), "#78350f", 4.0))
    pk = "pupil_max" if "pupil_max" in d["stand"] else "pupil_min"
    for sign in (-1, 1):
        o.append(line(X(xp) - 7, Y(sign * d["pmin"] / 2), X(xp) + 7, Y(sign * d["pmin"] / 2), STAND if "pupil_min" in d["stand"] else PUPIL, 2.4))
        o.append(line(X(xp) - 7, Y(sign * pm), X(xp) + 7, Y(sign * pm), STAND if "pupil_max" in d["stand"] else PUPIL, 2.4))
    xe = DB - d["e"]
    me = d["M"] * pm
    o.append(line(X(xe), Y(-me), X(xe), Y(me), PUPIL, 1.4, "5 3"))
    if not simple:
        # Axes through B: the optic axis (the cornea's and lens's), and the line of sight alpha nasal of it.
        o.append(line(X(-R) - 14, Y(0), X(DB) + 150, Y(0), OPTIC, 1.4, "2 4"))
        k = math.radians(d["ah"])
        L = max(R * px * 1.25, 150)
        kc = stand_color(d, "alpha")
        o.append(line(X(0), Y(0), X(0) + L * math.cos(k), Y(0) - L * math.sin(k), SIGHT if "alpha" not in d["stand"] else STAND, 1.8,
                      "7 4" if "alpha" in d["stand"] else None))
        if abs(d["ah"]) > 0.5:
            ar = min(46, 0.4 * R * px)
            o.append(poly(arc_pts(X(0), Y(0), ar, 0, d["ah"], 40), SIGHT if "alpha" not in d["stand"] else STAND, 1.4))
            o.append(text(X(0) + ar * 1.25 * math.cos(k / 2) + 6, Y(0) - ar * 1.25 * math.sin(k / 2) + 4, f"α {d['ah']:.0f}°", 13,
                          SIGHT if "alpha" not in d["stand"] else STAND))
    # B
    bc = STAND if "center_depth" in d["stand"] else MEAS
    o.append(line(X(0) - 7, Y(0), X(0) + 7, Y(0), bc, 2))
    o.append(line(X(0), Y(0) - 7, X(0), Y(0) + 7, bc, 2))
    o.append(text(X(0) - 10, Y(0) + 22, "B", 14, bc, "end", "600"))
    if not annotate:
        return o, X, Y
    # Labels on the figure
    bottom = Y(0) + R * px
    # Dimension lines below the globe: B to the apex, the apex to the pupil plane and to the entrance pupil.
    yb = bottom + 40
    col = lambda key: STAND if key in d["stand"] else INK
    o += [line(X(0), Y(0) + 8, X(0), yb + 5, FAINT, 0.8), line(X(DB), Y(0) + 8, X(DB), yb + 55, FAINT, 0.8),
          line(X(xp), Y(0) + 8, X(xp), yb + 30, FAINT, 0.8), line(X(xe), Y(0) + 8, X(xe), yb + 55, FAINT, 0.8)]
    o += dim(X(0), yb, X(DB), f"B to the apex  {d['DB']:.2f} mm" + ("  (assumed)" if "center_depth" in d["stand"] else ""), col("center_depth"))
    o += dim(X(xp), yb + 30, X(DB), f"limbus plane (the iris)  {d['DB'] - d['xl']:.2f} mm behind the apex", INK, above=False)
    o += dim(X(xe), yb + 56, X(DB), f"entrance pupil  e = {d['e']:.2f} mm (×{d['M']:.2f}):  pupil offset {d['delta']:+.2f} mm, " +
             ("behind" if d["delta"] >= 0 else "in front of") + " the limbus plane", PUPIL, above=False)
    if "lens_t" in d:
        o += [line(X(d["c1"]), Y(0) + 8, X(d["c1"]), yb + 80, FAINT, 0.8), line(X(d["c4"]), Y(0) + 8, X(d["c4"]), yb + 80, FAINT, 0.8)]
        lab = f"c4 − c1 = {d['c4'] - d['c1']:.2f} mm  (P4's mirror against P1's: the DPI signal's sensitivity)"
        o += dim(min(X(d["c1"]), X(d["c4"])), yb + 82, max(X(d["c1"]), X(d["c4"])), lab, OPTIC, above=False)
        o.append(text(X(DB - d["lens_depth"] - d["lens_t"] / 2), Y(-d["lens_eq"]) + 16, f"lens {d['lens_t']:.2f} mm thick" +
                      ("" if d["lens_closed"] else " (its radii do not close)"), 12, "#a16207" if d["lens_closed"] else "#b91c1c", "middle"))
    return o, X, Y


def panel_a(d, e, title):
    px = 440.0 / (2 * d["R"])
    W, H = 1000, 790
    o = [text(24, 32, "A   " + title, 17, INK, weight="600"),
         text(24, 52, "The right eye from above, a horizontal section looking along its optic axis (forward right, nose up), to scale.", 13, MUTED)]
    xa = 770
    yc = 320
    sec, X, Y = section(d, xa, yc, px)
    o += sec
    # Scale bar (a round number of mm)
    for mm in (0.5, 1, 2, 5, 10):
        if mm * px >= 80:
            break
    o += [line(40, 96, 40 + mm * px, 96, INK, 2.2), line(40, 90, 40, 102, INK, 2), line(40 + mm * px, 90, 40 + mm * px, 102, INK, 2),
          text(40 + mm * px + 10, 101, f"{mm:g} mm", 13)]
    # Labels
    R = d["R"]
    scl = R
    ty = Y(0) - 130
    cxp, cyp = X(0) + scl * px * math.cos(math.radians(150)), Y(0) - scl * px * math.sin(math.radians(150))
    o.append(line(168, ty + 22, cxp, cyp, MEAS, 0.9))
    for i, (ln, col) in enumerate((("sclera: the sphere about B", MEAS), ("through the limbus,", MEAS), (f"radius R = {scl:.2f} mm", MEAS),
                                    ("(the scale; what the renderer", MUTED), ("draws and what turns about B)", MUTED))):
        o.append(text(24, ty + 15 * i, ln, 12, col))
    rl = d["DB"] + 0.3 * d["s"]
    for sign, nm in ((1, "nasal corner"), (-1, "temporal corner")):
        ang = math.radians(55 * sign)
        o.append(text(X(rl * math.cos(ang)) + 44 * math.cos(ang) + 4, Y(rl * math.sin(ang)) - 44 * math.sin(ang) + (14 if sign < 0 else -2),
                      f"lid {nm} 55°", 11, MUTED))
    ck = "cornea_radius"
    o.append(text(X(d["DB"]) + 14, Y(0) - 6, "apex", 12, INK))
    ik, lim_col = "iris_radius", (STAND if "iris_radius" in d["stand"] else INK)
    o.append(text(X(d["xl"]) + 14, Y(d["W2"]) - 22, f"limbus  θ {d['theta']:.0f}° from B,", 12, lim_col))
    o.append(text(X(d["xl"]) + 14, Y(d["W2"]) - 8, f"φ {d['phi']:.0f}° from the cornea's center" + ("  (W assumed)" if ik in d["stand"] else ""), 12, lim_col))
    cor_col = STAND if ck in d["stand"] else INK
    o.append(text(X(d["xl"]) + 14, Y(-d["W2"]) + 20, f"W = {2 * d['W2']:.2f} mm,", 12, lim_col))
    o.append(text(X(d["xl"]) + 14, Y(-d["W2"]) + 34, f"cornea radius Rc = {d['Rc']:.2f} mm" + ("  (Rc assumed)" if ck in d["stand"] else ""), 12, cor_col))
    xp = d["xl"]
    o.append(text(X(xp) - 14, Y(d["pmax"] / 2) - 12, f"pupil {d['pmin']:.2f} to {d['pmax']:.2f} mm (real)" +
                  ("  (stand-in)" if "pupil_min" in d["stand"] or "pupil_max" in d["stand"] else ""), 12,
                  STAND if "pupil_min" in d["stand"] or "pupil_max" in d["stand"] else PUPIL, "end"))
    # Legend
    ly = H - 50
    o += [line(24, ly, 52, ly, MEAS, 3), text(60, ly + 4, "from the entry", 12, MUTED),
          line(160, ly, 188, ly, STAND, 3, "6 4"), text(196, ly + 4, "a stand-in (the human's, carried over)", 12, MUTED),
          line(430, ly, 458, ly, LID, 3), text(466, ly + 4, "lids: the renderer's, the human's scaled by R/12.33", 12, MUTED),
          line(24, ly + 20, 52, ly + 20, OPTIC, 1.6, "2 4"), text(60, ly + 24, "optic axis (cornea and lens)", 12, MUTED),
          line(200, ly + 20, 228, ly + 20, SIGHT, 1.8), text(236, ly + 24, "line of sight (α nasal of the optic axis)", 12, MUTED),
          line(520, ly + 20, 548, ly + 20, PUPIL, 1.4, "5 3"), text(556, ly + 24, "entrance pupil (the pupil as the camera sees it)", 12, MUTED)]
    return o, W, H


def panel_b(d, e, y0):
    """The head from above, nose up: the two eyes, their distance apart, each turned by alpha from looking straight ahead."""
    o = [text(24, y0, "B   The two eyes in the head, from above, to scale: the eyes' distance, and how lateral they look", 17, INK, weight="600"),
         text(24, y0 + 20, "Each eye's line of sight points straight ahead (parallel); its optic axis is turned outward by alpha.", 13, MUTED)]
    if d["ied"] is None:
        o.append(text(24, y0 + 60, "The eyes' distance is not sourced for this species (no stand-in is drawn).", 13, STAND))
        return o, y0 + 90
    R, DB, ied = d["R"], d["DB"], d["ied"]
    px = min(640.0 / (ied + 2 * DB), 130.0 / R)
    cx = 500.0
    reach = (DB + 0.9 * R) * px
    cy = y0 + 60 + reach
    ec = STAND if "eye_distance" in d["stand"] else INK
    o.append(line(cx, y0 + 46, cx, cy + R * px + 12, FAINT, 1, "4 4"))
    o.append(text(cx + 8, y0 + 58, "nose", 12, MUTED))
    sc = STAND if "alpha" in d["stand"] else SIGHT
    for sign in (-1, 1):  # +1: the right eye, on the right of the page, temporal outward
        bx, by = cx + sign * ied * px / 2, cy
        k = math.radians(d["ah"])
        ux, uy = sign * math.sin(k), -math.cos(k)            # the optic axis on the page: forward (up) turned outward by alpha
        ang = math.atan2(-uy, ux)
        nasal = ang + (math.pi / 2 if sign > 0 else -math.pi / 2)  # toward the midline
        nx, ny = math.cos(nasal), -math.sin(nasal)

        def Q(x, y):
            return bx + x * px * ux + y * px * nx, by + x * px * uy + y * px * ny

        o.append(f'<circle cx="{f(bx)}" cy="{f(by)}" r="{f(R * px)}" fill="#f9fafb" stroke="{MEAS}" stroke-width="1.4"/>')
        pts = []
        for i in range(61):
            t = math.radians(-d["phi"] + 2 * d["phi"] * i / 60)
            pts.append(Q(DB - d["Rc"] + d["Rc"] * math.cos(t), d["Rc"] * math.sin(t)))
        o.append(poly(pts, stand_color(d, "cornea_radius"), 3.0, stand_dash(d, "cornea_radius")))
        xp = d["xl"]
        a1, a2 = Q(xp, d["W2"] * 0.94), Q(xp, -d["W2"] * 0.94)
        o.append(line(a1[0], a1[1], a2[0], a2[1], "#78350f", 2.4))
        t1, t2 = Q(-R, 0), Q(DB + 0.9 * R, 0)
        o.append(line(t1[0], t1[1], t2[0], t2[1], OPTIC, 1.2, "2 4"))
        o.append(line(bx, by, bx, by - reach, sc, 1.6, "7 4" if "alpha" in d["stand"] else None))
        bc = STAND if "center_depth" in d["stand"] else MEAS
        o.append(line(bx - 5, by, bx + 5, by, bc, 2))
        o.append(line(bx, by - 5, bx, by + 5, bc, 2))
        if abs(d["ah"]) > 0.5:
            o.append(poly([(bx + 0.42 * R * px * math.sin(math.radians(d["ah"] * i / 30)) * sign,
                            by - 0.42 * R * px * math.cos(math.radians(d["ah"] * i / 30))) for i in range(31)], sc, 1.2))
        if sign < 0:
            o.append(text(bx - 8, by - reach + 12, "line of sight (straight ahead)", 12, MUTED, "end"))
        else:
            o.append(text(t2[0] + 6, t2[1] + 4, "optic axis", 12, OPTIC))
    yd = cy + R * px + 36
    o += dim(cx - ied * px / 2, yd, cx + ied * px / 2, f"eyes' distance  {ied:.1f} mm = {ied / R:.2f} R" +
             ("  (stand-in)" if "eye_distance" in d["stand"] else ""), ec, above=False)
    o.append(text(24, yd + 40, f"Alpha {d['ah']:.0f}° (horizontal, the optic axis temporal of the line of sight)" +
                  (f", {d['av']:.0f}° vertical (not in this section)" if abs(d["av"]) > 0.5 else "") +
                  ("  (a stand-in)" if "alpha" in d["stand"] else ""), 12, STAND if "alpha" in d["stand"] else MUTED))
    return o, yd + 60


def figure(name, e, title):
    d = derive(e)
    oa, W, H = panel_a(d, e, title)
    ob, yb = panel_b(d, e, H + 10)
    H2 = int(yb + 20)
    svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H2}" viewBox="0 0 {W} {H2}" font-family="Helvetica, Arial, sans-serif">',
           f'<rect width="{W}" height="{H2}" fill="white"/>']
    svg += oa + ob
    svg.append("</svg>")
    return "\n".join(svg), d


# ---- the human (the core's file); the species' are in populations/species.json ----

def human_entry():
    """The core's own human entry (populations/eye-models.json); its pupil range is the textbook's, no source read yet (docs/eye-population.md)."""
    for ent in json.load(open(HERE.parent.parent / "populations" / "eye-models.json"))["populations"]:
        if ent["name"] == "human":
            return {**ent, "stand_ins": ["pupil_min", "pupil_max"]}
    raise SystemExit("populations/eye-models.json has no human")


TITLES = {
    "human": "Human: the core's population",
    "rhesus-macaque": "Rhesus macaque",
    "common-marmoset": "Common marmoset",
    "domestic-cat": "Domestic cat",
    "mouse": "Mouse (C57BL/6J)",
    "ferret": "Ferret (mostly stand-ins, in orange)",
    "rat": "Rat (mostly stand-ins, in orange)",
}


def entries():
    E = {"human": human_entry()}
    for ent in json.load(open(HERE.parent.parent / "populations" / "species.json"))["populations"]:
        E[ent["name"]] = ent
    return E


def comparison(E, rows):
    """All the eyes at one scale (the same millimetres per pixel): the sections side by side, B marked."""
    px, W, gap = 14.0, 1000, 36
    o = [text(24, 32, "All the eye models at one scale (the right eye from above, forward to the right, B marked)", 17, INK, weight="600"),
         text(24, 52, "The sclera (the sphere about B through the limbus), the cornea out to the limbus, the lens, the iris plane and the largest pupil. Stand-ins are orange.", 13, MUTED)]
    y = 70
    for r, names in enumerate(rows):
        ds = [derive(E[n]) for n in names]
        rowh = max(2 * d["R"] for d in ds) * px
        yc = y + rowh / 2 + 6
        x = 30
        for n, d in zip(names, ds):
            xa = x + (d["DB"] + d["R"]) * px
            sec, X, Y = section(d, xa, yc, px, annotate=False, simple=True)
            o += sec
            cxm = X(0)
            ty = y + rowh + 30
            o.append(text(cxm, ty, TITLES[n].split(" (")[0].split(":")[0], 13, INK, "middle", "600"))
            o.append(text(cxm, ty + 16, f"R {d['R']:.1f} mm", 11, MUTED, "middle"))
            o.append(text(cxm, ty + 30, f"iris arc {2 * d['theta']:.0f}°", 11, MUTED, "middle"))
            x = xa + gap
        y += rowh + 80
    o += [line(40, y, 40 + 5 * px, y, INK, 2.2), line(40, y - 6, 40, y + 6, INK, 2), line(40 + 5 * px, y - 6, 40 + 5 * px, y + 6, INK, 2),
          text(40 + 5 * px + 10, y + 5, "5 mm", 13)]
    ly = y + 34
    o += [line(24, ly, 52, ly, MEAS, 3), text(60, ly + 4, "from the entry", 12, MUTED), line(160, ly, 188, ly, STAND, 3, "6 4"),
          text(196, ly + 4, "a stand-in (the human's, carried over)", 12, MUTED)]
    H = int(ly + 24)
    return "\n".join([f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" font-family="Helvetica, Arial, sans-serif">',
                      f'<rect width="{W}" height="{H}" fill="white"/>'] + o + ["</svg>"])


def main():
    OUT.mkdir(parents=True, exist_ok=True)
    E = entries()
    names = sys.argv[1:] or list(E.keys()) + ["comparison"]
    rows = [["human", "rhesus-macaque", "domestic-cat"], ["common-marmoset", "rat", "ferret", "mouse"]]
    for name in names:
        if name == "comparison":
            (OUT / "comparison.svg").write_text(comparison(E, rows))
            print("comparison")
            continue
        svg, d = figure(name, E[name], TITLES[name])
        (OUT / f"{name}.svg").write_text(svg)
        print(name, "R %.2f Rc %.2f DB %.2f e %.2f delta %+.2f W/2 %.2f theta %.1f phi %.1f" %
              (d["R"], d["Rc"], d["DB"], d["e"], d["delta"], d["W2"], d["theta"], d["phi"]))


if __name__ == "__main__":
    main()
