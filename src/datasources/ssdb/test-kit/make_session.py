#!/usr/bin/env python3
"""make_session.py HOST:PORT [--frames N] [--update timer|file] [-o FILE]

Writes a Kst session for the manual remote test (spec §12.5) against a database fed by
ssdb-synth (field names slow_NNNN, med_NNNN, fast_NNNN, img_NNNN):
- plot 1: four 5 Hz fields (slow_0000 … slow_0003), raw;
- plot 2: one 500 Hz and one 1 kHz field at their full rate (100 and 200 samples per frame);
- plot 3: slow_0004 and med_0001 as ten-frame boxcar means (decimated virtual fields, §5.4);
- a label with STATUS, CONNECTED and the link scalars QUEUE_DELAY, LINK_RATE, THROUGHPUT and
  RTT (§5.7), so the link's behaviour is visible during the run.
Every vector counts N frames from the end (default 1500, 5 min at 5 Hz). Standard library only.
"""

import argparse
from xml.sax.saxutils import quoteattr as q

PLOT_W, PLOT_H = 1200, 260

AXIS = ('<plotaxis id="{id}" visible="true" log="false" reversed="false" autobaseoffset="true" '
        'baseoffset="false" interpret="false" interpretation="1" display="4" majortickmode="5" '
        'minortickcount="5" autominortickcount="true" drawmajorticks="true" drawminorticks="true" '
        'drawmajorgridlines="true" drawminorgridlines="false" drawmajorgridlinecolor="#a0a0a4" '
        'drawminorgridlinecolor="#a0a0a4" drawmajorgridlinestyle="2" drawminorgridlinestyle="2" '
        'drawmajorgridlinewidth="1" drawminorgridlinewidth="1" significantdigits="9" rotation="0" '
        'zoommode="{zoom}" timezonename="GMT" timezoneoffset="0"><plotmarkers xaxis="{isx}" '
        'linecolor="#000000" linestyle="1" linewidth="1" curvemode="0"/></plotaxis>')

FONT = "Arial,11,-1,0,50,0,0,0,0,0"
COLORS = ["#0000ff", "#008000", "#ff0000", "#000000", "#a020f0", "#ff8c00"]


