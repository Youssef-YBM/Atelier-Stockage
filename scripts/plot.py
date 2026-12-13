#!/usr/bin/env python3
# =============================================================================
#  plot.py — Graphiques et tableaux à partir des CSV BRUTS du benchmark
# =============================================================================
#  Usage :
#     python scripts/plot.py                      # dernière campagne (results/latest.txt)
#     python scripts/plot.py results/bench_XXXX   # une campagne précise
#  Sortie : <campagne>/plots/*.png  et  <campagne>/tables.md
#
#  Séparation mesure / analyse : ce script ne mesure rien. Il lit uniquement
#  summary.csv, raw.csv, memory.csv et timings.csv produits par storage_bench.
#  Il suffit de le relancer pour regénérer tous les graphiques.
#  Dépendance : matplotlib seulement (lecture des CSV avec le module csv standard).
# =============================================================================
import csv
import math
import sys
from collections import defaultdict
from pathlib import Path

import matplotlib

matplotlib.use("Agg")   # rendu fichier, sans fenêtre
import matplotlib.pyplot as plt
from matplotlib.ticker import FuncFormatter, LogLocator, NullFormatter

# ---------------------------------------------------------------- style ------
# Palette catégorielle validée (ordre fixe ; la couleur suit la stratégie,
# jamais son rang). La forme du marqueur double l'encodage (daltonisme, impression N&B).
STRATS  = ["tree", "hash", "hybrid"]
COLORS  = {"tree": "#257de0", "hash": "#f47230", "hybrid": "#00b894"}
MARKERS = {"tree": "o", "hash": "s", "hybrid": "^"}
LABELS  = {"tree": "Tree (map)", "hash": "Hash (unordered_map)", "hybrid": "Hybrid (2 index)"}
TEXT, TEXT2, GRID = "#1f1f1f", "#6b6b6b", "#e6e6e6"
THEORY = "#9c9c9c"

plt.rcParams.update({
    "figure.dpi": 110, "savefig.dpi": 160, "font.size": 10,
    "axes.edgecolor": GRID, "axes.labelcolor": TEXT2, "axes.titlecolor": TEXT,
    "axes.titlesize": 11, "axes.titleweight": "bold",
    "xtick.color": TEXT2, "ytick.color": TEXT2,
    "axes.grid": True, "grid.color": GRID, "grid.linewidth": 0.8,
    "axes.spines.top": False, "axes.spines.right": False,
    "legend.frameon": False, "legend.labelcolor": TEXT,
    "lines.linewidth": 2, "lines.markersize": 6,
    "axes.axisbelow": True,   # grille derrière les barres
})


def fmt_n(x, _pos=None):
    """1000 -> 1k, 1000000 -> 1M"""
    if x >= 1e6: return f"{x / 1e6:g}M"
    if x >= 1e3: return f"{x / 1e3:g}k"
    return f"{x:g}"


def log_y(ax):
    """Axe Y logarithmique lisible : graduations 1-2-5 en ns / µs / ms."""
    ax.set_yscale("log")
    ax.yaxis.set_major_locator(LogLocator(base=10, subs=(1.0, 2.0, 5.0)))
    ax.yaxis.set_major_formatter(FuncFormatter(fmt_ns))
    ax.yaxis.set_minor_formatter(NullFormatter())


def headroom(ax, factor=1.18):
    """Espace au-dessus des barres pour les étiquettes de valeur."""
    lo, hi = ax.get_ylim()
    if ax.get_yscale() == "log":
        ax.set_ylim(lo, hi * factor * 1.5)
    else:
        ax.set_ylim(lo, hi * factor)


def fmt_val(x):
    """Étiquette de valeur : une décimale sous 10, entier au-delà."""
    return f"{x:.1f}" if x < 10 else f"{x:.0f}"


def fmt_ns(x, _pos=None):
    if x >= 1e6: return f"{x / 1e6:g} ms"
    if x >= 1e3: return f"{x / 1e3:g} µs"
    return f"{x:g} ns"


