# Local Arch and CachyOS packaging

Use this workflow with a trusted native x86-64 build on the same system that
compiled it. It produces a tar archive and an optional pacman package. Neither
step installs software, updates the system or changes the active player.

**Keep these artifacts local.** The bundled libraries can target a specific CPU
generation. The package records the build machine's library providers, and
compiled configuration strings, Lua debug metadata and makepkg records may
contain local paths. For distribution, use a clean CI build with a neutral
prefix and appropriate CPU baseline, review source and license obligations,
test on a clean target and sign the result separately.

## Stage the player

Use a normal user account with Arch build tools, Bash, curl, pacman, bsdtar and
binutils, pkgconf, libbluray, gcc, amf-headers and SPDX license texts. Start in the native build directory. Set `src` to the source checkout
and `prefix` to the absolute prefix used by configure. Use fresh directories.

```bash
src=/path/to/VLCCraft
prefix=/path/to/configured/prefix
work=$(mktemp -d)
runtime="$src/extras/package/arch/runtime.sh"
"$runtime" fetch "$work/deps"
export PATH="$work/deps/usr/bin:$PATH"
export LD_LIBRARY_PATH="$work/deps/usr/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export LIBRARY_PATH="$work/deps/usr/lib${LIBRARY_PATH:+:$LIBRARY_PATH}"
make install DESTDIR="$work/stage"
stage="$work/stage$prefix"
CARGO_TARGET_DIR="$work/episodes" cargo build --release --locked \
    --manifest-path "$src/modules/access/bluray-episodes/Cargo.toml"
install -m755 "$work/episodes/release/vlccraft-bluray-episodes" "$stage/libexec/vlc/"
# When the native build omits the optional file Episodes panel, stage it too.
if [[ ! -x "$stage/bin/vlccraft-addon-worker" || ! -s "$stage/share/vlc/addons/reference/episodes/dist/addon.wasm" ]]; then
    qt="$src/modules/gui/qt"
    CARGO_TARGET_DIR="$work/worker" cargo build --locked --release --manifest-path "$qt/addons/worker/Cargo.toml"
    install -m755 "$work/worker/release/vlccraft-addon-worker" "$stage/bin/"
    python3 "$qt/scripts/build-bundled-addon.py" build --cargo "$(command -v cargo)" \
        --package "$src/contrib-addons/episodes" --output "$work/bundled/episodes" \
        --target-dir "$work/wasm" --stamp "$work/bundled/episodes.stamp"
    python3 "$qt/scripts/build-bundled-addon.py" install --staged "$work/bundled" \
        --destination "$stage/share/vlc/addons/reference" episodes
fi
(cd "$src/extras/mcp" && npm ci --ignore-scripts && npm run build)
cp -a "$src/extras/mcp/dist" "$stage/mcp"
"$runtime" bundle "$stage" "$work/deps"
```

`fetch` uses the existing pacman sync database, verifies each archive against
its SHA-256 entry and extracts the files privately. It also provides patchelf.
If a mirror no longer has a matching archive, stop and resolve the repository
mismatch before retrying. The dependencies must match the versions used to
compile the plugins. Bundling copies selected SONAMEs, license files and a
package manifest, then checks dynamic library resolution. It cannot enable
plugins omitted at compile time. A stage that already contains the matching
libraries can skip bundling with patchelf available on PATH.

## Make and verify the archive

```bash
mkdir "$work/out"
cd "$work/out"
"$src/extras/package/vlccraft-linux.sh" "$stage"
sha256sum -c vlccraft-linux-x86_64.tar.gz.sha256
```

The script strips the temporary copy, removes ELF runtime search paths with
patchelf, audits the resulting files and writes the archive and checksum.
The launcher sets the private library and VLC paths. The archive leaves
graphics drivers, Qt and system codecs on the host. Keep the archive and its
checksum together. The checksum detects accidental changes, so establish
provenance separately before using `ldd` or running the contents.

## Build and inspect the pacman package

```bash
cp "$src/extras/package/arch/PKGBUILD" "$src/extras/package/arch/vlccraft.install" .
makepkg --noconfirm
mkdir checked
bsdtar -C checked -xf vlccraft-*.pkg.tar.zst
"$runtime" audit "$PWD/checked/opt/vlccraft"
mapfile -t deps < <(awk '$1 == "depend" {print $3}' checked/.PKGINFO)
pacman -T "${deps[@]}"
desktop-file-validate checked/usr/share/applications/vlccraft.desktop
```