def geometry(x, y, w, h, vw, vh):
    return (f'<position x="{x}" y="{y}" z="500"/><rect x="0" y="0" width="{w}" height="{h}"/>'
            f'<relativesize width="{w / vw}" height="{h / vh}" centerx="{(x + w / 2) / vw}" '
            f'centery="{(y + h / 2) / vh}" posx="{x / vw}" posy="{y / vh}" fixaspect="false" '
            f'lockpostodata="false"/>'
            '<transform m11="1" m12="0" m13="0" m21="0" m22="1" m23="0" m31="0" m32="0" m33="1"/>'
            '<pen style="1" width="1" miterlimit="2" cap="16" joinStyle="64">'
            '<brush color="#000000" style="1"/></pen><brush color="#ffffff" style="1"/>')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("endpoint", help="HOST:PORT of the database (or of the ssh -L forward)")
    ap.add_argument("--frames", type=int, default=1500)
    ap.add_argument("--update", choices=("timer", "file"), default="file")
    ap.add_argument("--frame-rate-mhz", type=int, default=5000)
    ap.add_argument("-o", "--output", default="remote_test.kst")
    a = ap.parse_args()
    url = f"ssdb://{a.endpoint}"
    ut = {"timer": 0, "file": 1}[a.update]

    plots = [
        ("5 Hz raw", [("slow_0000", 0), ("slow_0001", 0), ("slow_0002", 0), ("slow_0003", 0)]),
        ("500 Hz and 1 kHz, full rate", [("med_0000", 0), ("fast_0000", 0)]),
        ("ten-frame means", [("slow_0004", 10), ("med_0001", 10)]),
    ]
    scalars = ["QUEUE_DELAY", "LINK_RATE", "THROUGHPUT", "RTT", "CONNECTED"]

    V = []
    # high numbers: the source and each vector create scalars and strings of their own
    xn = 1001
    sname = {}
    for s in scalars:
        V.append(f'<datascalar file={q(url)} field="{s}" initialXNum="{xn}"/>')
        sname[s] = f"{esc(s)} (X{xn})"
        xn += 1
    V.append(f'<datastring file={q(url)} field="STATUS" initialTNum="101"/>')
    xn = 2001
    vnum = 1
    vname = {}

    def vec(field, skip):
        nonlocal vnum, xn
        key = (field, skip)
        if key in vname:
            return vname[key]
        ave = "true" if skip > 0 else "false"
        V.append(f'<datavector file={q(url)} field={q(field)} start="0" count="{a.frames}" '
                 f'countFromEnd="true" readToEnd="false" skip="{skip if skip > 0 else -1}" '
                 f'doAve="{ave}" startUnits="frames" rangeUnits="frames" initialVNum="{vnum}" '
                 f'initialXNum="{xn}"/>')
        vname[key] = f"{esc(field)} (V{vnum})"
        vnum += 1
        xn += 20  # each vector names its statistics scalars
        return vname[key]

    C = []
    cnum = 1
    plot_curves = []
    for title, fs in plots:
        tags = []
        for k, (field, skip) in enumerate(fs):
            x = vec("INDEX", skip)
            y = vec(field, skip)
            C.append(f'<curve xvector={q(x)} yvector={q(y)} color="{COLORS[k % len(COLORS)]}" '
                     'headcolor="#000000" barfillcolor="#000000" haslines="true" linewidth="1" '
                     'linestyle="0" haspoints="false" pointtype="0" pointdensity="0" hasbars="false" '
                     f'ignoreautoscale="false" hashead="false" headtype="0" initialCNum="{cnum}"/>')
            yfield = y.split(" (")[0]
            tags.append(f"{yfield} vs INDEX (C{cnum})")
            cnum += 1
        plot_curves.append((title, tags))

    vw, vh = PLOT_W + 20, 40 + 3 * (PLOT_H + 10) + 140
    G = [f'<view name="SSDB remote test" width="{vw}" height="{vh}" color="#ffffff" style="1">']
    label = ("STATUS: [STATUS (T101)]&#10;"
             f"connected: [{sname['CONNECTED']}]{{%.0f}}   "
             f"RTT: [={sname_ms(sname['RTT'])}]{{%.0f}} ms   "
             f"queue delay: [={sname_ms(sname['QUEUE_DELAY'])}]{{%.0f}} ms&#10;"
             f"link rate: [=[{sname['LINK_RATE']}]/1e6]{{%.2f}} Mbit/s   "
             f"throughput: [=[{sname['THROUGHPUT']}]/1e6]{{%.2f}} Mbit/s")
    G.append(f'<label text="{label}" scale="12" color="#000000" font={q(FONT)} fixleft="true" name="Link">'
             + geometry(10, 10, PLOT_W, 120, vw, vh)
             + "</label>")
    for k, (title, tags) in enumerate(plot_curves):
        y = 140 + k * (PLOT_H + 10)
        G.append(plot_xml(k + 1, title, tags, 10, y, PLOT_W, PLOT_H, vw, vh))
    G.append("</view>")

    src = (f'<source reader="SSDB" updateType="{ut}" file={q(url)} '
           f'frameRateMilliHz="{a.frame_rate_mhz}" cacheBudgetMb="256"/>')
    out = ['<?xml version="1.0" encoding="UTF-8"?>', '<kst version="2.0">',
           "    <data>", "        " + src, "    </data>", "    <variables>"]
    out += ["        " + v for v in V]
    out += ["    </variables>", "    <objects/>", "    <relations>"]
    out += ["        " + c for c in C]
    out += ["    </relations>", "    <graphics>"]
    out += ["        " + g for g in G]
    out += ["    </graphics>", "</kst>"]
    with open(a.output, "w") as f:
        f.write("\n".join(out) + "\n")
    print(f"wrote {a.output} ({vnum - 1} vectors, {cnum - 1} curves) for {url}")


