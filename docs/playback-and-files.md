# Playback & file management — architecture (for porting to the own UI)

Reversed from stock euiapp (`view_replay*.cpp`, `MenuPlaybackMode.c`) + its
`DT_NEEDED` libraries. This is the stock design we'd reimplement to add a file
browser and video playback to the own UI.

## TL;DR — feasibility
- **Video decode + display is NOT a simple cardv IPC command.** euiapp drives the
  vendor stack directly: SigmaStar **MI SDK** (`libmi_vdec` HW decode,
  `libmi_disp` show, `libmi_ao` audio, `libmi_gfx/scl/jpd`, `libmi_sys`) +
  **FFmpeg** (`libavformat/libavcodec/libavutil/libswscale`) for demux, +
  `libjpeg`, `libfdk-aac`, `libexif`.
- **File management is `libDCF.so`** (a camera-file database: list / delete /
  lock / pair front+rear).
- **These are glibc `.so`s.** The own UI is **static musl**, which cannot link
  them. So the browser/playback part of the own UI must be built as a **glibc
  dynamic binary linked against the device's own libraries** (which target kernel
  4.9 — the earlier "kernel too old" was the *toolchain's* 5.10 minimum, not the
  device). We don't reimplement decode; we call the same vendor stack the stock UI
  uses. The other own-UI features (fb/touch/pan/record/parkline) stay static musl.

## Layering
```
UI screens        eview_replay / eview_replay_full / MenuPlaybackMode
   |
app_rep_* API     euiapp's own playback controller  (clean, reimplementable logic)
   |
libDCF.so         file database: list / delete / lock / pair
bplayer + MI_*    FFmpeg demux -> MI_VDEC HW decode -> MI_DISP show (+ MI_AO audio)
```

## `app_rep_*` — the controller to reimplement (all defined in euiapp)
**Browse / navigate**
- `app_rep_sync_folder`, `app_rep_getDB`, `app_rep_setFolder`
- `app_rep_getCurrFileCount`, `app_rep_getCurrIndex` / `setCurrIndex`
- `app_rep_getFilename`, `app_rep_getThumbname`, `app_rep_getFileTitle`,
  `app_rep_findByTitle`
- `app_rep_camSwitch` (front ↔ rear), `app_rep_setView`
- `app_rep_get/set_PlayFileType` (normal / locked / photo), `app_rep_getFileType`
- `app_rep_play_thumb` (thumbnail preview)

**Playback transport**
- `app_rep_play`, `app_rep_stop`, `app_rep_pauseResume`
- `app_rep_seek(i)`, `app_rep_playFF` / `playBB` (fast-fwd / rewind),
  `app_rep_getPlaySpeed`
- `app_rep_playNext` / `playPrev`
- `app_rep_getStatus`, `app_rep_getPlayingDuration`, `app_rep_getCurPos`,
  `GetCurrentPlayPos`, `app_play_is_complete`, `PlayComplete`

**File ops**
- `app_rep_delete`, `app_rep_deleteCurrent`
- `app_rep_lockCurrent`, `app_rep_unlockCurrent`, `app_rep_islockCurrent`

**Low-level glue (in euiapp)**: `StartPlayVideo → MI_DISP_ShowInputPort`,
`StopPlayVideo → MI_DISP_ClearInputPortBuffer / MI_DISP_HideInputPort`,
`DisplayVideoYuv422`, `init_clock`/`play_clock_t` (the seek-bar clock).

## `libDCF.so` — file database API (vendor; call directly)
- `DCF_Mount` / `DCF_UnMount`, `DCF_Lock` / `DCF_UnLock` (mutex)
- `DCF_GetDBFileCnt`, `DCF_GetDBFileCntByDB` — count per database (normal/locked/photo)
- `DCF_GetFileNameFromTailByIdx(idx)` / `DCF_GetSubFileNameFromTailByIdx` —
  newest-first enumeration; "sub" = the paired rear file
- `DCF_GetFileIndxFromTailByName`, `DCF_GetPairFileName` / `GetPairSubFileName`,
  `DCF_IsSubFileEnable` — front/rear pairing
- `DCF_DeleteFileFromTailByIdx` / `DCF_DeleteFileByFileName`
- `DCF_ProtectFileFromTailByIdx` / `UnProtectFileFromTailByIdx` /
  `IsProtectFileFromTailByIdx` — lock / unlock / query
Per-file helpers (euiapp `Carimpl_*`): `Carimpl_GetFileDuration`,
`Carimpl_GetFileThumbnail`, `Carimpl_DeleteFile`.

## Recommended approach for the own UI
Build a **glibc-dynamic** "player/browser" module linked against the device
sysroot (`/oneed_cust/.../lib`, the `libmi_*`, `libav*`, `libDCF.so`). Reimplement
the `app_rep_*` logic (list via DCF, draw a file grid with `Carimpl_GetFileThumbnail`,
transport via the bplayer/MI path). This is bounded — the hard parts (demux, HW
decode, display) are the vendor libs we just call. The static-musl main UI can
launch it, or the whole UI can move to glibc-dynamic for consistency.

Open: exact bplayer entry (`open_demux`/`video_decode_thread`/`stream_seek` live in
a lib — trace which), and the MI_VDEC→MI_DISP channel wiring for live preview.

## Toolchain SOLVED — Zig, build off-device
The glibc/musl blocker is gone. **Zig** cross-compiles C to the device's exact
glibc: `zig cc -target arm-linux-gnueabihf.2.30`. Verified: the whole existing UI
builds glibc-dynamic unchanged (max GLIBC sym 2.7), interpreter
`/lib/ld-linux-armhf.so.3`, and links against the device vendor `.so`s
(libDCF/libmi_*/libav*) with `-Wl,--allow-shlib-undefined`. No macOS glibc
toolchain and no SigmaStar SDK needed — build on a Linux host (or in CI) and ship
the binary; the Mac only runs the musl build if we still want it. See
`ui/build-glibc.sh` (set `VSYS=<device /lib>` for the browser/player build).
Decision: the whole UI moves to glibc-dynamic. C-only (vendor APIs are C), so no
libstdc++ dependency.
