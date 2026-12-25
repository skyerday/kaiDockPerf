#!/bin/sh
# Builds the image the parts are built in: ounce-devkit (BASE, default ounce-devkit:latest) with
# libkaihen installed from third_party/kaihen. The plugin links -lkaihen_plugin and includes the
# checkout's headers, so the installed runtime must be the checkout's (PluginService's layout
# changes between versions). Run from anywhere:
#   sh tools/devkit-image.sh [tag]          # tag defaults to ounce-devkit:dockperf
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
tag=${1:-ounce-devkit:dockperf}
base=${BASE:-ounce-devkit:latest}
ctx=$(mktemp -d)
trap 'rm -rf "$ctx"' EXIT
git -C "$root/third_party/kaihen" archive HEAD libkaihen | tar -x -C "$ctx"
cat > "$ctx/Dockerfile" <<DOCKERFILE
FROM $base
COPY libkaihen /tmp/libkaihen
USER root
RUN make -C /tmp/libkaihen -j"\$(nproc)" install && rm -rf /tmp/libkaihen
DOCKERFILE
docker build -t "$tag" "$ctx"
echo "$tag: $base + libkaihen $(git -C "$root/third_party/kaihen" describe --tags --always)"