# --------------------------------------------------------------- lecture -----
def read_csv(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def load(run_dir):
    summary = defaultdict(dict)   # (exp, variant) -> strat -> sorted [(n, row)]
    for r in read_csv(run_dir / "summary.csv"):
        key = (r["experiment"], r["variant"])
        summary[key].setdefault(r["strategy"], []).append((int(r["n"]), {k: float(r[k]) for k in
                                ("median_ns_per_op", "q1", "q3", "min", "max", "mean", "stddev", "cv_percent")}))
    for key in summary:
        for s in summary[key]:
            summary[key][s].sort()
    raw = read_csv(run_dir / "raw.csv")
    memory = read_csv(run_dir / "memory.csv") if (run_dir / "memory.csv").exists() else []
    timings = read_csv(run_dir / "timings.csv") if (run_dir / "timings.csv").exists() else []
    return summary, raw, memory, timings


def series(summary, exp, variant, strat):
    return summary.get((exp, variant), {}).get(strat, [])


def median_at(summary, exp, variant, strat, n):
    for nn, row in series(summary, exp, variant, strat):
        if nn == n:
            return row["median_ns_per_op"]
    return None


# ------------------------------------------------------------- briques ------
def line_panel(ax, summary, exp, variant, title, strats=STRATS, ylabel="ns / opération",
               logy=False, style="-", label_suffix=""):
    """Médiane (ligne) + bande Q1–Q3 (dispersion) en fonction de N."""
    for s in strats:
        pts = series(summary, exp, variant, s)
        if not pts:
            continue
        xs = [n for n, _ in pts]
        med = [r["median_ns_per_op"] for _, r in pts]
        ax.fill_between(xs, [r["q1"] for _, r in pts], [r["q3"] for _, r in pts],
                        color=COLORS[s], alpha=0.15, linewidth=0)
        ax.plot(xs, med, style, color=COLORS[s], marker=MARKERS[s], label=LABELS[s] + label_suffix)
    ax.set_xscale("log")
    if logy:
        log_y(ax)
    ax.xaxis.set_major_formatter(FuncFormatter(fmt_n))
    ax.set_xlabel("N (nombre d'enregistrements)")
    ax.set_ylabel(ylabel)
    ax.set_title(title, loc="left")


def grouped_bars(ax, groups, values_by_strat, title, ylabel, logy=False, annotate=None):
    """Barres groupées : un groupe par catégorie, une barre par stratégie."""
    width = 0.8 / len(STRATS)
    for i, s in enumerate(STRATS):
        xs = [g + (i - 1) * width for g in range(len(groups))]
        vals = values_by_strat.get(s, [None] * len(groups))
        ys = [v if v is not None else 0 for v in vals]
        bars = ax.bar(xs, ys, width, color=COLORS[s], label=LABELS[s],
                      edgecolor="white", linewidth=2)   # 2 px d'espace entre barres
        if annotate:
            for b, v in zip(bars, vals):
                if v is not None:
                    ax.annotate(annotate(v), (b.get_x() + b.get_width() / 2, b.get_height()),
                                ha="center", va="bottom", fontsize=7.5, color=TEXT,
                                xytext=(0, 2), textcoords="offset points")
    ax.set_xticks(range(len(groups)))
    ax.set_xticklabels(groups)
    ax.grid(axis="x", visible=False)
    if logy:
        log_y(ax)
    if annotate:
        headroom(ax)
    ax.set_ylabel(ylabel)
    ax.set_title(title, loc="left")


def save(fig, out, name, note=None):
    if note:
        fig.text(0.01, 0.005, note, fontsize=7.5, color=TEXT2, ha="left", va="bottom")
    fig.tight_layout(rect=(0, 0.03 if note else 0, 1, 1))
    fig.savefig(out / name, bbox_inches="tight")
    plt.close(fig)
    print("  ", name)


# ================================================================ figures ====
def fig_insert(summary, out, note):
    fig, axes = plt.subplots(1, 3, figsize=(14, 4.2), sharey=True)
    for ax, (v, t) in zip(axes, [("random", "Clés aléatoires"), ("ascending", "Clés croissantes"),
                                 ("descending", "Clés décroissantes")]):
        line_panel(ax, summary, "B01_insert", v, f"B01 insertion — {t}", logy=True)
    # Variante avec reserve() (Hash, Hybrid) en pointillés sur le panneau aléatoire.
    line_panel(axes[0], summary, "B01_insert", "random_reserve", "B01 insertion — Clés aléatoires",
               strats=["hash", "hybrid"], logy=True, style="--", label_suffix=" + reserve()")
    axes[0].legend(fontsize=8)
    save(fig, out, "01_insert.png", note)


def fig_lookup(summary, out, note, ns):
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2), sharey=True)
    for ax, v, t in [(axes[0], "hit", "succès (clé présente)"), (axes[1], "miss", "échec (clé absente)")]:
        vals = {s: [median_at(summary, "B02_lookup", v, s, n) for n in ns] for s in STRATS}
        grouped_bars(ax, [fmt_n(n) for n in ns], vals, f"B02 recherche exacte — {t}",
                     "ns / recherche (médiane)", logy=True, annotate=fmt_val)
    axes[0].legend(fontsize=8)
    for ax in axes: ax.set_xlabel("N")
    save(fig, out, "02_lookup.png", note)


