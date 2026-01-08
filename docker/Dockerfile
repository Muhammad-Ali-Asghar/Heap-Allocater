FROM ubuntu:22.04

LABEL maintainer="Heap Allocator"
LABEL description="LLAMA-inspired lifetime-aware heap allocator"

# Install build dependencies
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    python3 \
    python3-pip \
    gdb \
    && rm -rf /var/lib/apt/lists/*

# Install Python dependencies for plotting
RUN pip3 install --no-cache-dir matplotlib pandas numpy

# Set working directory
WORKDIR /allocator

# Copy source files
COPY include/ include/
COPY src/ src/
COPY tests/ tests/
COPY CMakeLists.txt .
COPY run_bench.sh .

# Build
RUN mkdir -p build && cd build && cmake .. && make -j$(nproc)

# Create output directory for results
RUN mkdir -p /output

# Environment variables
ENV AG_STATS_FILE=/output/ag_stats.json
ENV LD_LIBRARY_PATH=/allocator/build

# Entrypoint script
COPY docker/entrypoint.sh /entrypoint.sh
RUN chmod +x /entrypoint.sh

ENTRYPOINT ["/entrypoint.sh"]
CMD ["bench"]
