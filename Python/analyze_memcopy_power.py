"""Analyze one Vitis UART capture per file, or its sample-only CSV export."""
import argparse
import csv
import math
import re
import statistics as st
from collections import defaultdict
from pathlib import Path

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt

META = re.compile(r"COPY BYTES (\d+), ACTIVE DURATION (\d+) ms, SAMPLE INTERVAL ([\d.]+) ms, sampling (ON|OFF)")
PHASE = re.compile(r"Run (\d+) (CPU|FPGA) / (CPU|FPGA|IDLE|COOLDOWN): Wall ([\d.]+) us, Completed Copies (\d+)")
COUNT = re.compile(r"Sampling time ([\d.]+) us, overhead ([\d.]+)%, valid (\d+), failed (\d+), dropped (\d+)")
COLUMNS = "run_id,phase,target,timestamp_us,interval_us,bus_raw,shunt_raw,voltage_mv,current_ua,power_mw,read_time_us,completed_copies".split(",")
ACTIVE = ("CPU", "FPGA")


def read_log(path):
    data = path.read_bytes()
    encoding = "utf-16" if data[:2] in (b'\xff\xfe', b'\xfe\xff') else "utf-8-sig"
    groups, statuses = {}, {}
    meta = current = None
    header = COLUMNS
    for line in data.decode(encoding, errors="replace").splitlines():
        line = line.strip()
        if m := META.fullmatch(line):
            if meta or groups:
                raise ValueError("Use one complete acquisition per file")
            size, duration, interval, mode = m.groups()
            meta = (int(size), int(duration), float(interval), mode)
        elif m := PHASE.fullmatch(line):
            run, target, phase, wall, copies = m.groups()
            key = (int(run), target, phase)
            if key in groups:
                raise ValueError(f"Repeated segment {key}")
            current = groups[key] = dict(samples=[], wall_us=float(wall), copies=int(copies))
        elif line.startswith("run_id,"):
            header = line.split(",")
            if not set(COLUMNS) <= set(header):
                raise ValueError("Missing expected raw CSV columns")
        elif re.match(r"^\d+,(IDLE|COOLDOWN|CPU|FPGA),", line):
            parts = next(csv.reader([line]))
            if len(parts) != len(header):
                raise ValueError("Malformed sample row")
            raw = dict(zip(header, parts))
            key = int(raw["run_id"]), raw["target"], raw["phase"]
            seg = groups.setdefault(key, dict(samples=[]))
            t, p = float(raw["timestamp_us"]), float(raw["power_mw"])
            if not math.isfinite(t) or not math.isfinite(p) or t < 0:
                raise ValueError(f"Invalid sample in {key}")
            if seg["samples"] and t <= seg["samples"][-1][0]:
                raise ValueError(f"Non-increasing timestamps in {key}")
            seg["samples"].append((t,p))
        elif m := re.fullmatch(r"Run (\d+) result: (\w+)", line):
            statuses[int(m[1])] = m[2]
        elif current is not None:
            if m := COUNT.fullmatch(line):
                current.update(i2c_us=float(m[1]), i2c_pct=float(m[2]), valid=int(m[3]),
                               failed=int(m[4]), dropped=int(m[5]))
            elif m := re.search(r"board power ([-\d.]+) mW$", line):
                current["board_mw"] = float(m[1])
            elif m := re.search(r"Energy / Copy ([-\d.]+) uJ$", line):
                current["energy_uj"] = float(m[1])
    if not groups:
        raise ValueError("No recognized UART phases or raw CSV samples")
    return groups, statuses, meta


def table(path, rows):
    if rows:
        with path.open("w", newline="", encoding="utf-8-sig") as f:
            w = csv.DictWriter(f, fieldnames=list(dict.fromkeys(k for r in rows for k in r)))
            w.writeheader()
            w.writerows(rows)


def finish(fig, path):
    fig.tight_layout()
    fig.savefig(path, dpi=150)
    plt.close(fig)


def traces(groups, out, idx):
    for run in sorted(set(k[0] for k in groups)):
        parts = [(k[1:], v["samples"]) for k,v in groups.items() if k[0] == run and v["samples"]]
        if not parts:
            continue
        fig, axes = plt.subplots(len(parts), 1, figsize=(8, 1.65*len(parts)+1), squeeze=False)
        for ax, ((target, phase), points) in zip(axes[:,0], parts):
            ax.scatter([t/1e6 for t,_ in points], [p/1000 for _,p in points], s=4)
            ax.set_title(f"{target} / {phase}", loc="left", fontsize=9)
            ax.set_ylabel("VCC12 (W)")
            ax.set_xlim(left=0)
        axes[-1,0].set_xlabel("Seconds since the start of each phase")
        fig.suptitle(f"Capture {idx}, run {run} | independent phase clocks")
        finish(fig, out/f"capture{idx}_run{run}_power.png")


