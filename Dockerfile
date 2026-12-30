FROM debian:bookworm-slim AS build

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential cmake ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release \
    && cmake --build build -j \
    && ctest --test-dir build --output-on-failure

FROM debian:bookworm-slim
RUN apt-get update && apt-get install -y --no-install-recommends ca-certificates \
    && rm -rf /var/lib/apt/lists/*
COPY --from=build /src/build/mdfs-master /usr/local/bin/mdfs-master
COPY --from=build /src/build/mdfs-datanode /usr/local/bin/mdfs-datanode
COPY --from=build /src/build/mdfs /usr/local/bin/mdfs
COPY --from=build /src/build/benchmarks/mdfs-bench /usr/local/bin/mdfs-bench
WORKDIR /data
EXPOSE 9000 9100
CMD ["mdfs-master", "--host", "0.0.0.0", "--port", "9000", "--data", "/data/master"]
