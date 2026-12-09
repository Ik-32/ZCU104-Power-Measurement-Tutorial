"""Analyze one ZCU104 YOLO benchmark UART capture or its raw sample CSV."""
import argparse
import csv
import math
import re
from collections import defaultdict
from pathlib import Path

SAMPLE = ("run_id,image_id,mode,phase,layer_id,backend,timestamp_us,interval_us,"
          "bus_raw,shunt_raw,voltage_mv,current_ua,power_mw,read_time_us").split(",")
SUMMARY = ("run_id,image_id,mode,scope,state,completed,wall_s,avg_w,min_w,max_w,"
           "total_j,idle_w,dynamic_w,dynamic_j").split(",")
ACTIVE = ("CPU_ONLY", "FPGA_HYBRID")


def table(path, rows):
    if rows:
        with path.open("w", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, fieldnames=list(dict.fromkeys(k for r in rows for k in r)))
            w.writeheader()
            w.writerows(rows)


def parse(path):
    windows, pairs, checks = [], {}, {}
    current = None
    summary_only = False
    with path.open(encoding="utf-8-sig", errors="replace") as f:
        for line_no, line in enumerate(f, 1):
            line = line.strip()
            fields = next(csv.reader([line]), [])
            if not fields:
                continue
            tag, *v = fields
            if line.startswith("K_UART_MODE "):
                summary_only = "raw_csv=0 " in line
            elif tag == "WINDOW":
                run, image, mode, scope, target = v
                current = dict(run_id=run, image_id=image, mode=mode, scope=scope,
                               target=target, samples=[], events=[], meta={}, framed=True, summary_only=summary_only)
                windows.append(current)
            elif tag.isdecimal() and len(fields) == len(SAMPLE) and fields[2] in (*ACTIVE, "IDLE", "COOLDOWN"):
                sample = dict(zip(SAMPLE, fields))
                key = tuple(fields[:3])
                if current and current["framed"]:
                    if key != tuple(current[k] for k in SAMPLE[:3]):
                        raise ValueError(f"Sample/window mismatch, line {line_no}")
                elif (not current or key != tuple(current[k] for k in SAMPLE[:3])
                      or float(sample["timestamp_us"]) <= float(current["samples"][-1]["timestamp_us"])):
                    current = dict(run_id=tag, image_id=fields[1], mode=fields[2], scope="RAW",
                                   target="UNKNOWN", samples=[], events=[], meta={}, framed=False)
                    windows.append(current)
                current["samples"].append(sample)
            elif tag == "EVENT" and current:
                current["events"].append((float(v[4])/1e6, v[5], v[6]))
            elif line.startswith("sampling valid=") and current:
                current["meta"].update(re.findall(r"(\w+)=([\d./]+)", line))
            elif tag == "SUMMARY" and current:
                if len(v) != len(SUMMARY) or v[:4] != [current[k] for k in SUMMARY[:4]]:
                    raise ValueError(f"Malformed SUMMARY, line {line_no}")
                current["meta"].update(zip(SUMMARY, v))
            elif tag == "PAIR":
                key = tuple(v[:2])
                if key in pairs:
                    raise ValueError("Multiple benchmark sessions in one file. Split by boot.")
                scope, values = (v[2], v[3:]) if len(v)==7 else ("BACKBONE", v[2:])
                pairs[key] = scope, values
            elif tag == "TAIL_CHECK":
                checks[tuple(v[:2])] = v[2]
    return windows, pairs, checks


def results(windows, pairs, checks):
    rows, by_pair = [], defaultdict(dict)
    for window in windows:
        row = {k: window[k] for k in ("run_id", "image_id", "mode", "scope", "target")}
        row.update(window["meta"])
        samples = window["samples"]
        row["received_samples"] = len(samples)
        times = [float(s["timestamp_us"]) for s in samples]
        row["capture_ok"] = (row.get("valid") == str(len(samples)) and "state" in row
                             and all(a < b for a, b in zip(times, times[1:])))
        row["measurement_source"] = "summary_only" if window.get("summary_only") else "raw_csv"
        if window.get("summary_only"):
            row["capture_ok"] = not samples and "state" in row and "valid" in row
        if row["capture_ok"] and row["state"] == "PASS" and not window.get("summary_only"):
            wall = float(row["wall_s"])
            watts = [float(s["power_mw"])/1000 for s in samples]
            if len(times) >= 2 and 0 <= times[0] <= times[-1] <= wall*1e6+0.001:
                energy = watts[0]*times[0]/1e6 + watts[-1]*(wall-times[-1]/1e6)
                energy += sum((a+b)*0.5*(t1-t0)/1e6 for a,b,t0,t1
                              in zip(watts, watts[1:], times, times[1:]))
                row["integrated_j_from_csv"] = energy
                row["capture_ok"] = math.isclose(energy, float(row["total_j"]), rel_tol=1e-7, abs_tol=1e-7)
            else:
                row["capture_ok"] = False
        key = row["run_id"], row["image_id"]
        pair_scope, pair = pairs.get(key, (None, None))
        row["correctness"] = (checks.get(key, "UNCONFIRMED") if row["scope"] == "HYBRID_TAIL"
                              else pair[0] if pair and row["scope"] == pair_scope else "UNCONFIRMED")
        row["energy_per_scope_j"] = row["dynamic_j_per_scope"] = "NA"
        if (row["capture_ok"] and row["correctness"] == "PASS" and row["state"] == "PASS"
                and int(row["completed"]) > 0):
            for name, value in (("energy_per_scope_j", "total_j"), ("dynamic_j_per_scope", "dynamic_j")):
                if row[value] != "NA":
                    row[name] = float(row[value]) / int(row["completed"])
        if row["scope"] in {"BACKBONE", "FULL_YOLO"} and row["mode"] in ACTIVE:
            if row["mode"] in by_pair[key]:
                raise ValueError("Repeated run/image/mode. Supply one UART session per file.")
            by_pair[key][row["mode"]] = row
        rows.append(row)
    comparisons = []
    for key, modes in by_pair.items():
        scope, pair = pairs.get(key, (None, None))
        if not pair or pair[0] != "PASS" or set(modes) != set(ACTIVE):
            continue
        c, h = (modes[m] for m in ACTIVE)
        if not all(r["capture_ok"] and r["completed"] == "1" and r["scope"]==scope for r in (c, h)):
            continue
        if (c["state"] == "OFF") != (h["state"] == "OFF"):
            continue
        record = dict(run_id=key[0], image_id=key[1], scope=scope,
                      sampling="OFF" if c["state"] == "OFF" else "ON",
                      speedup=float(c["wall_s"])/float(h["wall_s"]),
                      board_energy_ratio="NA", board_energy_reduction_pct="NA")
        if pair[2] != "NA" and all(r["energy_per_scope_j"] != "NA" for r in (c,h)):
            ratio = c["energy_per_scope_j"] / h["energy_per_scope_j"]
            record.update(board_energy_ratio=ratio, board_energy_reduction_pct=100*(1-1/ratio))
        comparisons.append(record)
    return rows, comparisons


