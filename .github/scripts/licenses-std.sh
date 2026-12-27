#!/bin/sh
# Copies the licenses of the works that the standard plugins include or link into a folder,
# and prints a line for each, for the folder's README.txt. OpenECS's release and OpenECS-std's ship them. The works that the core links too, such as
# SDL, have the same files and lines as in package.sh.
set -eu

folder="$1"
std=std/dependencies

cp $std/SDL/LICENSE.txt "$folder/SDL.txt"
cp $std/SDL_ttf/LICENSE.txt "$folder/SDL_ttf.txt"
cp $std/SDL_ttf/external/freetype/docs/FTL.TXT "$folder/FreeType.txt"
cp $std/SDL_ttf/external/harfbuzz/COPYING "$folder/HarfBuzz.txt"
cp $std/SDL_ttf/external/plutosvg/LICENSE "$folder/PlutoSVG.txt"
cp $std/SDL_ttf/external/plutovg/LICENSE "$folder/PlutoVG.txt"
cp $std/stb/LICENSE "$folder/stb.txt"
cp $std/SDL_net/LICENSE.txt "$folder/SDL_net.txt"
cp $std/nanosvg/LICENSE.txt "$folder/nanosvg.txt"
cp $std/dr_libs/LICENSE "$folder/dr_libs.txt"
cp $std/cgltf/LICENSE "$folder/cgltf.txt"
cp $std/cglm/LICENSE "$folder/cglm.txt"
cp $std/glslang/LICENSE.txt "$folder/glslang.txt"
cp $std/SPIRV-Cross/LICENSE "$folder/SPIRV-Cross.txt"
cp $std/curl/COPYING "$folder/curl.txt"
cp $std/mbedtls/LICENSE "$folder/mbedTLS.txt"
cp $std/nghttp2/COPYING "$folder/nghttp2.txt"
cp $std/zlib/LICENSE "$folder/zlib.txt"
cp $std/zstd/LICENSE "$folder/zstd.txt"
cp $std/yyjson/LICENSE "$folder/yyjson.txt"
cp $std/tomlc17/LICENSE "$folder/tomlc17.txt"
cp $std/xxHash/LICENSE "$folder/xxHash.txt"
cp $std/pcre2/LICENCE.md "$folder/PCRE2.txt"
cp $std/md4c/LICENSE.md "$folder/md4c.txt"
cp $std/tree-sitter/LICENSE "$folder/tree-sitter.txt"
cp $std/tree-sitter-c/LICENSE "$folder/tree-sitter-c.txt"
cp $std/tree-sitter-lua/LICENSE.md "$folder/tree-sitter-lua.txt"
cp $std/tree-sitter-json/LICENSE "$folder/tree-sitter-json.txt"
cp $std/tree-sitter-glsl/LICENSE "$folder/tree-sitter-glsl.txt"
# pl_mpeg is one header, whose first lines name its license and its author
sed -n '2,5p' $std/pl_mpeg/pl_mpeg.h > "$folder/pl_mpeg.txt"

cat << NOTICE
SDL, SDL_ttf: zlib license
FreeType: FreeType License. Portions of this software are copyright (c) The FreeType Project (www.freetype.org). All rights reserved.
HarfBuzz: MIT license
PlutoSVG, PlutoVG: MIT license
stb (stb_ds, stb_image, stb_vorbis): MIT license or public domain
SDL_net: zlib license
nanosvg: zlib license
dr_libs (dr_wav, dr_mp3, dr_flac): MIT No Attribution license or public domain
cgltf: MIT license
cglm: MIT license
glslang: BSD 3-Clause license, with parts under the MIT and Apache 2.0 licenses; its parser is Bison output under the Bison exception
SPIRV-Cross: Apache License 2.0
curl (libcurl): curl license, derived from the MIT license
Mbed TLS: Apache License 2.0, chosen of its Apache 2.0 or GPL 2.0 licenses
nghttp2: MIT license
zlib, with its minizip: zlib license
zstd: BSD license, chosen of its BSD or GPL 2.0 licenses
yyjson: MIT license
tomlc17: MIT license
xxHash: BSD 2-Clause license
SQLite: public domain
PCRE2: BSD 3-Clause license, with its exception for binary copies
md4c: MIT license
tree-sitter, with its grammars of C, Lua, JSON and GLSL: MIT license
pl_mpeg: MIT license
NOTICE
