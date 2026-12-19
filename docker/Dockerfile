# Build with build/package as context. See docker/README.md.
ARG RUNTIME_IMAGE=ghcr.io/linuxserver/orcaslicer:latest
FROM ${RUNTIME_IMAGE}

# Keep the Selkies desktop, runtime dependencies and /config handling.
# Remove the old application first so files from older profiles cannot survive.
RUN rm -rf /opt/orcaslicer
COPY . /opt/orcaslicer/
RUN cd /opt/orcaslicer && \
    test -x bin/orca-slicer && test -x libexec/orca-slicer-env && \
    mv orca-slicer AppRun && \
    sed -i '1a export GDK_BACKEND=x11' AppRun && \
    chmod 755 AppRun && \
    ln -s resources/images/OrcaSlicer_192px.png OrcaSlicer.png && \
    test -s OrcaSlicer.png

ARG REVISION
LABEL org.opencontainers.image.source="https://github.com/chetan/OrcaSlicer" \
      org.opencontainers.image.revision="${REVISION}"
