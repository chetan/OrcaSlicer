# OrcaSlicer MCP desktop image

Build on an x86-64 Linux host with Docker. Run these commands from the repository root.
The first build compiles the native dependencies and the slicer. Keep `deps/build`
and `build` for incremental builds.

```sh
./build_linux.sh -g -drlL -j 6 -J 2
./build_linux.sh -g -srlL -j 12
docker build -f docker/Dockerfile \
  --build-arg REVISION="$(git rev-parse HEAD)" \
  -t "orcaslicer:printer-send-$(git rev-parse --short HEAD)" build/package
```

The `-s` build stages the executable, libraries, profiles and launcher in
`build/package`. The Docker build consumes this directory directly. Rerun the
last two commands after changing C++ code. Use `--build-arg RUNTIME_IMAGE=...`
to pin an existing compatible LinuxServer OrcaSlicer desktop by digest or local
tag. The base image supplies the desktop and its dependencies; its application
directory is replaced in full.

Use the resulting image in the existing LinuxServer OrcaSlicer deployment.
Back up `/config` and keep the old image tag before switching. The image contains
no user profiles or API credentials. Keep the desktop behind authentication and
the Remote API on a trusted private network.

## Printer submission

Use the companion [MCP server branch](https://github.com/chetan/orcaslicer-mcp/tree/feature/printer-send)
with this build. The Python server runs in the MCP client environment. See the
[Remote API](../docs/remote-api/README.md) for the native route and settings.

Check that the running application reports `printer_send` in the capabilities
returned by `GET /api/v1/status`. A reachable desktop alone does not verify the
slicer. Use the [loopback test](../scripts/printer-send-test/README.md) before
connecting a printer. Uploading can overwrite a file on the printer. Only
request a start after confirming the target printer, plate, filament and bed
are ready. A queue acknowledgement does not confirm that printing began.
