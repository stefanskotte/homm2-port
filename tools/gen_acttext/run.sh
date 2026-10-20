#!/bin/bash
# Regenerate src/game/acttext.c from the fheroes2 checkout in ref/fheroes2 (only needed at generation time).
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
root=$(cd "$here/../.." && pwd)
python3 -I "$here/gen.py" "${1:-$root/ref/fheroes2/src/fheroes2}" > "$root/src/game/acttext.c"
