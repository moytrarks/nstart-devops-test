FROM gcc:12-bookworm AS builder

WORKDIR /build

RUN apt-get update && \
    apt-get install -y --no-install-recommends cmake && \
    rm -rf /var/lib/apt/lists/*

COPY CMakeLists.txt .
COPY src/ ./src/

RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build --config Release

FROM debian:bookworm-slim

WORKDIR /app

RUN groupadd -r appuser && \
    useradd -r -g appuser -s /sbin/nologin appuser

COPY --from=builder /build/build/test-service /app/test-service

RUN chown -R appuser:appuser /app

USER appuser

EXPOSE 8080

HEALTHCHECK --interval=30s --timeout=3s --start-period=5s --retries=3 \
    CMD test -f /app/test-service || exit 1

ENTRYPOINT ["/app/test-service"]
CMD ["8080"]
