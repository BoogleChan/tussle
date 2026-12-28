# libwebp (decoder only)

libwebp 1.5.0, from https://github.com/webmproject/libwebp (tag v1.5.0; the archive's SHA-256:
668c9aba45565e24c27e17f7aaf7060a399f7f31dba6c97a044e1feacb930f37), unchanged. Only what its decoder needs: the files
its own `makefile.unix` lists as `DEC_OBJS`, `DSP_DEC_OBJS` and `UTILS_DEC_OBJS`, and the headers of `src/dec`,
`src/dsp`, `src/utils` and `src/webp`, and of `src/enc` (some of the decoder's headers include them; no encoder source). BSD 3-clause (`COPYING`), with Google's patent grant (`PATENTS`).

Used by `runtime/cosmetics/webp_file.*`: the thumbnails SSBM Nucleus shows for its stage skins and effects
(`docs/nucleus-downloads-2026-12-27.md`). Built as `port_webp` (`CMakeLists.txt`), plain C, with `-Ithird_party/libwebp`.