def plots(windows, rows, comparisons, out):
    import matplotlib
    matplotlib.use("Agg")
    from matplotlib import pyplot as plt

    def finish(fig, name):
        fig.tight_layout()
        fig.savefig(out / name, dpi=150)
        plt.close(fig)

    grouped = defaultdict(list)
    for window in windows:
        if window["samples"] and window["mode"] in ACTIVE:
            grouped[window["run_id"], window["image_id"]].append(window)
    for (run, image), group in grouped.items():
        fig, axes = plt.subplots(len(group), 1, squeeze=False, figsize=(9, 2.6*len(group)))
        for ax, window in zip(axes[:, 0], group):
            phases = defaultdict(list)
            for s in window["samples"]:
                phases[s["phase"]].append((float(s["timestamp_us"])/1e6, float(s["power_mw"])/1000))
            for phase, points in phases.items():
                x,y = zip(*points)
                ax.scatter(x,y,s=6,label=phase)
            last = None
            for t, phase, layer in window["events"]:
                if phase != last:
                    ax.axvline(t,color="0.65",lw=0.7)
                last = phase
            ax.set(title=f'{window["mode"]} | {window["scope"]}', ylabel="VCC12 (W)",
                   xlabel="Seconds since this window started")
            ax.legend()
        finish(fig, f"trace_run{run}_image{image}.png")
    for metric, title, units in (("avg_w","Average board power","W"), ("dynamic_w","Dynamic board power","W"),
                                  ("wall_s","Wall time per scope","s"), ("energy_per_scope_j","Board energy per scope","J")):
        keys = {(r["run_id"],r["image_id"],r["scope"]) for r in comparisons}
        series = defaultdict(dict)
        for r in rows:
            key = r["run_id"],r["image_id"]
            if ((*key,r["scope"]) in keys and r["mode"] in ACTIVE
                    and r.get(metric,"NA") != "NA" and (metric=="wall_s" or r["state"]=="PASS")):
                series[key][r["mode"]] = float(r[metric])
        labels = [k for k,d in series.items() if set(d)==set(ACTIVE)]
        if not labels:
            continue
        fig, ax = plt.subplots(figsize=(8,4))
        for m, delta in zip(ACTIVE, (-0.2,0.2)):
            ax.bar([i+delta for i in range(len(labels))], [series[k][m] for k in labels], 0.38,label=m)
        ax.set_xticks(range(len(labels)), [f"R{r}/I{i}" for r,i in labels])
        ax.set(title=title, ylabel=units)
        ax.legend()
        finish(fig, metric+".png")
    valid = [r for r in comparisons if r["board_energy_ratio"]!="NA"]
    if valid:
        fig, ax = plt.subplots()
        ax.bar([f'R{r["run_id"]}/I{r["image_id"]}' for r in valid], [r["board_energy_ratio"] for r in valid])
        ax.axhline(1, color="0.5", lw=1)
        ax.set(title="Board energy efficiency", ylabel="CPU energy / hybrid energy")
        finish(fig, "energy_efficiency.png")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--csv-only", action="store_true")
    args = parser.parse_args()
    windows, pairs, checks = parse(args.log)
    if not windows:
        parser.exit(1, "No YOLO power windows or sample rows found.\n")
    rows, comparisons = results(windows, pairs, checks)
    args.out.mkdir(parents=True, exist_ok=True)
    table(args.out/"run_summary.csv", rows)
    table(args.out/"backbone_comparisons.csv", [r for r in comparisons if r["scope"]=="BACKBONE"])
    table(args.out/"full_yolo_comparisons.csv", [r for r in comparisons if r["scope"]=="FULL_YOLO"])
    if not any(w["samples"] for w in windows):
        print("No raw power samples available for power-time plots.")
    if not args.csv_only:
        plots(windows, rows, comparisons, args.out)
    print(f"{len(rows)} windows, {len(comparisons)} accepted benchmark pairs")


if __name__ == "__main__":
    main()
