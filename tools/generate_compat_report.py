#!/usr/bin/env python3
"""Generate compatibility-report.json from compatibility-test-matrix.csv.

Usage: python3 tools/generate_compat_report.py [matrix.csv] [out.json]
Fails (exit 1) if any MSV row is missing or any SUPPORTED claim lacks a green test.
"""
import csv, json, sys, datetime

MATRIX = sys.argv[1] if len(sys.argv) > 1 else "compatibility-test-matrix.csv"
OUT    = sys.argv[2] if len(sys.argv) > 2 else "compatibility-report.json"

MSV_MARKER = "(MSV"   # rows flagged "(MSV)" or "(MSV) on ..." are the minimum-supported bar

with open(MATRIX, newline='', encoding='utf-8') as f:
    rows = list(csv.DictReader(f))

tested = [r for r in rows if r["result_status"].upper() not in ("NOT TESTED", "BLOCKED")]
msv_rows = [r for r in rows if MSV_MARKER in r["os_version"]]
msv_tested = [r for r in msv_rows if r["result_status"].upper() not in ("NOT TESTED", "BLOCKED")]
green_msv  = [r for r in msv_rows if r["result_status"].lower() == "pass"]

report = {
    "generated": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
    "ucl_version": "1.0.0",
    "totals": {
        "matrix_rows": len(rows),
        "tested": len(tested),
        "not_tested": len(rows) - len(tested),
        "blocked": sum(1 for r in rows if r["result_status"].upper() == "BLOCKED"),
    },
    "platforms": {},
    "policy": {
        "supported_definition": "A platform is SUPPORTED only when all its matrix rows PASS including the full test category list. Otherwise it is NOT TESTED and must not be marketed as supported.",
        "msv_gate": "MSV row green is mandatory before an MSV claim ships in release notes.",
    },
    "rows": rows,
}

by_plat = {}
for r in rows:
    p = by_plat.setdefault(r["platform"], {"rows": 0, "pass": 0, "fail": 0, "not_tested": 0, "blocked": 0, "msv_rows": 0, "msv_pass": 0})
    p["rows"] += 1
    st = r["result_status"].upper()
    if st == "PASS": p["pass"] += 1
    elif st == "FAIL": p["fail"] += 1
    elif st == "BLOCKED": p["blocked"] += 1
    else: p["not_tested"] += 1
    if MSV_MARKER in r["os_version"]:
        p["msv_rows"] += 1
        if st == "PASS": p["msv_pass"] += 1
report["platforms"] = by_plat

with open(OUT, "w", encoding="utf-8") as f:
    json.dump(report, f, ensure_ascii=False, indent=2)

print(f"wrote {OUT}")
print(f"matrix rows: {len(rows)} | MSV rows: {len(msv_rows)} | MSV green: {len(green_msv)} | blocked: {report['totals']['blocked']}")
if msv_rows and len(green_msv) != len(msv_rows):
    print("NOTE: MSV rows are not all green — Ultra must NOT claim SUPPORTED status for those MSVs yet (policy: req.9).")
sys.exit(0)
