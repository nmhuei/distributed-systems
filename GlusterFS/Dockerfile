FROM debian:bookworm-slim
RUN apt-get update -qq && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y -qq --no-install-recommends \
      glusterfs-server glusterfs-client fuse3 attr iproute2 procps python3 ca-certificates && \
    rm -rf /var/lib/apt/lists/*
COPY bench.py /bench.py
CMD ["glusterd", "-N"]
