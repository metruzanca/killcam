# Build and run the Killcam Blood share proxy.
# Build context is the repository root:
#   docker build -f packages/share-proxy/Dockerfile .
FROM debian:trixie-slim AS build

ARG BLOOD_VERSION=0.0.25
RUN apt-get update \
    && apt-get install -y --no-install-recommends ca-certificates clang curl git libc6-dev \
    && rm -rf /var/lib/apt/lists/*

RUN set -eu; \
    base="https://github.com/anomalyco/blood/releases/download/v${BLOOD_VERSION}"; \
    archive="blood-${BLOOD_VERSION}-linux-x86_64.tar.gz"; \
    curl -fsSL "$base/$archive" -o "/tmp/$archive"; \
    curl -fsSL "$base/SHA256SUMS.txt" -o /tmp/SHA256SUMS.txt; \
    (cd /tmp && grep "  $archive\$" SHA256SUMS.txt > archive.sha256 && sha256sum -c archive.sha256); \
    mkdir -p /opt/blood; \
    tar -xzf "/tmp/$archive" -C /opt/blood; \
    rm -f "/tmp/$archive" /tmp/SHA256SUMS.txt /tmp/archive.sha256
ENV PATH=/opt/blood:$PATH

WORKDIR /src
COPY packages/share-proxy/main.blood ./main.blood
COPY packages/share-proxy/package.docker ./package.blood
RUN blood pkg lock \
    && blood build share_proxy.main -o share-proxy

FROM debian:bookworm-slim

RUN apt-get update \
    && apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/* \
    && useradd --system --uid 10001 --no-create-home app
COPY --from=build /src/share-proxy /usr/local/bin/share-proxy
USER app
ENV PORT=8080
EXPOSE 8080
CMD ["/usr/local/bin/share-proxy"]
