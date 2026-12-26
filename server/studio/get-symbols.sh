#!/bin/bash
# Downloads the symbols the Studio offers (Material Symbols, Apache-2.0; Simple Icons, CC0) and packs them into www/lib
set -e; cd "$(dirname "$(readlink -f "$0")")"; t=$(mktemp -d); trap 'rm -rf "$t"' EXIT; mkdir -p www/lib "$t/material" "$t/simple"
got() { curl -fsSL "https://registry.npmjs.org/$1/latest" | python3 -c 'import json, sys; print(json.load(sys.stdin)["dist"]["tarball"])'; }
curl -fsSL "$(got @material-symbols/svg-400)" | tar -xz -C "$t/material" --strip-components=1 & a=$!
curl -fsSL "$(got simple-icons)" | tar -xz -C "$t/simple" --strip-components=1 & b=$!
curl -fsSL "https://fonts.google.com/metadata/icons?incomplete=1&key=material_symbols" -o "$t/words.json"; wait $a; wait $b
python3 build-lib.py "$t/material" "$t/simple" "$t/words.json"
