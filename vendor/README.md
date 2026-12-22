# Player dependencies

The default build compiles these source trees directly with their upstream
CMake rules. A normal build needs no network, submodule checkout or archive
extraction. CMake writes its generated files and static libraries under the
chosen build directory.

| Directory | Source | License |
| --- | --- | --- |
| [SDL2](SDL2/) | [SDL 2.32.10](https://www.libsdl.org/release/SDL2-2.32.10.tar.gz) | [zlib](SDL2/LICENSE.txt) |
| [SDL2_ttf](SDL2_ttf/) | [SDL_ttf 2.24.0](https://www.libsdl.org/projects/SDL_ttf/release/SDL2_ttf-2.24.0.tar.gz) | [zlib](SDL2_ttf/LICENSE.txt) |
| [FreeType](SDL2_ttf/external/freetype/) | 2.13.2, included in the SDL_ttf release | [FreeType license](SDL2_ttf/external/freetype/docs/FTL.TXT) |
| [HarfBuzz](SDL2_ttf/external/harfbuzz/) | 8.1.1, included in the SDL_ttf release | [Notices](SDL2_ttf/external/harfbuzz/COPYING) |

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

To recreate the import, place the two original source releases in a separate
directory and run the following command with a fresh destination.

```sh
python3 tools/vendor_sources.py /tmp/new-vendor --import-from /path/to/archives
```

The importer verifies both upstream hashes before writing any file. Review
the inclusion rules, notices, generated diff and desktop builds for every
version change. Keep release archives and build products outside this tree.