def summarize(path, groups, statuses, meta):
    size, duration, interval, mode = meta or (None,None,None,"UNKNOWN")
    rows = []
    for (run,target,phase), seg in groups.items():
        points = seg["samples"]
        row = dict(file=path.name, run=run, target=target, phase=phase, sampling=mode,
                   interval_ms=interval, copy_bytes=size, active_ms=duration,
                   status=statuses.get(run,"UNVERIFIED"), raw_count=len(points))
        row.update({k:v for k,v in seg.items() if k != "samples"})
        if len(points) >= 2:
            row["mean_interval_us"] = (points[-1][0]-points[0][0])/(len(points)-1)
            row["raw_sample_sd_mw"] = st.stdev(p for _,p in points)
        if "valid" in seg and len(points) != seg["valid"]:
            raise ValueError(f"Run {run} {target}/{phase}: raw count differs from UART")
        if phase == target and size and seg.get("copies") and seg.get("wall_us",0)>0:
            row["latency_us"] = seg["wall_us"]/seg["copies"]
            row["throughput_mib_s"] = size*1e6/(2**20*row["latency_us"])
            idle = groups.get((run,target,"IDLE"),{})
            if "board_mw" in seg and "board_mw" in idle:
                row["dynamic_mw"] = seg["board_mw"] - idle["board_mw"]
        if mode == "OFF":
            row.update(board_mw="NOT MEASURED", energy_uj="NOT MEASURED")
        rows.append(row)
    return rows


def comparison(rows, metric, title, unit, path):
    present = [r for r in rows if isinstance(r.get(metric),(int,float))]
    if not present:
        return
    labels = [f"{r['target']}\n{r['setting']}" for r in present]
    fig, ax = plt.subplots(figsize=(max(5,len(labels)*0.95), 4))
    ax.bar(range(len(labels)), [r[metric] for r in present],
           color=["#176489" if r["target"]=="CPU" else "#bd612f" for r in present])
    ax.set_xticks(range(len(labels)), labels)
    ax.set(title=title, ylabel=unit)
    finish(fig,path)


def aggregate(rows):
    buckets = defaultdict(list)
    for r in rows:
        if (r["status"]=="PASS" and r["phase"]==r["target"] and "throughput_mib_s" in r
            and r["copy_bytes"]==32768 and r["active_ms"]==30000
            and r["sampling"] in ("ON","OFF")):
            buckets[r["sampling"],r["interval_ms"],r["target"]].append(r)
    results = []
    for (mode,interval,target), rs in sorted(buckets.items()):
        a = dict(setting=f"{mode} {interval:g}ms",sampling=mode,interval_ms=interval,target=target,
                 valid_runs=len(rs),throughput_mib_s=st.mean(r["throughput_mib_s"] for r in rs))
        if mode=="ON":
            for col in ("board_mw","dynamic_mw","energy_uj"):
                vals = [r.get(col) for r in rs]
                if all(isinstance(v,(float,int)) for v in vals):
                    a[col] = (st.median if col=="energy_uj" else st.mean)(vals)
            if len(rs)>1 and "board_mw" in a:
                a["between_run_power_sd_mw"] = st.stdev(r["board_mw"] for r in rs)
        results.append(a)
    return results


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("logs", nargs="+", type=Path)
    ap.add_argument("--out", required=True, type=Path, help="New or empty output directory")
    args = ap.parse_args()
    if len({p.resolve() for p in args.logs}) != len(args.logs):
        ap.error("Duplicate input")
    if args.out.exists() and any(args.out.iterdir()):
        ap.error("Use a new or empty output directory to avoid stale charts")
    args.out.mkdir(parents=True, exist_ok=True)
    rows = []
    for idx,path in enumerate(args.logs,1):
        try:
            groups, statuses, meta = read_log(path)
            rows.extend(summarize(path,groups,statuses,meta))
            traces(groups,args.out,idx)
        except (OSError,ValueError) as err:
            ap.error(f"{path}: {err}")
    table(args.out/"phases.csv",rows)
    summary = aggregate(rows)
    table(args.out/"settings.csv",summary)
    for col,title,unit in [("board_mw","Mean active board power","mW"),
                           ("dynamic_mw","Active minus preceding idle","mW"),
                           ("energy_uj","Median energy per copy","uJ/copy"),
                           ("throughput_mib_s","Mean logical throughput","MiB/s")]:
        comparison(summary,col,title,unit,args.out/f"{col}.png")
    losses, pair = [], []
    for target in ACTIVE:
        off = next((r for r in summary if r["setting"]=="OFF 100ms" and r["target"]==target),None)
        on = next((r for r in summary if r["setting"]=="ON 100ms" and r["target"]==target),None)
        if on and off and off["throughput_mib_s"]>0:
            pair.extend((off,on))
            losses.append(dict(target=target,on_runs=on["valid_runs"],off_runs=off["valid_runs"],
                               on_mib_s=on["throughput_mib_s"],off_mib_s=off["throughput_mib_s"],
                               actual_loss_pct=100*(1-on["throughput_mib_s"]/off["throughput_mib_s"])))
    table(args.out/"throughput_loss.csv",losses)
    comparison(pair,"throughput_mib_s","100 ms sampling ON versus OFF","MiB/s",args.out/"sampling_on_off.png")
    sweep = [r for r in summary if r["sampling"]=="ON" and "board_mw" in r]
    if len({r["interval_ms"] for r in sweep})>=2:
        comparison(sweep,"board_mw","Board power by sampling interval","mW",args.out/"interval_power.png")
    print(f"{len(rows)} segments; {len(summary)} valid workload/setting summaries; {len(losses)} loss estimates.")
    if not losses:
        print("Actual throughput loss unavailable: need full PASS OFF/100 and ON/100 UART logs.")

if __name__ == "__main__":
    main()
