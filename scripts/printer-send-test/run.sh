#!/usr/bin/env bash
# Use a fresh, private Docker volume. No host profile, network or printer.
set -euo pipefail
cd "$(dirname "$0")"
image=${1:?usage: run.sh IMAGE}
volume=$(docker volume create)
container=
cleanup() {
    if [[ -n "$container" ]]; then docker rm -f "$container" >/dev/null; fi
    docker volume rm "$volume" >/dev/null
}
trap cleanup EXIT

docker run --rm --network none -i -v "$volume:/config" \
    --entrypoint python3 "$image" - < seed.py
container=$(docker run -d --network none --shm-size=1g -v "$volume:/config" \
    -e PUID=1000 -e PGID=1000 -e LIBGL_ALWAYS_SOFTWARE=1 \
    -e PIXELFLUX_WAYLAND=true -e RESTART_APP=false "$image")
docker cp mock_printer.py "$container:/tmp/mock_printer.py"
docker exec -i "$container" python3 - < verify.py
