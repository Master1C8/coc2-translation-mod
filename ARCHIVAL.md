# Source-only archival

## CoC2 0.11.4 recovery

The unpublished GitHub draft `recovery-0.11.4-2501502` retains the original
Windows and macOS ZIPs, compact build and QA evidence, and their checksums.
Both installers were built from
`25015020c825d6326b855d1a751fc6ea3ba1a0ca`.
With authenticated access to the draft, recover the exact originals into a
fresh directory:

```sh
mkdir recovery-0.11.4
gh release download recovery-0.11.4-2501502 \
  --repo Master1C8/coc2-translation-mod --dir recovery-0.11.4
(cd recovery-0.11.4 && shasum -a 256 -c ARCHIVAL-SHA256SUMS)
```

| Asset | SHA-256 |
| --- | --- |
| `CoC2-Translator-Windows-0.11.4.zip` | `051dbdc2273593c60bb4f8c27aaff45e4d8e4da1c6300257f26bbf4c6aea4610` |
| `CoC2-Translator-macOS-0.11.4.zip` | `791b921a012c44911ba22e2787fed7701e04e478b16481b106a2ebddea58d074` |
| `CoC2-0.11.4-2501502-evidence.zip` | `a04e6d6969212cb8554f26c7a632b699a6bd4dd89083fe686bf979acd0b83641` |

On 2026-12-02, all three assets passed a fresh authenticated download and hash
check. The normal build also passed from exported Git source, with a fresh
Python environment and generated directories and the pinned Swift and SDK.
Both package checks, the Python suite and browser smoke passed. The rebuild
launched no game. Historical Windows main-menu and macOS credits-detail
reviews passed, and the full macOS main-menu review is still pending. Preserve
the pending review and its inputs. The published 0.11.3 release remains the
public download.

## Original recovery and development inputs

Canonical source, game-specific manifest/adapter, editable app icons/assets,
licenses, source tests and locked development dependency metadata are retained.
No game copy, static translation pack, provider key or player save is required to
edit and rebuild this realtime translator. Runtime/user data are outside cleanup.

## Restore and normal build

Follow [the verified toolchain recipe](docs/BUILD_TOOLCHAIN.md) and
`build-toolchain.json`: official Swift6.3.2 + macOS26.5 SDK, Python3.14.6/uv.lock,
Node22.x and MinGW-w64. Both platform builds passed from fresh generated/dependency
directories on2026-11-03; the former Intel link blocker was resolved without changing
app code, minimum OS support or runtime compatibility flags. Both universal slices
declare macOS12.0; strict ad hoc signing, Windows PE, ZIP/hash/content checks and
existing full source/browser test suites passed. No new game/provider/runtime or
visual acceptance is claimed.

Current accepted installers and compact publication evidence remain in
`release-0.11.3-4d91998d8172` in `Master1C8/coc2-translation-mod`. Authenticated cold download and complete
archive checks passed against existing published hashes. No new verification
build was uploaded or published. Git clone restores all editable icons and code;
only standard development tools/runtime distributions are downloaded separately.

After verified restoration/build, installed environments, old and fresh .build
caches, previous/current local distribution copies and temporary review intermediates
are retired. Keep the canonical source checkout and normal Git history. Repository
visibility/history remain unchanged and it stays writable for future fixes.
