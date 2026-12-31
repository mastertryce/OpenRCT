# Multi-stage static Go build -> ultra-light ~2-3 MB FROM scratch image
# Ideal for MikroTik RB5009 (ARM64) with limited internal NAND flash.
FROM --platform=$BUILDPLATFORM golang:1.24-alpine AS builder

ARG TARGETOS=linux
ARG TARGETARCH=arm64

WORKDIR /src
COPY go.mod .
COPY *.go .

RUN CGO_ENABLED=0 GOOS=${TARGETOS} GOARCH=${TARGETARCH} \
    go build -trimpath -ldflags="-s -w" -o /out/openrct-proxy .

FROM scratch
LABEL org.opencontainers.image.title="openrct-proxy"
LABEL org.opencontainers.image.description="OpenRCT ultra-lightweight RCT Power TCP multiplexer/proxy (ideal for MikroTik RB5009)"
LABEL org.opencontainers.image.source="https://github.com/mastertryce/OpenRCT"
LABEL org.opencontainers.image.licenses="GPL-3.0-or-later"

COPY --from=builder /out/openrct-proxy /openrct-proxy
EXPOSE 8899
ENTRYPOINT ["/openrct-proxy"]