The last command uses desktop-file-utils. A successful `pacman -T` prints
nothing. The recipe uses the sidecar checksum, installs the private tree
under `/opt/vlccraft` in the package, and includes a launcher symlink and a
desktop entry. Review `pkgver` and increment `pkgrel` for local revisions.
Older archives with absolute ELF runtime search paths require patchelf during
`prepare()`. Use a new output directory for every build.

The dependency list in the finished package is generated from actual shared
library resolution, including transitive libraries. Missing or unowned
system libraries fail the build. This check cannot verify optional runtime
tools, hardware acceleration, CPU compatibility or playback. Static packaging
linters may flag the generated checksum, the private layout and transitive
dependencies. Review hardening findings such as missing full RELRO at native
link time.

## Optical discs and HDMI diagnostics

The pacman package requires libbluray and libaacs. The latter is loaded at runtime, so the packaging step preserves explicitly declared dependencies alongside those found by ldd. Pacman installs the library through the configured repositories. The archive includes the matching native libraries for local use. No disc credentials ship with either artifact. An encrypted disc still needs a supported drive and compatible access configuration. Some titles also use BD+.

See [HDMI and receiver diagnostics](../../../doc/hdmi-audio.md) for optional CEC and network tools.


## Mandatory BD-J runtime

The Linux archive builder calls `arch/bdj.sh` to stage OpenJDK 21, its
configuration and notices, the native libbluray shared object and both
version-matched Java archives. The builder verifies the distribution JRE
against the local pacman sync database. For an offline build, set
`VLCCRAFT_JRE_PACKAGE` to the absolute path of that same package.
Set `VLCCRAFT_DISC_PACKAGES` to the directory containing the matching
`libaacs.pkg` and `libbdplus.pkg` distribution packages for offline builds.
Missing
or mismatched inputs stop packaging. The JRE uses the system trust store
from ca-certificates-utils. Keep the runtime current by rebuilding after
OpenJDK or libbluray updates.

The launcher sets JAVA_HOME and LIBBLURAY_CP for its own process tree.
No global Java environment or system default is changed. Run the extracted
launcher with `--version` and check `jre/bin/java --list-modules` for
java.desktop. With an accessible test disc, check menu playback and
direct movie playback separately. BD-J detection alone does not prove
an authored menu rendered. AACS errors occur before either path can
decode a protected title.

## GPU frame checks

The package includes the AMD bridge built with Arch amf-headers and
the LiveActionSR networks. The AMF runtime must be installed separately
and visible to the dynamic loader. An existing user-local bridge takes
precedence over the packaged one. Restart after changing runtimes.

The pacman hook tests the packaged bridges as an unprivileged account
during installation and upgrades. The result is informational. Driver
access may differ under a desktop session. The Qt player checks again
in the background on each AI enable, each launch with an enabled AI
source and when switching to Automatic while AI is on. A missing bridge,
timeout or failed test leaves that vendor option hidden. Each bridge
gets up to 15 seconds. No test reads media or writes hardware markers.

Run `/opt/vlccraft/libexec/vlc/videosr/probe.py` in your session for the
current result. 0 means neither vendor passed, 1 AMD, 2 NVIDIA and 3 both.
Automatic uses LiveActionSR. Disc menus and cropped frames use standard
scaling. A passed frame check does not guarantee real-time performance.

### Experimental NVIDIA Linux VFX integration

NVIDIA documents the [VSR filter](https://docs.nvidia.com/maxine/vfx/latest/Filters/VideoSuperResolution.html)
and [Linux SDK requirements](https://docs.nvidia.com/maxine/vfx/latest/LinuxVFXSDK/GetStartedonLinux.html)
for server use. Desktop Arch deployments are unsupported by NVIDIA.
This integration is unverified on physical NVIDIA hardware. It enhances
luma and keeps source chroma. The package contains bridge source only
unless built against the SDK. It contains no NVIDIA runtime or models.

With the Linux VFX SDK, its VSR feature and compatible driver installed,
make the SDK runtime libraries available to the system loader. Set
`NVVFX_INCLUDE` and `NVVFX_LIB` to the SDK include and library directories.
Run `/opt/vlccraft/libexec/vlc/videosr/install-nvidia-videosr.sh` as
the player user to compile and validate a local bridge. Setting these
variables at package build time stages the binary for target-side tests.
