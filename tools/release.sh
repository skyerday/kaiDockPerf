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
for d in backend hook ui; do    # ui carries hook/build/subsdk: build hook first
  docker run --rm --user "$(id -u):$(id -g)" -v "$root":/work -w /work "$image" \
    make -C "$d" DEVKITPRO=/opt/devkitpro VERSION="$version"
done
sh tests/run.sh

out=$root/dist
stage=$out/kaiDockPerf-$version
rm -rf "$stage" "$stage.zip"
mkdir -p "$stage/sd/kaihen/plugins/dockperf" "$stage/sd/switch" "$stage/module"
# Each plugin in a folder of its name, with an optional toolbox.json.
cp backend/build/dockperf.nso "$stage/sd/kaihen/plugins/dockperf/"
cp backend/toolbox.json "$stage/sd/kaihen/plugins/dockperf/"
cp ui/build/dockperf-ui.nro "$stage/sd/switch/"
# Not under sd/: copied over kaiHEN's attach module it would replace it without keeping it.
# The frontend installs it and keeps kaiHEN's; this copy is for installing by hand.
cp hook/build/subsdk "$stage/module/"
cp README.md LICENSE "$stage/"
cat > "$stage/INSTALL.txt" <<EOF
kaiDockPerf $version

Copy the contents of sd/ to the root of the SD card:
  sd/kaihen/plugins/dockperf/       backend plugin (dockperf.nso, toolbox.json)
  sd/switch/dockperf-ui.nro        frontend, started from hbmenu

Then open DockPerf from hbmenu and use "Module and whitelist" to install the in-game module.
module/subsdk is the same module, for installing by hand: see README.md, "Install".

Needs kaiHEN 1.0.0 or later (built against it; not yet tested on the console), with
[modules] attach = 0 in sdmc:/kaihen/config/kaihen.ini: kaiHEN's default is 1, and then every
game loads the module. Updating from an earlier kaiHEN: see README.md, "Updating from an
earlier kaiHEN"; install the module again, and remove sdmc:/kaihen/plugins/dockperf.nso if it is still there (kaiHEN moves
it into plugins/dockperf/ at boot, replacing the new one).

Read the disclaimer in README.md first.
EOF
(cd "$out" && rm -f "kaiDockPerf-$version.zip" && \
  zip -qr "kaiDockPerf-$version.zip" "kaiDockPerf-$version")
echo "$out/kaiDockPerf-$version.zip"
