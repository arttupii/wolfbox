# Measuring ΔY (backline vertical-offset constant)

ΔY is the one number the parkline fix needs: how many **panel (screen) pixels** the
rear video shifts vertically when the reversing view toggles between its two
positions (flag 0 ↔ 1, cardv cmds `0xa04` ↔ `0xa21`). The `ToScreen` patch adds
`+ΔY` to the backline Y when flag = 1, so the lines track the view.

Measure in **panel pixels**, because that is the space `ToScreen` outputs.

## Setup

- Car stationary, engine/accessory on, in reverse so the rear view is live.
- A clear **horizontal ground feature** in the rear view: a strip of tape on the
  floor, a parking line, a curb edge — something you can locate to a few pixels.
- Root shell via telnet (WiFi on, `telnet 192.168.x.1`, user `root`, empty pw) and
  FTP ready (`busybox tcpsvd -vE 0.0.0.0 21 ftpd -w / &`).

## First: does the toggle affect only the preview, or recording too?

Record a few seconds in each view position, pull both clips, compare the framing.
- If the framing differs → recording follows the crop; Method C works.
- If identical → up/down changes only the on-mirror preview; use Method A or B.

## Method A — read cardv's InCropY (exact, no physical measuring) ⭐ try first

The toggle sets `Disp:Preview3Win0InCropY` at runtime (rear full view = Preview3,
`InChn=5`, source `InCropH=1920` scaled into a `960`-tall window → **2:1**).

1. Over telnet, watch cardv's log while you toggle the view:
   ```sh
   # find cardv stdout/log; try its console or a logfile:
   ps | grep cardv
   cat /tmp/*log* 2>/dev/null; ls -t /tmp | head
   # toggle the view up/down a few times and watch for a line mentioning
   # InCropY / crop / Preview3
   ```
2. If you can read `InCropY` for each position, then (2:1 vertical scale):
   ```
   ΔY_screen = |InCropY_up − InCropY_down| × (960 / 1920)
             = |InCropY_up − InCropY_down| / 2
   ```
   That value (panel px) is ΔY. Also note the **sign**: does the video move up or
   down on screen when the flag becomes 1 — the patch adds ΔY in that direction.

If cardv doesn't log the crop, try the CGI/debug get, else use Method B.

## Method B — photograph the mirror (robust fallback)

1. Phone on a tripod/fixed, framing the whole rear-view region of the mirror.
2. Shoot the screen in position **up**, then **down**, without moving anything.
3. In an image editor, for each photo measure, in photo pixels:
   - `F` = vertical position of the ground feature,
   - `Rtop`, `Rbot` = top/bottom of the rear-view region on the mirror (its on-panel
     height is **960 px**, or the relevant window H from `default.ini`).
4. Convert the feature's travel to panel px:
   ```
   ΔY_screen = (F_down − F_up) × 960 / (Rbot − Rtop)
   ```
   Repeat 2–3 times and average; aim for ±a few px.

## Method C — recorded frames (only if recording follows the crop)

1. Record in each position with the ground feature in view.
2. `ffmpeg -ss 1 -i A.mp4 -frames:v 1 a.png` (and B).
3. Measure the feature's Y in each frame → `ΔY_video = |yA − yB|`.
4. Convert to panel px: `ΔY_screen = ΔY_video × (960 / video_frame_H)`.

## Report back

- **ΔY** in panel pixels (integer), and
- the **sign/direction** (which way the video moves when flag = 1).

Then the `ToScreen` patch is: `screen.y += (flag ? ΔY : 0)` with that constant.

## Sanity check

Rear region is ~960 px tall; a usable up/down shift is on the order of tens to a
couple hundred px. A ΔY near 0 or > ~400 means the wrong feature or region height
was measured.
