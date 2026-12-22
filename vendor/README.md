# Player dependencies

The default build compiles these source trees directly with their upstream
CMake rules. A normal build needs no network, submodule checkout or archive
extraction. CMake writes its generated files and static libraries under the
chosen build directory.

| Directory | Source | License |
| --- | --- | --- |
| [SDL3](SDL3/) | [SDL 3.4.22](https://www.libsdl.org/release/SDL3-3.4.22.tar.gz) | [zlib](SDL3/LICENSE.txt) |
| [SDL3_ttf](SDL3_ttf/) | [SDL_ttf 3.2.2](https://www.libsdl.org/projects/SDL_ttf/release/SDL3_ttf-3.2.2.tar.gz) | [zlib](SDL3_ttf/LICENSE.txt) |
| [FreeType](SDL3_ttf/external/freetype/) | 2.13.2, from [SDL_ttf 2.24.0](https://www.libsdl.org/projects/SDL_ttf/release/SDL2_ttf-2.24.0.tar.gz) | [FreeType license](SDL3_ttf/external/freetype/docs/FTL.TXT) |
| [HarfBuzz](SDL3_ttf/external/harfbuzz/) | 8.1.1, from [SDL_ttf 2.24.0](https://www.libsdl.org/projects/SDL_ttf/release/SDL2_ttf-2.24.0.tar.gz) | [Notices](SDL3_ttf/external/harfbuzz/COPYING) |

These are reduced distributions. We kept each included file byte for byte.
Omissions include sample programs and their assets, test data, prebuilt
frameworks, IDE projects, alternate build scripts and some documentation.
The desktop backends, renderer headers, CMake inputs and license texts remain.
The two font libraries stay in the directories SDL_ttf expects.

## Other components

The [PCRecomp runtime](pcrecomp/) is a locally maintained subset based on
[revision a23ba8b](https://github.com/sp00nznet/pcrecomp/tree/a23ba8b9f765946714590b475222050608df9bfa).
We keep its [MIT license](pcrecomp/LICENSE) and maintain changes to the host
services for display, input, sound, files and memory. Review updates to these
files individually. A fresh upstream copy would overwrite engine-specific work.

The [PL_MPEG header](pl_mpeg/pl_mpeg.h) is an unmodified single-file decoder
at [revision ec2011c](https://github.com/phoboslab/pl_mpeg/blob/ec2011c8cfd97fb0db7c7fa3a34929d80712da32/pl_mpeg.h).
Its MIT notice also appears in the player.

## Updating SDL and SDL_ttf

Run `python3 tools/vendor_sources.py vendor` to compare the local files with
the recorded source hashes. This is a maintainer check. The build always
compiles your working tree, including local edits.

To recreate the import, place the three original source releases in a separate
directory and run the following command with a fresh destination.

```sh
python3 tools/vendor_sources.py /tmp/new-vendor --import-from /path/to/archives
```

The importer verifies all three upstream hashes before writing any file. Review
the inclusion rules, notices, generated diff and desktop builds for every
version change. Keep release archives and build products outside this tree.

To reuse the two reviewed font trees, pass `--font-source` with the path to
the existing `SDL3_ttf/external` directory. This option replaces the older
SDL_ttf archive and checks both font libraries before importing.
