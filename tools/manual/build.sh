#!/usr/bin/env bash
# Builds docs/manual/FluidoDJ-Manual-<lang>.pdf from docs/MANUAL.<lang>.md.
# Needs pandoc and Node with Playwright (Chromium). The PDFs are embedded in the app
# (CMakeLists.txt, BinaryData), so rebuild them whenever the manual changes.
set -euo pipefail
root="$(cd "$(dirname "$0")/../.." && pwd)"
here="$root/tools/manual"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

for lang in en es; do
  if [ "$lang" = es ]; then toc="Contenido"; note="Copyright (C) 2026 Mariano Liceaga. Todos los derechos reservados."
  else toc="Contents"; note="Copyright (C) 2026 Mariano Liceaga. All rights reserved."; fi
  md="$root/docs/MANUAL.$lang.md"
  title=$(sed -n 's/^title: //p' "$md" | head -1)
  subtitle=$(sed -n 's/^subtitle: //p' "$md" | head -1)
  cat > "$work/before.html" <<HTML
<section class="cover">
  <img src="$root/resources/icon/FluidoDJ.png" alt="">
  <h1>$title</h1>
  <div class="subtitle">$subtitle</div>
  <div class="note">$note</div>
</section>
HTML
  pandoc "$md" --from markdown --to html5 --standalone --toc --toc-depth=2 \
    --resource-path="$root/docs" --embed-resources \
    --css "$here/manual.css" --include-before-body "$work/before.html" \
    --metadata pagetitle="$title" --variable title= --variable subtitle= \
    -o "$work/manual-$lang.html"
  # pandoc puts the TOC before the body; give it its heading in the right language.
  sed -i "s|<nav id=\"TOC\" role=\"doc-toc\">|<nav id=\"TOC\" role=\"doc-toc\" style=\"--toc-title: '$toc'\">|" "$work/manual-$lang.html"
  node "$here/print.js" "$work/manual-$lang.html" "$root/docs/manual/FluidoDJ-Manual-$lang.pdf"
  echo "docs/manual/FluidoDJ-Manual-$lang.pdf"
done
