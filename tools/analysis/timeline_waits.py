"""Who waits on whom per picture, from a PS2HOST_PROFILE Chrome trace (engine timeline.cpp).

For the VIF1 worker's idle gaps (between its "busy" spans): what the EE did meanwhile (its "idle" waits vs its
sections) and whether the GS thread was busy. Also each lane's busy share and the EE's sections.
Usage: python -I timeline_waits.py <trace.json> [min_gap_us]
"""
import json
import sys
from collections import defaultdict


def merge(spans):
    spans = sorted(spans)
    out = []
    for a, b in spans:
        if out and a <= out[-1][1]:
            out[-1][1] = max(out[-1][1], b)
        else:
            out.append([a, b])
    return out


def overlap(spans, a, b):
    """Total length of merged spans inside [a, b); spans sorted, merged."""
    t = 0.0
    for x, y in spans:
        if y <= a:
            continue
        if x >= b:
            break
        t += min(y, b) - max(x, a)
    return t


def main():
    path = sys.argv[1]
    min_gap = float(sys.argv[2]) if len(sys.argv) > 2 else 100.0
    ev = json.load(open(path))["traceEvents"]
    names = {e["tid"]: e["args"]["name"] for e in ev if e.get("ph") == "M"}
    lanes = defaultdict(lambda: defaultdict(list))  # lane -> name -> [(a,b)]
    instants = defaultdict(list)
    bad = 0
    for e in ev:
        if e.get("ph") == "X":
            if e["ts"] > 1e9 or e["dur"] > 1e8 or e["dur"] < 0:   # a span with an unset start (underflow)
                bad += 1
                continue
            lanes[names[e["tid"]]][e["name"]].append((e["ts"], e["ts"] + e["dur"]))
        elif e.get("ph") == "i":
            instants[(names[e["tid"]], e["name"])].append(e["ts"])
    if bad:
        print("skipped %d spans with bad times" % bad)
    t0 = min(a for l in lanes.values() for s in l.values() for a, _ in s)
    t1 = max(b for l in lanes.values() for s in l.values() for _, b in s)
    total = t1 - t0
    print("trace %.1f ms, lanes: %s" % (total / 1e3, ", ".join(sorted(lanes))))
    for lane, kinds in sorted(lanes.items()):
        parts = []
        for k, s in sorted(kinds.items(), key=lambda kv: -sum(b - a for a, b in kv[1])):
            parts.append("%s %.1f%%" % (k, 100 * sum(b - a for a, b in merge(s)) / total))
        print("  %-22s %s" % (lane, "; ".join(parts[:10])))

    def lane_named(sub):
        for l in lanes:
            if sub.lower() in l.lower():
                return l
        return None

    vif = lane_named("VIF1")
    gs = lane_named("GS")
    ee = lane_named("EE")
    if not vif:
        print("no VIF1 lane")
        return
    vbusy = merge(lanes[vif]["busy"])
    gbusy = merge(lanes[gs]["busy"]) if gs else []
    eidle = merge(lanes[ee]["idle"]) if ee else []
    esect = {k: merge(v) for k, v in lanes[ee].items() if k != "idle"} if ee else {}
    gaps = [(vbusy[i][1], vbusy[i + 1][0]) for i in range(len(vbusy) - 1) if vbusy[i + 1][0] - vbusy[i][1] >= min_gap]
    gtot = sum(b - a for a, b in gaps)
    print("\nVIF1 worker idle gaps >= %.0f us: %d, %.1f ms = %.1f%% of the trace" % (min_gap, len(gaps), gtot / 1e3,
                                                                                    100 * gtot / total))
    if gtot:
        ei = sum(overlap(eidle, a, b) for a, b in gaps)
        gb = sum(overlap(gbusy, a, b) for a, b in gaps)
        print("  during them: EE idle-wait %.1f%%, GS thread busy %.1f%%" % (100 * ei / gtot, 100 * gb / gtot))
        for k, s in sorted(esect.items(), key=lambda kv: -sum(overlap(kv[1], a, b) for a, b in gaps)):
            v = sum(overlap(s, a, b) for a, b in gaps)
            if v > 0.005 * gtot:
                print("  EE section %-20s %.1f%%" % (k, 100 * v / gtot))
        lens = sorted(b - a for a, b in gaps)
        print("  gap length us: median %.0f, 90%% %.0f, max %.0f" % (lens[len(lens) // 2], lens[int(.9 * len(lens))],
                                                                    lens[-1]))
    # Per picture (between present spans' ends): busy ms of each lane.
    pres = sorted(b for l in lanes.values() for k, s in l.items() if k == "present" for _, b in s)
    if len(pres) > 2:
        rows = []
        for a, b in zip(pres, pres[1:]):
            rows.append((b - a, overlap(vbusy, a, b), overlap(gbusy, a, b), overlap(eidle, a, b)))
        n = len(rows)
        avg = [sum(r[i] for r in rows) / n / 1e3 for i in range(4)]
        print("\nper present (%d): interval %.2f ms, VIF1 busy %.2f, GS busy %.2f, EE idle %.2f" % (n, *avg))
    for (lane, name), ts in sorted(instants.items()):
        if name != "frame":
            print("instant %s / %s: %d" % (lane, name, len(ts)))


main()