def fig_erase(summary, out, note):
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2), sharey=True)
    line_panel(axes[0], summary, "B03_erase", "random", "B03 suppression — ordre aléatoire", logy=True)
    line_panel(axes[1], summary, "B03_erase", "sequential", "B03 suppression — ordre séquentiel", logy=True)
    axes[0].legend(fontsize=8)
    save(fig, out, "03_erase.png", note)


def fig_traversal(summary, out, note):
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2), sharey=True)
    line_panel(axes[0], summary, "B04_traversal", "ordered", "B04 parcours ordonné (forEachOrdered)",
               ylabel="ns / élément", logy=True)
    line_panel(axes[1], summary, "B04_traversal", "unordered", "B04 parcours non ordonné (forEach)",
               ylabel="ns / élément", logy=True)
    axes[0].legend(fontsize=8)
    save(fig, out, "04_traversal.png", note)


def fig_range(summary, out, note):
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
    line_panel(axes[0], summary, "B05_range", "narrow", "B05 intervalle étroit (k = 10)",
               ylabel="ns / requête", logy=True)
    line_panel(axes[1], summary, "B05_range", "wide", "B05 intervalle large (k = N/10)",
               ylabel="ns / requête", logy=True)
    axes[0].legend(fontsize=8)
    save(fig, out, "05_range.png", note)


def fig_boxplots(raw, out, note, n_max):
    """Dispersion des répétitions au plus grand N (données brutes, pas de résumé)."""
    panels = [("B01_insert", "random", "B01 insertion aléatoire"), ("B02_lookup", "hit", "B02 recherche (succès)"),
              ("B03_erase", "random", "B03 suppression aléatoire"), ("B05_range", "narrow", "B05 intervalle étroit")]
    fig, axes = plt.subplots(1, len(panels), figsize=(15, 4.2))
    for ax, (exp, v, t) in zip(axes, panels):
        data = [[float(r["ns_per_op"]) for r in raw if r["experiment"] == exp and r["variant"] == v
                 and r["strategy"] == s and int(r["n"]) == n_max] for s in STRATS]
        if not any(data):
            ax.set_visible(False)
            continue
        bp = ax.boxplot(data, patch_artist=True, widths=0.55, medianprops={"color": TEXT, "linewidth": 1.5})
        for patch, s in zip(bp["boxes"], STRATS):
            patch.set_facecolor(COLORS[s]); patch.set_alpha(0.55); patch.set_edgecolor(COLORS[s])
        for i, (d, s) in enumerate(zip(data, STRATS), start=1):   # points bruts superposés
            ax.plot([i] * len(d), d, MARKERS[s], color=COLORS[s], markersize=4, alpha=0.8, linestyle="none")
        ax.set_xticks([1, 2, 3])
        ax.set_xticklabels(["Tree", "Hash", "Hybrid"])
        ax.grid(axis="x", visible=False)
        ax.set_ylabel("ns / opération")
        ax.set_title(f"{t}\nN = {fmt_n(n_max)}", loc="left")
    save(fig, out, "06_dispersion_boxplots.png", note)


