FROM ubuntu:24.04 AS builder

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    ninja-build \
    libboost-dev \
    libgtest-dev \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY CMakeLists.txt CMakePresets.json ./
COPY include/ include/
COPY src/ src/
COPY tools/ tools/
COPY tests/ tests/
COPY bench/ bench/

RUN cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DMICROEXCHANGE_BUILD_TESTS=OFF && \
    cmake --build build --target microexchange_node microexchange_replay

FROM ubuntu:24.04 AS runtime

RUN useradd --system --uid 10001 --create-home microexchange && \
    mkdir -p /var/lib/microexchange/wal && \
    chown -R microexchange:microexchange /var/lib/microexchange

COPY --from=builder /src/build/microexchange_node /usr/local/bin/microexchange_node
COPY --from=builder /src/build/microexchange_replay /usr/local/bin/microexchange_replay

USER microexchange
WORKDIR /var/lib/microexchange

ENV MICROEXCHANGE_WAL_DIR=/var/lib/microexchange/wal
ENV MICROEXCHANGE_PORT=8080

EXPOSE 8080
ENTRYPOINT ["/usr/local/bin/microexchange_node"]
