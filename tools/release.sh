#!/bin/sh
# Builds the three parts in the ounce-devkit image, runs the host checks and packs a release zip
# laid out as the SD card is. Run from anywhere:
#   sh tools/release.sh [version]          # version defaults to the git description
# Needs Docker, the ounce-devkit:dockperf image (sh tools/devkit-image.sh; see README.md, "Build") and a
# host C compiler.
set -e
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root"
version=${1:-$(git describe --tags --always --dirty)}
version=${version#v}
image=${DEVKIT_IMAGE:-ounce-devkit:dockperf}

rm -rf backend/build hook/build ui/build    # a clean build, and the version in the nacp
for d in backend hook ui; do
  docker run --rm --user "$(id -u):$(id -g)" -v "$root":/work -w /work "$image" \
    make -C "$d" DEVKITPRO=/opt/devkitpro VERSION="$version"
done
sh tests/run.sh

out=$root/dist
stage=$out/kaiDockPerf-$version
rm -rf "$stage" "$stage.zip"
mkdir -p "$stage/sd/kaihen/plugins/dockperf" "$stage/sd/switch"
# Each plugin in a folder of its name, with an optional toolbox.json. DockPerf's also has the in-game
# module, core.nso, which the backend has kaiHEN add to games.
cp backend/build/dockperf.nso "$stage/sd/kaihen/plugins/dockperf/"
cp backend/toolbox.json "$stage/sd/kaihen/plugins/dockperf/"
cp hook/build/core.nso "$stage/sd/kaihen/plugins/dockperf/"
cp ui/build/dockperf-ui.nro "$stage/sd/switch/"
cp README.md LICENSE "$stage/"
cat > "$stage/INSTALL.txt" <<EOF
kaiDockPerf $version

Copy the contents of sd/ to the root of the SD card:
  sd/kaihen/plugins/dockperf/       backend plugin and in-game module (dockperf.nso, core.nso, toolbox.json)
  sd/switch/dockperf-ui.nro        frontend, started from hbmenu

Reboot and start Kaihen, then open DockPerf from hbmenu and set your games to
"docked" on the Games page: see README.md, "First use".

Needs kaiHEN 1.0.0 or later. kaihen.ini needs nothing for DockPerf. If a game other than
Civilization VII starts your Kaihen, first exclude it on the Module page.

Updating from DockPerf 0.4.0 or earlier: choose Restore on the Module page once, to put kaiHEN's own
attach module back, and only then take the whitelist out of kaihen.ini. See README.md,
"Migrating to 0.5.0".

Read the disclaimer in README.md first.
EOF
(cd "$out" && rm -f "kaiDockPerf-$version.zip" && \
  zip -qr "kaiDockPerf-$version.zip" "kaiDockPerf-$version")
echo "$out/kaiDockPerf-$version.zip"