def fig_memory(memory, out, note, n_max):
    levels = [("a_container", "(a) demandé par le conteneur"),
              ("b_pool_upstream", "(b) demandé au système par un pool"),
              ("c_process_private", "(c) mémoire privée du processus")]
    rows = {(r["strategy"], r["level"]): float(r["bytes_per_element"]) for r in memory
            if int(r["n"]) == n_max and r["bytes_per_element"]}
    if not rows:
        return
    fig, ax = plt.subplots(figsize=(10, 4.4))
    vals = {s: [rows.get((s, lv)) for lv, _ in levels] for s in STRATS}
    grouped_bars(ax, [t for _, t in levels], vals, f"B09 octets par élément — N = {fmt_n(n_max)}",
                 "octets / élément", annotate=fmt_val)
    ax.legend(fontsize=8)
    save(fig, out, "07_memory_bytes_per_element.png",
         note + "  |  (c) : variation de PrivateUsage, peut sous-estimer (réutilisation du tas).")


def fig_allocators(summary, out, note, n_max):
    res = ["new_delete", "pool", "monotonic"]
    fig, axes = plt.subplots(1, 2, figsize=(12, 4.2))
    for ax, exp, t in [(axes[0], "B08_alloc_insert", "insertion"), (axes[1], "B08_alloc_destroy", "destruction")]:
        vals = {s: [median_at(summary, exp, r, s, n_max) for r in res] for s in STRATS}
        grouped_bars(ax, ["new/delete", "unsynchronized_pool", "monotonic_buffer"], vals,
                     f"B08 allocateurs — {t} (N = {fmt_n(n_max)})", "ns / élément",
                     annotate=fmt_val)
    axes[0].legend(fontsize=8)
    save(fig, out, "08_allocators.png", note)


def fig_overheads(summary, out, note, n_max):
    """Coût des abstractions : Decorator (B06) et dispatch virtuel (B07)."""
    fig, axes = plt.subplots(1, 3, figsize=(15, 4.2))
    cases = [(axes[0], "B06_decorator_insert", ("plain", "decorated"), "B06 Decorator — insertion"),
             (axes[1], "B06_decorator_get", ("plain", "decorated"), "B06 Decorator — recherche"),
             (axes[2], "B07_dispatch", ("direct", "virtual"), "B07 appel direct vs virtuel — recherche")]
    for ax, exp, (base, other), t in cases:
        width = 0.36
        for i, s in enumerate(STRATS):
            b = median_at(summary, exp, base, s, n_max)
            o = median_at(summary, exp, other, s, n_max)
            if b is None or o is None:
                continue
            ax.bar(i - width / 2, b, width, color=COLORS[s], alpha=0.45, edgecolor="white", linewidth=2)
            ax.bar(i + width / 2, o, width, color=COLORS[s], edgecolor="white", linewidth=2)
            ax.annotate(f"{(o - b) / b * 100:+.0f} %\n({o - b:+.1f} ns)", (i + width / 2, o), ha="center",
                        va="bottom", fontsize=7.5, color=TEXT, xytext=(0, 2), textcoords="offset points")
        ax.set_xticks(range(3))
        ax.set_xticklabels(["Tree", "Hash", "Hybrid"])
        ax.grid(axis="x", visible=False)
        ax.set_ylabel("ns / opération (médiane)")
        ax.set_title(f"{t}\nN = {fmt_n(n_max)} — pâle = {base}, foncé = {other}", loc="left")
        headroom(ax, 1.25)
    save(fig, out, "09_overheads_decorator_dispatch.png", note)