# A plot as Kst saves it (from tests/data/sessions/matlab.kst); hand-written variants of it fail to load
PLOT = """<plot tiedxzoom="false" tiedyzoom="false" leftlabelvisible="true" bottomlabelvisible="true" rightlabelvisible="true" toplabelvisible="true" globalfont="Arial,11,-1,0,50,0,0,0,0,0" globalfontscale="11" globalfontcolor="#000000" showlegend="true" hidebottomaxislabel="false" hidetopaxislabel="false" hideleftaxislabel="false" hiderightaxislabel="false" initialPlotNum="{num}" name="Plot">
    <position x="{x}" y="{y}" z="500"/>
    <rect x="0" y="0" width="{w}" height="{h}"/>
    <relativesize width="{rw}" height="{rh}" centerx="{cx}" centery="{cy}" posx="{px}" posy="{py}" fixaspect="false" lockpostodata="false"/>
    <transform m11="1" m12="0" m13="0" m21="0" m22="1" m23="0" m31="0" m32="0" m33="1"/>
    <pen style="1" width="2" miterlimit="2" cap="16" joinStyle="64">
        <brush color="#000000" style="1"/>
    </pen>
    <brush color="#ffffff" style="1"/>
    <legend auto="true" title="" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="7.8" color="#000000" verticaldisplay="false" name="Legend">
        <position x="{lx}" y="{ly}" z="500"/>
        <rect x="0" y="0" width="260" height="17"/>
        <relativesize width="{lrw}" height="{lrh}" centerx="{lcx}" centery="{lcy}" posx="{lpx}" posy="{lpy}" fixaspect="false" lockpostodata="false"/>
        <transform m11="1" m12="0" m13="0" m21="0" m22="1" m23="0" m31="0" m32="0" m33="1"/>
        <pen style="1" width="2" miterlimit="2" cap="16" joinStyle="64">
            <brush color="#000000" style="1"/>
        </pen>
        <brush color="#ffffff" style="1"/>
    </legend>
    <cartesianrender name="Cartesian Plot" type="1">
{relations}
    </cartesianrender>
    {xaxis}
    {yaxis}
    <plotlabel id="leftlabel" visible="true" overridetext="" autolabel="true" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="11" fontcolor="#000000" fontuseglobal="true"/>
    <plotlabel id="rightlabel" visible="true" overridetext="" autolabel="true" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="11" fontcolor="#000000" fontuseglobal="true"/>
    <plotlabel id="toplabel" visible="true" overridetext={title} autolabel="false" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="11" fontcolor="#000000" fontuseglobal="true"/>
    <plotlabel id="bottomlabel" visible="true" overridetext="" autolabel="true" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="11" fontcolor="#000000" fontuseglobal="true"/>
    <plotlabel id="numberlabel" visible="true" overridetext="" autolabel="true" font="Arial,11,-1,0,50,0,0,0,0,0" fontscale="11" fontcolor="#000000" fontuseglobal="true"/>
    <projectionrect x="0" y="0" width="10" height="10"/>
</plot>"""


def plot_xml(num, title, tags, x, y, w, h, vw, vh):
    lx, ly = x + 60, y + 30
    return PLOT.format(
        num=num, x=x, y=y, w=w, h=h, rw=w / vw, rh=h / vh, cx=(x + w / 2) / vw, cy=(y + h / 2) / vh,
        px=x / vw, py=y / vh, lx=lx, ly=ly, lrw=260 / vw, lrh=17 / vh, lcx=(lx + 130) / vw,
        lcy=(ly + 8.5) / vh, lpx=lx / vw, lpy=ly / vh,
        relations="\n".join(f"        <relation tag={q(t)}/>" for t in tags),
        xaxis=AXIS.format(id="xaxis", zoom=0, isx="true"), yaxis=AXIS.format(id="yaxis", zoom=1, isx="false"),
        title=q(title))


def esc(name):
    """Kst's descriptive names escape underscores (as in saved sessions)."""
    return name.replace("_", "\\_")


def sname_ms(name):
    return f"[{name}]*1000"


if __name__ == "__main__":
    main()
