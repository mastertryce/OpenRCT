# Multi-stage headless Qt6 build for openrct-server (linux/amd64 & linux/arm64)
# Build context must be repository root:
#   docker build -f docker/openrct-server/Dockerfile -t openrct-server:latest .

FROM debian:bookworm-slim AS builder

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        g++ \
        make \
        qmake6 \
        qt6-base-dev \
        qt6-base-dev-tools \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY openrct-server.pro .
COPY src/ ./src/
COPY web/ ./web/
COPY resources/web.qrc ./resources/web.qrc

RUN mkdir -p /build \
    && cd /build \
    && qmake6 /src/openrct-server.pro \
    && make -j"$(nproc)" \
    && strip /build/openrct-server

FROM debian:bookworm-slim

LABEL org.opencontainers.image.title="openrct-server"
LABEL org.opencontainers.image.description="OpenRCT headless server with Material Design 3 web UI, SQLite archive, and integrated TCP proxy"
LABEL org.opencontainers.image.source="https://github.com/mastertryce/OpenRCT"
LABEL org.opencontainers.image.licenses="GPL-3.0-or-later"

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
        libqt6core6 \
        libqt6network6 \
        libqt6sql6 \
        libqt6sql6-sqlite \
        libqt6concurrent6 \
        ca-certificates \
        tzdata \
    && rm -rf /var/lib/apt/lists/* \
    && mkdir -p /data

COPY --from=builder /build/openrct-server /usr/local/bin/openrct-server

ENV RCT_DATA_DIR=/data
ENV RCT_HTTP_PORT=8080
ENV RCT_PROXY_ENABLED=true
ENV RCT_PROXY_PORT=8899
ENV TZ=Europe/Berlin

VOLUME ["/data"]
EXPOSE 8080 8899

HEALTHCHECK --interval=30s --timeout=5s --start-period=10s --retries=3 \
    CMD ["/bin/bash", "-c", "exec 3<>/dev/tcp/127.0.0.1/${RCT_HTTP_PORT:-8080} && printf 'GET /api/health HTTP/1.0\\r\\nHost: localhost\\r\\n\\r\\n' >&3 && head -n 1 <&3 | grep -q 200"]

ENTRYPOINT ["/usr/local/bin/openrct-server"]