def fig_theory(summary, out, note):
    """Complexité théorique superposée, normalisée sur le premier point mesuré."""
    fig, axes = plt.subplots(1, 3, figsize=(15, 4.4))

    def overlay(ax, exp, variant, strat, theory_fn, theory_label, title, ylabel):
        pts = series(summary, exp, variant, strat)
        if len(pts) < 2:
            ax.set_visible(False)
            return
        xs = [n for n, _ in pts]
        ys = [r["median_ns_per_op"] for _, r in pts]
        scale = ys[0] / theory_fn(xs[0])
        ax.plot(xs, ys, "-", color=COLORS[strat], marker=MARKERS[strat], label=f"mesuré — {LABELS[strat]}")
        ax.plot(xs, [theory_fn(x) * scale for x in xs], "--", color=THEORY, label=theory_label)
        ax.set_xscale("log")
        log_y(ax)
        ax.xaxis.set_major_formatter(FuncFormatter(fmt_n))
        ax.set_xlabel("N"); ax.set_ylabel(ylabel)
        ax.set_title(title, loc="left")
        ax.legend(fontsize=8)

    overlay(axes[0], "B05_range", "narrow", "hash", lambda n: n, "théorie O(n)",
            "Hash : intervalle étroit vs O(n)", "ns / requête")
    overlay(axes[1], "B05_range", "narrow", "tree", lambda n: math.log2(n) + 10, "théorie O(log n + k)",
            "Tree : intervalle étroit vs O(log n + k)", "ns / requête")
    overlay(axes[2], "B02_lookup", "hit", "tree", lambda n: math.log2(n), "théorie O(log n)",
            "Tree : recherche vs O(log n)", "ns / recherche")
    # Hash O(1) : référence horizontale sur le dernier panneau
    pts = series(summary, "B02_lookup", "hit", "hash")
    if pts:
        xs = [n for n, _ in pts]
        axes[2].plot(xs, [r["median_ns_per_op"] for _, r in pts], "-", color=COLORS["hash"],
                     marker=MARKERS["hash"], label=f"mesuré — {LABELS['hash']}")
        axes[2].plot(xs, [pts[0][1]["median_ns_per_op"]] * len(xs), ":", color=THEORY, label="théorie O(1)")
        axes[2].legend(fontsize=8)
    save(fig, out, "10_theory_vs_measured.png",
         note + "  |  Courbes théoriques normalisées sur le premier point mesuré ; l'écart montre les effets cache/allocation.")


def fig_mixed(summary, out, note, ns):
    vals = {s: [median_at(summary, "B10_mixed", "80get_15put_5range", s, n) for n in ns] for s in STRATS}
    if not any(v for vs in vals.values() for v in vs if v):
        return
    fig, ax = plt.subplots(figsize=(10, 4.2))
    grouped_bars(ax, [fmt_n(n) for n in ns], vals, "B10 charge mixte (80 % get, 15 % put, 5 % range)",
                 "ns / opération (médiane)", logy=True, annotate=fmt_val)
    ax.set_xlabel("N")
    ax.legend(fontsize=8)
    save(fig, out, "11_mixed_workload.png", note)


def fig_timings(timings, out):
    """Durée réelle de chaque expérience (temps machine de la campagne)."""
    if not timings:
        return
    total = defaultdict(float)
    for r in timings:
        total[r["experiment"]] += float(r["duration_s"])
    items = sorted(total.items(), key=lambda kv: kv[1])
    fig, ax = plt.subplots(figsize=(9, 0.38 * len(items) + 1.2))
    bars = ax.barh([k for k, _ in items], [v for _, v in items], color="#257de0", edgecolor="white", linewidth=2)
    for b, (_, v) in zip(bars, items):
        ax.annotate(f"{v:.1f} s", (b.get_width(), b.get_y() + b.get_height() / 2), va="center", fontsize=8,
                    color=TEXT, xytext=(3, 0), textcoords="offset points")
    ax.grid(axis="y", visible=False)
    ax.set_xlabel("secondes (toutes tailles N confondues)")
    ax.set_title(f"Temps machine par expérience — total {sum(total.values()) / 60:.1f} min", loc="left")
    save(fig, out, "12_campaign_timings.png")


