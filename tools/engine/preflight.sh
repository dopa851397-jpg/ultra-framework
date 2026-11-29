#!/usr/bin/env bash
# Ultra Engine — Preflight موارد البناء (§6 Phase B من مهمة Blink Native)
# يطبع تقرير موارد ويخرج بنجاح/فشل حاسم:
#   exit 0 = البيئة تصلح لبناء Blink (مع تحذير إن كانت أقل من Octant الموصى به)
#   exit 1 = البيئة غير صالحة — لا يبدأ أي بناء مُdoomed
# الاستخدام: tools/engine/preflight.sh [--blink|--v8|--sdk]
set -euo pipefail
MODE="${1:---blink}"

req_cpu=8;  req_ram_gb=30;  req_disk_gb=110   # حدود بناء Blink (القرار المعتمد)
if [ "$MODE" = "--v8" ]; then req_cpu=2; req_ram_gb=2; req_disk_gb=12; fi
if [ "$MODE" = "--sdk" ]; then req_cpu=1; req_ram_gb=1; req_disk_gb=10; fi

cpus=$(nproc)
ram_gb=$(awk '/MemTotal/ {print int($2/1024/1024)}' /proc/meminfo)
disk_gb=$(df -BG --output=avail . | tail -1 | tr -dc '0-9')
os=$(uname -s)
arch=$(uname -m)
kernel=$(uname -r)
glibc=$(ldd --version 2>/dev/null | head -1 | grep -oE '[0-9]+\.[0-9]+' | head -1 || echo unknown)
for t in git ninja python3 curl; do
  if command -v "$t" >/dev/null 2>&1; then have="$t:$(command -v "$t")"; else have="$t:MISSING"; fi
  printf 'tool %s\n' "$have"
done

echo "mode=$MODE cpus=$cpus ram_gb=$ram_gb disk_avail_gb=$disk_gb os=$os arch=$arch kernel=$kernel glibc=$glibc"
echo "requirements mode=$MODE: cpu>=$req_cpu ram_gb>=$req_ram_gb disk_avail_gb>=$req_disk_gb os=Linux arch=x86_64"

fail=0
[ "$cpus" -ge "$req_cpu" ] || { echo "FAIL: cpu $cpus < $req_cpu"; fail=1; }
[ "$ram_gb" -ge "$req_ram_gb" ] || { echo "FAIL: ram ${ram_gb}GB < ${req_ram_gb}GB"; fail=1; }
[ "$disk_gb" -ge "$req_disk_gb" ] || { echo "FAIL: disk ${disk_gb}GB < ${req_disk_gb}GB"; fail=1; }
[ "$os" = "Linux" ] || { echo "FAIL: os $os != Linux"; fail=1; }
[ "$arch" = "x86_64" ] || { echo "FAIL: arch $arch != x86_64"; fail=1; }

if [ "$fail" -eq 0 ]; then
  echo "PREFLIGHT-RESULT=PASS"
  exit 0
else
  echo "PREFLIGHT-RESULT=FAIL — لا يبدأ البناء في هذه البيئة؛ استخدم runner بقدرة كافية (engine-linux-x64) أو GitHub Actions (.github/workflows/ultra-engine.yml)."
  exit 1
fi
