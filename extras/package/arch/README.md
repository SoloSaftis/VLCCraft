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
binutils. Start in the native build directory. Set `src` to the source checkout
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
if [[ ! -x "$stage/bin/hakone-addon-worker" || ! -s "$stage/share/vlc/addons/reference/episodes/dist/addon.wasm" ]]; then
    qt="$src/modules/gui/qt"
    CARGO_TARGET_DIR="$work/worker" cargo build --locked --release --manifest-path "$qt/addons/worker/Cargo.toml"
    install -m755 "$work/worker/release/hakone-addon-worker" "$stage/bin/"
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
cp "$src/extras/package/arch/PKGBUILD" .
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