# ================================================================ tableaux ===
def write_tables(summary, memory, timings, run_dir, ns):
    lines = ["# Tableaux de résultats (médianes, ns par opération)", "",
             f"Source : `{run_dir.name}/summary.csv` — généré par scripts/plot.py", ""]
    for (exp, variant) in sorted(summary):
        lines += [f"## {exp} — {variant}", "",
                  "| stratégie | " + " | ".join(f"N={fmt_n(n)}" for n in ns) + " | CV max (%) |",
                  "|---|" + "---:|" * (len(ns) + 1)]
        for s in STRATS:
            pts = dict(series(summary, exp, variant, s))
            if not pts:
                continue
            cells = [f"{pts[n]['median_ns_per_op']:.1f}" if n in pts else "—" for n in ns]
            cv = max(r["cv_percent"] for r in pts.values())
            lines.append(f"| {s} | " + " | ".join(cells) + f" | {cv:.1f} |")
        lines.append("")
    if memory:
        lines += ["## B09 — mémoire (octets par élément)", "", "| stratégie | N | niveau | allocs | octets vivants | octets/élément |",
                  "|---|---:|---|---:|---:|---:|"]
        for r in memory:
            lines.append(f"| {r['strategy']} | {r['n']} | {r['level']} | {r['allocs'] or '—'} | {r['bytes_live']} | {r['bytes_per_element']} |")
        lines.append("")
    if timings:
        lines += ["## Temps machine de la campagne", "", "| expérience | N | début | fin | durée (s) |", "|---|---:|---|---|---:|"]
        for r in timings:
            lines.append(f"| {r['experiment']} | {r['n']} | {r['started_at']} | {r['ended_at']} | {float(r['duration_s']):.2f} |")
        lines.append(f"\n**Total : {sum(float(r['duration_s']) for r in timings) / 60:.2f} min**\n")
    (run_dir / "tables.md").write_text("\n".join(lines), encoding="utf-8")
    print("   tables.md")


# ==================================================================== main ===
def main():
    root = Path(__file__).resolve().parent.parent
    if len(sys.argv) > 1:
        run_dir = Path(sys.argv[1])
    else:
        latest = root / "results" / "latest.txt"
        if not latest.exists():
            sys.exit("Aucune campagne : lancer d'abord storage_bench (results/latest.txt absent).")
        run_dir = Path(latest.read_text(encoding="utf-8").strip())
    run_dir = run_dir.resolve()
    out = run_dir / "plots"
    out.mkdir(exist_ok=True)

    summary, raw, memory, timings = load(run_dir)
    ns = sorted({int(r["n"]) for r in raw})
    n_max = max(ns)
    reps = max(int(r["rep"]) for r in raw) + 1
    note = f"Source : {run_dir.name} — médiane de {reps} répétitions, bande = Q1–Q3. Mesures réelles, steady_clock."

    print(f"Campagne : {run_dir}  (N = {', '.join(fmt_n(n) for n in ns)} ; {reps} répétitions)")
    fig_insert(summary, out, note)
    fig_lookup(summary, out, note, ns)
    fig_erase(summary, out, note)
    fig_traversal(summary, out, note)
    fig_range(summary, out, note)
    fig_boxplots(raw, out, note, n_max)
    fig_memory(memory, out, note, n_max)
    fig_allocators(summary, out, note, n_max)
    fig_overheads(summary, out, note, n_max)
    fig_theory(summary, out, note)
    fig_mixed(summary, out, note, ns)
    fig_timings(timings, out)
    write_tables(summary, memory, timings, run_dir, ns)
    print(f"Graphiques : {out}")


if __name__ == "__main__":
    main()
