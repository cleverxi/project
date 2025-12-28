import argparse
import csv
import math
import os
from dataclasses import dataclass
from typing import Dict, List, Optional, Sequence, Tuple


@dataclass
class Series:
    name: str
    x: List[float]
    y: List[float]
    color: str


def _parse_float(s: str) -> Optional[float]:
    s = (s or "").strip()
    if not s:
        return None
    try:
        return float(s)
    except ValueError:
        return None


def _read_csv_rows(path: str) -> Sequence[Dict[str, str]]:
    with open(path, "r", newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        return list(reader)


def _downsample_indices(n: int, max_points: int) -> List[int]:
    if max_points <= 0 or n <= max_points:
        return list(range(n))
    step = n / float(max_points)
    idx = []
    i = 0.0
    while int(i) < n and len(idx) < max_points:
        idx.append(int(i))
        i += step
    if idx and idx[-1] != n - 1:
        idx.append(n - 1)
    return idx


def _finite(v: Optional[float]) -> bool:
    return v is not None and math.isfinite(v)


def _minmax(values: Sequence[float]) -> Tuple[float, float]:
    if not values:
        return 0.0, 1.0
    mn = min(values)
    mx = max(values)
    if mn == mx:
        return mn - 1.0, mx + 1.0
    return mn, mx


def _svg_escape(s: str) -> str:
    return (
        s.replace("&", "&amp;")
        .replace("<", "&lt;")
        .replace(">", "&gt;")
        .replace('"', "&quot;")
        .replace("'", "&#39;")
    )


def _svg_polyline(xs: Sequence[float], ys: Sequence[float], color: str) -> str:
    pts = " ".join(f"{x:.2f},{y:.2f}" for x, y in zip(xs, ys))
    return f'<polyline fill="none" stroke="{color}" stroke-width="1.6" points="{pts}"></polyline>'


def render_line_chart(
    series_list: Sequence[Series],
    title: str,
    width: int = 980,
    height: int = 260,
    y_label: str = "",
) -> str:
    pad_l = 48
    pad_r = 10
    pad_t = 26
    pad_b = 28

    all_x = []
    all_y = []
    for s in series_list:
        all_x.extend(s.x)
        all_y.extend(s.y)
    x0, x1 = _minmax(all_x)
    y0, y1 = _minmax(all_y)

    def sx(x: float) -> float:
        if x1 == x0:
            return pad_l
        return pad_l + (x - x0) * (width - pad_l - pad_r) / (x1 - x0)

    def sy(y: float) -> float:
        if y1 == y0:
            return pad_t
        return pad_t + (y1 - y) * (height - pad_t - pad_b) / (y1 - y0)

    grid = []
    for i in range(6):
        gy = pad_t + i * (height - pad_t - pad_b) / 5.0
        grid.append(f'<line x1="{pad_l}" y1="{gy:.2f}" x2="{width - pad_r}" y2="{gy:.2f}" stroke="#e8e8e8" />')

    x_axis = f'<line x1="{pad_l}" y1="{height - pad_b}" x2="{width - pad_r}" y2="{height - pad_b}" stroke="#444" />'
    y_axis = f'<line x1="{pad_l}" y1="{pad_t}" x2="{pad_l}" y2="{height - pad_b}" stroke="#444" />'

    y_ticks = []
    for i in range(6):
        v = y0 + (5 - i) * (y1 - y0) / 5.0
        gy = pad_t + i * (height - pad_t - pad_b) / 5.0
        y_ticks.append(f'<text x="{pad_l - 8}" y="{gy + 4:.2f}" text-anchor="end" font-size="11" fill="#444">{v:.4g}</text>')

    title_svg = f'<text x="{pad_l}" y="18" font-size="14" font-weight="600" fill="#222">{_svg_escape(title)}</text>'
    if y_label:
        title_svg += f'<text x="8" y="{pad_t + 12}" font-size="11" fill="#555">{_svg_escape(y_label)}</text>'

    lines = []
    legend = []
    lx = width - pad_r - 10
    ly = 16
    for i, s in enumerate(series_list):
        xs = [sx(v) for v in s.x]
        ys = [sy(v) for v in s.y]
        lines.append(_svg_polyline(xs, ys, s.color))
        legend.append(
            f'<g transform="translate({lx - 220},{ly + i * 16})">'
            f'<rect x="0" y="-9" width="10" height="10" fill="{s.color}"></rect>'
            f'<text x="14" y="0" font-size="11" fill="#222">{_svg_escape(s.name)}</text>'
            f"</g>"
        )

    return (
        f'<svg viewBox="0 0 {width} {height}" width="{width}" height="{height}" style="background:#fff;border:1px solid #eee;border-radius:10px">'
        + title_svg
        + "".join(grid)
        + y_axis
        + x_axis
        + "".join(y_ticks)
        + "".join(lines)
        + "".join(legend)
        + "</svg>"
    )


def _build_snap_series(rows: Sequence[Dict[str, str]], max_points: int) -> List[Series]:
    idx = _downsample_indices(len(rows), max_points)

    ts = []
    mid = []
    spread = []
    imb = []
    micro = []

    for i in idx:
        r = rows[i]
        t = _parse_float(r.get("ts", ""))
        if t is None:
            continue

        ts.append(t)

        mid_v = _parse_float(r.get("mid", ""))
        spr_v = _parse_float(r.get("spread", ""))
        imb_v = _parse_float(r.get("imbalance_l1", ""))
        micro_v = _parse_float(r.get("microprice", ""))

        mid.append(mid_v if _finite(mid_v) else float("nan"))
        spread.append(spr_v if _finite(spr_v) else float("nan"))
        imb.append(imb_v if _finite(imb_v) else float("nan"))
        micro.append(micro_v if _finite(micro_v) else float("nan"))

    def clean_xy(x: List[float], y: List[float]) -> Tuple[List[float], List[float]]:
        cx = []
        cy = []
        for xi, yi in zip(x, y):
            if math.isfinite(yi):
                cx.append(xi)
                cy.append(yi)
        return cx, cy

    out = []
    x1, y1 = clean_xy(ts, mid)
    x2, y2 = clean_xy(ts, micro)
    x3, y3 = clean_xy(ts, spread)
    x4, y4 = clean_xy(ts, imb)

    if x1:
        out.append(Series("mid", x1, y1, "#2563eb"))
    if x2:
        out.append(Series("microprice", x2, y2, "#16a34a"))

    charts = [
        Series("spread", x3, y3, "#f97316"),
        Series("imbalance_l1", x4, y4, "#7c3aed"),
    ]
    return out + charts


def _build_trade_series(rows: Sequence[Dict[str, str]], max_points: int) -> List[Series]:
    idx = _downsample_indices(len(rows), max_points)
    ts = []
    px = []
    qty = []
    for i in idx:
        r = rows[i]
        t = _parse_float(r.get("ts", ""))
        p = _parse_float(r.get("price", ""))
        q = _parse_float(r.get("qty", ""))
        if t is None or p is None or q is None:
            continue
        ts.append(t)
        px.append(p)
        qty.append(q)

    return [
        Series("trade_price", ts, px, "#111827"),
        Series("trade_qty", ts, qty, "#06b6d4"),
    ]


def _kv_table(items: Sequence[Tuple[str, str]]) -> str:
    rows = []
    for k, v in items:
        rows.append(
            "<tr>"
            f'<td style="padding:6px 10px;border-bottom:1px solid #eee;color:#111827;font-weight:600">{_svg_escape(k)}</td>'
            f'<td style="padding:6px 10px;border-bottom:1px solid #eee;color:#111827">{_svg_escape(v)}</td>'
            "</tr>"
        )
    return (
        '<table style="border-collapse:collapse;width:980px;background:#fff;border:1px solid #eee;border-radius:10px;overflow:hidden">'
        + "".join(rows)
        + "</table>"
    )


def build_report_html(
    snapshots_csv: str,
    trades_csv: Optional[str],
    out_html: str,
    max_points: int,
) -> None:
    snap_rows = _read_csv_rows(snapshots_csv)
    trade_rows = _read_csv_rows(trades_csv) if trades_csv else []

    snap_series = _build_snap_series(snap_rows, max_points=max_points)
    trade_series = _build_trade_series(trade_rows, max_points=max_points) if trade_rows else []

    panels = []
    if snap_series:
        mid = [s for s in snap_series if s.name in ("mid", "microprice")]
        other = [s for s in snap_series if s.name not in ("mid", "microprice")]
        if mid:
            panels.append(render_line_chart(mid, "Snapshots: mid vs microprice", y_label="price"))
        if other:
            panels.append(render_line_chart([other[0]], "Snapshots: spread", y_label="price"))
            if len(other) > 1:
                panels.append(render_line_chart([other[1]], "Snapshots: L1 imbalance", y_label="[-1,1]"))

    if trade_series:
        panels.append(render_line_chart([trade_series[0]], "Trades: price over time", y_label="price"))
        panels.append(render_line_chart([trade_series[1]], "Trades: quantity over time", y_label="qty"))

    kv = [
        ("snapshots_file", os.path.basename(snapshots_csv)),
        ("snapshots_rows", str(len(snap_rows))),
        ("trades_file", os.path.basename(trades_csv) if trades_csv else ""),
        ("trades_rows", str(len(trade_rows)) if trades_csv else ""),
        ("max_points_per_chart", str(max_points)),
    ]

    html = (
        "<!doctype html>"
        '<html lang="zh-CN">'
        "<head>"
        '<meta charset="utf-8">'
        '<meta name="viewport" content="width=device-width, initial-scale=1">'
        "<title>OrderBook Lab Report</title>"
        "</head>"
        '<body style="margin:0;padding:22px;background:#fafafa;font-family:ui-sans-serif,system-ui,-apple-system,Segoe UI,Roboto,Arial">'
        '<div style="max-width:1024px;margin:0 auto">'
        '<h1 style="margin:0 0 10px 0;font-size:20px;color:#111827">OrderBook Lab 可视化报告</h1>'
        '<div style="margin:0 0 14px 0;color:#374151">由 snapshots.csv / trades.csv 生成的静态 HTML 报告（无第三方依赖）。</div>'
        + _kv_table(kv)
        + '<div style="height:14px"></div>'
        + '<div style="display:flex;flex-direction:column;gap:14px">'
        + "".join(panels)
        + "</div>"
        + '<div style="height:16px"></div>'
        '<div style="color:#6b7280;font-size:12px">署名：季熙隆</div>'
        "</div>"
        "</body></html>"
    )

    with open(out_html, "w", encoding="utf-8") as f:
        f.write(html)


def main() -> int:
    p = argparse.ArgumentParser(prog="viz.py")
    p.add_argument("--snapshots", required=True, help="snapshots.csv path")
    p.add_argument("--trades", default="", help="trades.csv path (optional)")
    p.add_argument("--out", required=True, help="output html path")
    p.add_argument("--max-points", type=int, default=5000, help="max points per chart")
    args = p.parse_args()

    trades = args.trades.strip() or None
    build_report_html(args.snapshots, trades, args.out, max_points=args.max_points)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

