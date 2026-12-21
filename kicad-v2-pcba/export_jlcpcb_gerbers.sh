#!/usr/bin/env bash
# Fill GND copper pours, run KiCad 8/9 DRC, and export JLCPCB Gerber+Drill ZIP for v2.0 Full-SMT PCBA.
set -euo pipefail
DIR="$(cd "$(dirname "$0")" && pwd)"
PCB="$DIR/solari-v2-pcba.kicad_pcb"
OUT="$DIR/jlcpcb/gerbers"
KICAD_CLI="${KICAD_CLI:-kicad-cli}"

mkdir -p "$OUT"

# 1. Fill F.Cu & B.Cu GND zones via KiCad pcbnew if available
if python3 -c "import pcbnew" 2>/dev/null; then
  python3 -c "
import pcbnew
b = pcbnew.LoadBoard('$PCB')
f = pcbnew.ZONE_FILLER(b)
f.Fill(b.Zones())
b.Save('$PCB')
print('Filled GND zones in $PCB')
"
fi

# 2. Run real KiCad DRC
"$KICAD_CLI" pcb drc --severity-all --output "$DIR/jlcpcb/drc_report.txt" "$PCB" || true
cat "$DIR/jlcpcb/drc_report.txt"

# 3. Export Gerbers + Drill (separate PTH/NPTH) for JLCPCB
"$KICAD_CLI" pcb export gerbers --output "$OUT/" \
  --layers "F.Cu,B.Cu,F.SilkS,B.SilkS,F.Mask,B.Mask,F.Paste,B.Paste,Edge.Cuts" \
  --subtract-soldermask --use-drill-file-origin "$PCB"
"$KICAD_CLI" pcb export drill --output "$OUT/" --format excellon --excellon-separate-th --drill-origin plot --excellon-units mm "$PCB"

(cd "$OUT" && rm -f "../solari-v2-pcba-gerbers.zip" && zip -q -X -r "../solari-v2-pcba-gerbers.zip" .)
echo "Exported $DIR/jlcpcb/solari-v2-pcba-gerbers.zip"
