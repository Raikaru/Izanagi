# Golden movies

## Clean-room format and licence record

Inputs: public format facts from [MultimediaWiki USM](https://wiki.multimedia.cx/index.php/USM), [donmai's chunk description](https://listed.to/@donmai/24921/criware-s-usm-format-part-1), [IVF framing](https://wiki.multimedia.cx/index.php/IVF), and measurements of the owner's Steam build 10836033. No executable, disassembly or GoldenRE notes are inputs. Descriptions are not copied implementation code.

USM chunks have a four-byte identifier and big-endian u32 length excluding those eight bytes. The following 24-byte payload header has its payload offset at byte 1, big-endian padding length at bytes 2..3, channel at byte 4, type at byte 7, timestamp at bytes 8..11 and timebase at bytes 12..15. All extents must fit before subtraction. Types are data=0, header=1, section-end=2 and seek=3. CRID is the directory, @SFV video, @SFA audio. Header payloads are ordinary @UTF tables. The channel namespaces of video and audio are independent.

Measured: 38 objects, 1,326,857,216 bytes, no trailing bytes; 116,536 video data chunks, 182,466 channel-0 audio chunks, 182,280 channel-1 audio chunks. Every movie has one video header and two audio headers. All video headers have mpeg_codec=9; elementary data begins with a 32-byte DKIF/VP90 IVF header. Each video chunk contains exactly one little-endian IVF frame record (u32 length, u64 timestamp, encoded frame), with the IVF header additionally present on the first chunk. Every audio header has audio_codec=4, 48 kHz stereo HCA. There are no subtitle chunks in the measured corpus. Audio tracks remain distinct; they must not be mixed together. No claim about unseen subtitle or encryption formats is made.

Native qualification additionally validates all 76 reassembled movie HCA streams, including header CRC/framing: every cipher type is zero. P4CT001 decodes all 1,614 video frames and 2,584,889 audio sample frames (53.851854167 s, signed-16 RMS 3243.727492632). Its decoder reports colour matrix 6 (SMPTE170M/BT.601) and limited range, despite its HD dimensions. Explicit stream metadata wins; the owner-approved BT.709 default applies only to unspecified HD colour metadata. No encrypted-real-movie decode or listening audition is claimed.

Video uses FFmpeg 7.1.1's native `vp9` decoder, LGPL-2.1-or-later. This is the only new enabled codec; `mpeg2video`, `adpcm_adx` and M8d's `hca` stay enabled. No external codec library, avformat, demuxer, GPL, nonfree or version3 option is enabled. FFmpeg's internal VP9 dependencies are selected by configure, not another third-party library. The existing dynamically linked avcodec/avutil/swscale licence notices, shared-library replacement and corresponding-source packaging obligations apply. Audio uses M8d's HCA/ADX decoders; keys may only come from private `golden.hca_key`, never executable-derived constants.

The inherited M8d LGPL patch `ci/ffmpeg-7.1.1-hca-window-alignment.patch` gives the HCA window 32-byte alignment for SIMD without changing coefficients or arithmetic. Recipes compare a byte-exact installed patch sentinel, so existing caches rebuild after the patch changes. Shipping source bundles retain the `ci/<platform>/build_deps.sh` plus sibling `ci/patch` hierarchy. The USM derivative copies both inputs from its committed recipe; no SIMD disable is used.

Synthetic framing vectors must precede the native demuxer: truncated headers, length beyond input, offset before the payload header, padding exceeding length, absent/duplicate headers, wrong stream channel, and an IVF length inconsistent with its chunk are errors. A complete valid sequence consists of CRID header, video/audio headers, optional seek/end sections, and interleaved stream chunks. EOF is distinct from corruption. Unknown chunks cannot silently become successful playback.

The initial scan reads chunk headers, UTF metadata and IVF framing prefixes, not complete encoded stream bodies. Audio extraction reads only the selected channel directly into its one required contiguous compressed buffer. Video iteration reads only video bodies into a geometrically grown padded packet buffer; unrelated channels and metadata are skipped. This avoids loading/copying all video data again during census setup and audio reassembly.

## Player seam

Only Golden mode opens USM. The existing MWPLY handle, startup phase, frame numbering, loop release and task skip/destroy calls are retained; the PS2 SFD/MPEG-2/ADX route is separate. The VFS movie basename resolves under `data/movie/`, preferring an existing English `_E.usm` variant. `[golden] movie_audio_track=0` selects an embedded audio channel; other measured channels can be selected explicitly. Channel numbers are not claimed to identify a language without a separate language measurement.

Audio uses M8d's decoders, with the USM stream's sample count authoritative (codec guard samples are cropped). Playback waits for the first video picture before publishing an audio stream. Movie restart gets a fresh audio identity; skip/destroy releases its decoder and cuts the old mixer ring rather than draining it over the next scene.

Golden audio uses a per-instance opaque token, not the reusable guest player address. Every format/pull/progress callback validates that token under the audio lock. A callback already in flight when skip/restart replaces the player cannot decode or advance the replacement's clock.

Decoder construction and its filesystem reads happen before publication and outside the audio lock, so loading a movie cannot hold up unrelated mixer work.

The guest movie task has a fixed `0x118000`-byte image allocation and creates 640×448 or 640×368 rasters with PS2 power-of-two UVs. Sending native HD dimensions would overflow that allocation. The seam retains native decoded planes behind the existing guest stamp but reports only the caller's PS2-sized copy extent. The approved upload seam crops coded 1088 lines to the 1080-line display and uses cached libswscale with the source matrix/range, scaling into that raster. Native-size textures would require renderer/UV changes outside this seam; they are not silently claimed here. PNG qualification dumps retain native display resolution. Golden always uses the stamp; the PS2-only `P4PC_MOVIE_TILED` diagnostic is not used for VP9.

All 38 measured files have no subtitle stream; unknown chunk identifiers (including unseen subtitle formats) are explicit errors, not discarded subtitles. `_E` movie variants are selected as video assets, not synthesized text overlays. The census must be repeated before admitting a different build with subtitle chunks or encrypted VP9.

## Reviewed adapter CRT pairs

These are exact `src/movie/mwply.c` caller/symbol grants, not file-wide or symbol-wide permissions. Compiler inlining places Golden construction inside `ply_open_stream`. The existing PS2 implementation and CRT guard logic remain unchanged.

| Caller | CRT symbol | Reason |
|---|---|---|
| `movie_time` | `pthread_mutex_lock` | Snapshot Golden played-sample clock state. |
| `movie_time` | `pthread_mutex_unlock` | Release that native clock snapshot. |
| `p4pc_movie_audio_current` | `pthread_mutex_lock` | Read the published Golden instance identity. |
| `p4pc_movie_audio_current` | `pthread_mutex_unlock` | Finish the identity snapshot before mixer work. |
| `p4pc_movie_audio_format` | `pthread_mutex_lock` | Validate the token and read its live decoder format. |
| `p4pc_movie_audio_format` | `pthread_mutex_unlock` | Release the protected format snapshot. |
| `p4pc_movie_audio_played` | `pthread_mutex_lock` | Validate the token before updating its played counter. |
| `p4pc_movie_audio_played` | `pthread_mutex_unlock` | Publish only that instance's clock progress. |
| `p4pc_movie_audio_pull` | `pthread_mutex_lock` | Keep the validated Golden decoder alive during PCM pull. |
| `p4pc_movie_audio_pull` | `pthread_mutex_unlock` | Release decoder ownership after the pull. |
| `p4pc_mwply_get_cur_frm` | `pthread_mutex_lock` | Synchronize Golden frame/clock and publication state. |
| `p4pc_mwply_get_cur_frm` | `pthread_mutex_unlock` | Publish the completed Golden frame/state update. |
| `ply_close_stream` | `pthread_mutex_lock` | Revoke the audio identity before freeing its decoder. |
| `ply_close_stream` | `pthread_mutex_unlock` | Finish teardown before another callback can inspect state. |
| `ply_open_stream` | `pthread_mutex_lock` | Reserve/publish a new native decoder identity. |
| `ply_open_stream` | `pthread_mutex_unlock` | Permit mixer work during unpublished construction and after publication. |
| `ply_open_stream` | `memcpy` | Copy the length-checked basename into the native stem buffer. |
| `ply_open_stream` | `strcspn` | Find the extension boundary in the terminated native movie path. |
