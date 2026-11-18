#!/usr/bin/env bash
# Build the report: figures (PDF + SVG for report.md), then the PDF.
set -euo pipefail
cd "$(dirname "$0")"

mkdir -p images
for f in figures/architecture figures/lifecycle figures/protocol figures/states figures/select; do
  (cd figures && pdflatex -interaction=nonstopmode -halt-on-error "$(basename $f).tex" >/dev/null)
  pdftocairo -svg "$f.pdf" "images/$(basename $f).svg"
done

for _ in 1 2; do
  pdflatex -interaction=nonstopmode -halt-on-error 01.tcp.file.transfer.tex >/dev/null
done
grep -E "Overfull|undefined|Error" 01.tcp.file.transfer.log || echo "no layout warnings"
rm -f figures/*.aux figures/*.log *.aux *.log *.out
echo "built 01.tcp.file.transfer.pdf"
