#!/usr/bin/env bash
set -euo pipefail

docker info >/dev/null 2>&1 || export DOCKER_HOST=unix:///var/run/docker.sock
NET=gluster-net
NODES=(gfs1 gfs2 gfs3 gfs4 gfs5 gfs6)
CLIENT=gfs-client

cleanup() {
    docker rm -f "$CLIENT" "${NODES[@]}" >/dev/null 2>&1 || true
    for n in "${NODES[@]}"; do
        docker volume rm -f "vol-$n" >/dev/null 2>&1 || true
    done
    docker network rm "$NET" >/dev/null 2>&1 || true
}

start_cluster() {
    cleanup
    docker network create "$NET" >/dev/null
    for n in "${NODES[@]}"; do
        docker volume create "vol-$n" >/dev/null
        docker run -d --name "$n" --hostname "$n" --network "$NET" \
            --privileged -v "vol-$n:/bricks" gluster-lab >/dev/null
    done
    docker run -d --name "$CLIENT" --hostname "$CLIENT" --network "$NET" \
        --privileged --device /dev/fuse gluster-lab sleep infinity >/dev/null
    for n in "${NODES[@]}"; do
        tries=0
        until docker exec "$n" gluster pool list >/dev/null 2>&1; do
            tries=$((tries + 1))
            if [ "$tries" -ge 60 ]; then
                echo "Timeout waiting for glusterd on $n" >&2
                exit 1
            fi
            sleep 0.5
        done
    done
    for n in gfs2 gfs3 gfs4 gfs5 gfs6; do
        docker exec gfs1 gluster peer probe "$n" >/dev/null
    done
    tries=0
    until [ "$(docker exec gfs1 gluster pool list | grep -c Connected)" -eq 6 ]; do
        tries=$((tries + 1))
        if [ "$tries" -ge 60 ]; then
            echo "Timeout waiting for 6 connected peers" >&2
            exit 1
        fi
        sleep 0.5
    done
    for n in "${NODES[@]}"; do
        docker exec "$n" mkdir -p /bricks/demo /bricks/b1 /bricks/b2 /bricks/b4 /bricks/b6
    done
    docker exec "$CLIENT" mkdir -p /mnt/gluster
    docker exec gfs1 gluster volume create gv0 replica 2 transport tcp \
        gfs1:/bricks/demo gfs2:/bricks/demo gfs3:/bricks/demo gfs4:/bricks/demo force >/dev/null
    docker exec gfs1 gluster volume create gv1 transport tcp \
        gfs1:/bricks/b1 force >/dev/null
    docker exec gfs1 gluster volume create gv2 replica 2 transport tcp \
        gfs1:/bricks/b2 gfs2:/bricks/b2 force >/dev/null
    docker exec gfs1 gluster volume create gv4 replica 2 transport tcp \
        gfs1:/bricks/b4 gfs2:/bricks/b4 gfs3:/bricks/b4 gfs4:/bricks/b4 force >/dev/null
    docker exec gfs1 gluster volume create gv6 replica 2 transport tcp \
        gfs1:/bricks/b6 gfs2:/bricks/b6 gfs3:/bricks/b6 gfs4:/bricks/b6 gfs5:/bricks/b6 gfs6:/bricks/b6 force >/dev/null
    for v in gv0 gv1 gv2 gv4 gv6; do
        docker exec gfs1 gluster volume start "$v" >/dev/null
    done
}

run_bench() {
    docker exec "$CLIENT" umount /mnt/gluster >/dev/null 2>&1 || true
    docker exec "$CLIENT" mount -t glusterfs gfs1:/gv0 /mnt/gluster
    docker exec "$CLIENT" sh -c 'for i in $(seq 1 8); do echo "data-$i" > /mnt/gluster/file$i.txt; done'
    for n in gfs1 gfs2 gfs3 gfs4; do
        printf '%s: %s\n' "$n" "$(docker exec "$n" ls /bricks/demo | tr '\n' ' ')"
    done
    docker exec "$CLIENT" umount /mnt/gluster
    for v in gv1 gv2 gv4 gv6; do
        docker exec "$CLIENT" python3 /bench.py "$v" 400 6 128 5
    done
    for v in gv1 gv2 gv4 gv6; do
        docker exec "$CLIENT" python3 /bench.py "$v" 400 0 0 5 --fsync
    done
}

case "${1:-}" in
    up) start_cluster ;;
    bench) run_bench ;;
    down) cleanup ;;
    *) echo "Usage: $0 {up|bench|down}" >&2; exit 1 ;;
esac
