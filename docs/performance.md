# Light Preview performance

## 0.5.4 opening speed

The published 755,712-byte executable ran on Windows 11 x64 with a Ryzen 9 9900X, 24 logical processors, a GeForce RTX 4090 and integrated AMD graphics. The display was set to 3440 × 1440 at 96 DPI. These tests used a separate desktop, with the tray running and the optional PDFium renderer installed. Windows animations were off.

| Sample | Window visible (ms) | Ready (ms) | Private at ready (MiB) |
| --- | ---: | ---: | ---: |
| Plain text, 56 bytes | 33.7 | 34.3 | 3.9 |
| PNG, 944 × 571 | 30.5 | 34.2 | 6.2 |
| JPEG, 3840 × 2400 | 50.1 | 71.7 | 11.3 |
| Illustrated PDF, 3 pages | 37.2 | 44.5 | 7.5 |
| JPEG, 8000 × 6000 | 220.7 | 264.6 | 14.1 |
| PNG, 8000 × 6000 | 162.2 | 268.1 | 16.3 |
| SVG, 500 fine rectangles | 46.6 | 82.6 | 9.7 |
| WAV, 8 s, controls | 41.4 | 45.2 | 5.3 |
| H.264, 640 × 360, controls | 45.3 | 48.3 | 5.7 |

Each row gives medians for 15 new viewer processes after one warm-up. The nine samples ran in rotation for 135 measured launches. The file system cache stayed warm. The clock starts just before process creation, so Explorer selection time is excluded. [ViewerProbe](../scripts/viewer-probe.cs) detects a visible window, waits for the expected format control, requests an immediate redraw and waits for the UI thread to respond. Private bytes at that instant exclude the tray and are not a peak memory reading. The last two rows measure the controls only. For playback startup see the next section.

The smaller PNG and the three-page PDF are the illustrated samples in the README. The 48 MP inputs use the gray pattern and JPEG settings described in the photo tests below. The SVG has a 400 × 300 viewBox and 500 fine vertical rectangles. To repeat a timing run with a local file, use `scripts/measure.ps1 -Exe .\dist\LightPreview.exe -Image <path> -Runs 15` or substitute `-Pdf <path>` for a PDF.

## 0.5.4 media and Explorer transitions

Tests ran on the same Windows 11 x64 desktop as the photo measurements, at 96 DPI. The tray stayed active. Viewer tests used a separate, noninteractive desktop. The local videos were 12 seconds of H.264 at 30 fps with silent AAC, a 60-frame GOP and a synthetic moving pattern. The desktop and OS caches were not reset between runs. The launch order alternated. Hardware decoding and GPU memory allocation depend on Windows and the driver.

The table compares portable executables. Each value is the median of per-launch means, with 5 runs of 5.5 seconds at 1080p, 15 runs of 5.5 seconds at 4K and 3 runs of 2.5 seconds for each continuous drag. Sampling started 500 ms after the media controls appeared. Drag input moved across the bar at roughly 10 ms intervals. CPU includes 350 ms for the final seek and is normalized over 24 logical processors. GPU is the most active engine attributed to the viewer at each half-second sample. Memory columns show private bytes, dedicated GPU memory and shared GPU memory. These counters overlap and must not be added together.

| Scenario | Version | CPU (%) | GPU (%) | Private (MiB) | Dedicated (MiB) | Shared (MiB) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Play 1080p | 0.5.3 | 0.130 | 3.75 | 130.8 | 88.72 | 44.87 |
| Play 1080p | 0.5.4 | 0.106 | 3.75 | 129.7 | 88.72 | 43.79 |
| Play 4K | 0.5.3 | 0.130 | 14.01 | 307.2 | 197.46 | 205.88 |
| Play 4K | 0.5.4 | 0.118 | 13.94 | 307.5 | 197.45 | 205.88 |
| Drag 1080p | 0.5.3 | 1.229 | 90.48 | 173.5 | 88.80 | 86.01 |
| Drag 1080p | 0.5.4 | 0.456 | 35.53 | 168.2 | 72.59 | 85.92 |
| Drag 4K | 0.5.3 | 4.354 | 98.52 | 335.9 | 192.29 | 229.93 |
| Drag 4K | 0.5.4 | 2.374 | 75.85 | 316.9 | 181.28 | 228.05 |

4K memory varied between launches. The first five pairs showed a 9.4 MiB increase in median private memory. Including ten additional pairs reduced the difference to 0.3 MiB. Per-run averages ranged from 250.8 to 320.5 MiB on 0.5.3 and from 247.9 to 323.0 MiB on 0.5.4. The medians of sampled peaks were 317.2 and 317.3 MiB. Small differences within that variation do not establish a saving or regression.

A diagnostic test on horizontal, rotated and 4K clips checked three paused seeks per file. Media times after release were within 14 ms of the requested fractions, including pointer rounding. Playback also resumed after a single click on a playing clip.

During a drag the viewer pauses playback and requests approximate frames at most once per 105 ms, or 245 ms above three megapixels, when the engine is available. The cursor and clock follow the pointer. Releasing the button requests a precise seek. Sampled 4K peak private bytes during a continuous drag went from 348.1 to 331.6 MiB. GPU activity can still be substantial during repeated seeks.

Separate diagnostic builds recorded Media Foundation events without changing the shipped executable. In three 2.5-second runs per version and resolution, the median time from launch to FIRSTFRAMEREADY changed from 376 to 358 ms at 1080p and from 382 to 343 ms at 4K. PLAYING changed from 388 to 370 ms and from 409 to 357 ms respectively. No frames were reported dropped in these 12 normal playback runs. These events describe the playback engine. They cannot measure when a frame reaches a physical screen. With silent 14-second WAV, MP3 and FLAC fixtures, the sampled private memory medians were 9.1, 13.3 and 12.3 MiB on 0.5.3 and 9.0, 13.2 and 12.3 MiB on 0.5.4. Each used about 0.03% CPU in the short sampling interval.

A single sequence per portable executable switched 50 times among JPEG, WAV, 1080p MP4, MP3 and FLAC. Median time to the expected window title and format control was about 22 ms on both versions. The highest sampled private memory was 149.6 vs 150.5 MiB. The final JPEG held 85.6 vs 88.0 MiB and 1,013 vs 1,010 process handles. Both processes exited. This short sequence does not establish a long-term leak rate.

The system had client animations disabled, so the installed app skips transitions. A separate diagnostic build enabled motion only in an isolated desktop and simulated an Explorer origin. In five JPEG runs the median lifetime of the DirectComposition popup was 142 ms opening and 111 ms closing. Without an origin, it was 87 and 80 ms. An injected key interrupted the opening effect. After each transition both the proxy and layered style were gone. This test covers timing and cleanup, not frame pacing, compositor load or appearance in a live Explorer session.

Both tray processes recorded zero additional CPU seconds over separate six-second idle samples. Private memory was 3.40 MiB on the long-running 0.5.3 tray and 2.01 MiB just after starting 0.5.4. The different uptimes prevent a direct memory comparison. The 0.5.4 executable is 755,712 bytes, an increase of 26,624 bytes. Fifteen staged launches across five formats showed no visible bounds changes in the opening probe. Two scripted viewer regression runs passed.

Repeat the active playback and drag measurements using [the desktop test instructions](testing.md#quick-media-previews-and-motion). The media measurement script is optional. Python and its packages are not part of the executable.

## 0.5.3 photos and vector images

Windows 11 x64, Ryzen 9 9900X, 3440 × 1440 at 96 DPI. The previous installed binary and the 0.5.3 portable build ran on an isolated desktop. Each pair alternated launch order after one warm-up. The following medians use 15 measured launches per file per version. Ready time runs from process launch to the format control appearing, a forced paint and a UI round trip. The memory reading covers private bytes at that point. It excludes peak memory, the later zoom surface and the file system cache.

| Sample | Ready 0.5.2 (ms) | Ready 0.5.3 (ms) | Private 0.5.2 (MiB) | Private 0.5.3 (MiB) |
| --- | ---: | ---: | ---: | ---: |
| JPEG, 8000 × 6000 | 587.2 | 286.1 | 103.2 | 14.8 |
| PNG, 8000 × 6000 | 409.8 | 271.4 | 102.7 | 16.4 |
| SVG, fine line pattern | 89.8 | 81.9 | 19.1 | 9.5 |
| JPEG, 3840 × 2400 | 72.0 | 75.7 | 11.4 | 11.5 |
| JPEG with sRGB profile, 3840 × 2400 | 62.7 | 64.7 | 11.6 | 11.6 |
| JPEG with Display P3 profile, 3840 × 2400 | 64.3 | 68.4 | 11.4 | 11.4 |

A second, longer run tested the smaller timing differences. Both executables were named `LightPreview.exe` in separate staging directories. Across 41 launches per version the ready medians changed from 75.3 to 75.1 ms for the ordinary JPEG, 65.8 to 65.7 ms for sRGB, and 73.3 to 76.7 ms for Display P3. Private memory changed from 11.3 to 11.4 MiB for the ordinary JPEG and held at 11.4 and 11.3 MiB for sRGB and P3. Only the P3 conversion had a consistent time cost across the two runs. The 41-launch CPU medians matched within the measurement resolution for each pair.

The 48 MP files contained the same repeating high-frequency gray pattern. The JPEG used quality 90 and no chroma subsampling. The SVG contained 500 narrow rectangles in a 400 × 300 viewBox. The two tagged 4K JPEGs used identical samples with different embedded profiles. Repeat with `scripts/measure.ps1 -Image <path> -Baseline .\build\lp052.exe -Runs 15`.

After the viewer settled at 100%, all 1,654,290 visible pixels in each 48 MP test file matched the original decoded crop. This held after a 63 × 43 pixel drag. The 4K sRGB input also matched its crop before and after dragging. The Display P3 and Adobe RGB comparisons against LittleCMS differed by at most one 8-bit level per channel across the 1782 × 1114 visible pixels. These checks compare the client pixel buffer using PrintWindow. They exclude the display and its calibration. The GPU tests ran with Windows HDR disabled.

The detail pass waits for a 60 ms pause after a gesture and caps the surface at 4,194,304 pixels (16 MiB at 32 bits per pixel). Decode time depends on the format and location of the crop. A sequential decoder may need to process preceding rows. The first image stays visible during that work.

## 0.5.2 PDF rendering

Windows 11 x64, Ryzen 9 9900X, 3440 × 1440 at 96 DPI. The tests used an isolated desktop on the same machine, with the optional PDFium component installed for both versions. Each file had one warm-up and 21 measured launches per version. The order alternated. Ready time covers process launch through a file-specific control, forced paint and UI round trip. Private bytes are sampled at readiness. Neither metric includes Explorer selection or physical display refresh. These are local medians, not limits on other files.

| Input | Ready 0.5.1 (ms) | Ready 0.5.2 (ms) | Private 0.5.1 (MiB) | Private 0.5.2 (MiB) |
| --- | ---: | ---: | ---: | ---: |
| Two-page vector PDF | 73.8 | 38.4 | 29.91 | 6.12 |
| Nine-page scanned PDF | 81.9 | 46.0 | 33.57 | 7.85 |

For the scanned file, alternating between the first two pages for 20 turns after two warm-ups took 39.7 ms at the median in 0.5.1 and 18.9 ms in 0.5.2. The corresponding 95th percentiles were 49.1 ms and 20.6 ms. On page 9, the settled viewer matched a direct PDFium render in all three color channels at 1406 × 1086, 1056 × 816 and 1748 × 1350. This verifies resampling on that page. Source image detail remains limited by the embedded JPEG.

Use `scripts/measure.ps1 -Pdf <path> -Baseline .\build\lp051.exe -Runs 21` and `scripts/measure-pages.ps1 -Pdf <path> -Baseline .\build\lp051.exe` with a local multi-page document and the previous binary. See the PDF rendering checks in `docs/testing.md`.

## 0.5.1 opening checks

On 29 December 2026 the 0.5.0 viewer initially exposed a 960 × 700 window for the test photograph and then resized to 1798 × 1243 in three consecutive launches. In 0.5.1, `scripts/test-opening.ps1` observed stable visible bounds, a stationary Open button and file-specific controls in the first visible sample on 30 launches across two runs of the JPEG, PDF, TXT, WAV and MP4 fixtures. The second run used the installed executable. The viewer presents when content arrives. A one-shot 180 ms timer allows a loading state if the file takes longer.

On the same Windows 11 PC, an isolated desktop run of `scripts/measure.ps1` alternated both versions for seven measured launches per file after warm-up. Median time in milliseconds from process launch to controls plus a forced paint round trip was 36.1 to 32.8 for TXT, 69.7 to 70.6 for JPEG, 76.8 to 73.6 for PDF, 48.5 to 42.7 for WAV and 45.3 to 43.7 for MP4. Small differences are within normal variation. These tests exclude Explorer selection time, physical display refresh and first decoded video frame. The 680.5 KiB executable used 1.94 MiB private in the tray with no measurable CPU time over a five-second idle sample.

## Earlier 0.5.0 measurements

Windows 11 Pro x64, build 26300, Ryzen 9 9900X, 29 December 2026. Both executables used the same automatic sizing settings and files on the same desktop. After one warm-up per file and version, the order alternated for **30 launches per version and file**. Each launch used a new process. Times and private memory are medians.

| Sample | Window 0.4 → 0.5 (ms) | Ready 0.4 → 0.5 (ms) | Private 0.4 → 0.5 (MiB) | CPU 0.4 → 0.5 (ms) |
| --- | ---: | ---: | ---: | ---: |
| Text | 35.0 → 35.7 | 63.7 → 67.8 | 3.9 → 3.8 | 62.5 → 62.5 |
| JPEG, 3840 × 2400 | 34.6 → 35.7 | 94.4 → 91.6 | 10.6 → 10.6 | 93.8 → 109.4 |
| Two-page PDF | 37.2 → 34.4 | 90.1 → 89.3 | 29.8 → 29.8 | 109.4 → 109.4 |
| WAV | 35.2 → 27.7 | 65.8 → 64.6 | 6.7 → 6.7 | 78.1 → 78.1 |
| MP4 | 32.6 → 33.2 | 65.5 → 66.2 | 5.7 → 5.8 | 78.1 → 93.8 |

The window time starts at process launch. Ready includes observing the format-specific control, requesting a redraw and completing a UI round trip. For media this measures the playback controls. Explorer selection, first video frame, first audio sample, monitor refresh and peak memory are outside these measurements. Private bytes were sampled at readiness and can vary while the media engine starts. CPU time includes worker threads and has coarse resolution. Results depend on the input, system load and caches. Small differences can reverse between runs. In this run text took 4.1 ms longer, video controls took 0.7 ms longer and video used 0.1 MiB more private memory. JPEG and MP4 startup also used more CPU time. The remaining three formats had slightly lower median ready times.

Five paired runs of 20 measured PDF page changes per version alternated the starting version between runs. The median of the five median times was **19.7 → 17.2 ms**, the median of run p95 values was **24.2 → 22.5 ms** and median final private memory was **31.2 → 31.0 MiB**. The test waits for the page number on the navigation button, forces a redraw and waits for a UI round trip.

The installed executable is **680 KiB**. Its tray measured **1.94–1.98 MiB private** and **11.43–11.82 MiB working set**. The 0.4.0 tray measured 1.95 MiB private immediately before replacement. Three five-second idle observations of 0.5.0 each recorded 0 ms additional process CPU time. The optional PDF, OCR, media and graphics modules checked were absent from the tray. The measurement is limited by the Windows process timer resolution.

### Where resources are used

- The initial decoder starts before window registration. A superseded result is discarded. The tray uses focus events and the viewer subscribes to the originating process while it is open.
- Width mode prepares one adjacent page as the boundary approaches. The optional strip keeps at most twelve thumbnails. Editing can require a temporary full-size page to preserve crop coordinates.
- Ctrl+F processes PDF pages one at a time. Local OCR and the optional PDF component add work only on request. There is no persistent text index.
- Hovering over the timeline or trimming audio starts Media Foundation sampling. Video retains one preview up to 224 × 140 pixels. Audio retains 768 peaks, sampling 96 short windows for recordings over three minutes. Native decoders use additional temporary memory.

For reproduction, save the previous executable as `build\lp040.exe`. Use the fixture instructions below, run `scripts\measure.ps1 -Baseline .\build\lp040.exe -Runs 30` and repeat `scripts\measure-pages.ps1 -Baseline .\build\lp040.exe` five times, reversing the two executable paths on alternate passes. Supply the same samples directory and PDF to both tests.

## Earlier 0.4.0 measurements

Windows 11 Pro x64 build 26300, Ryzen 9 9900X, 29 December 2026. These are local medians for the installed 0.4.0 executable and its 0.3.0 predecessor. Each binary opened each sample once for warm-up and 14 more times in fresh processes, alternating which binary went first. Both used automatic sizing on the same desktop. Small differences are within normal run-to-run variation.

| File | Window 0.3 → 0.4 (ms) | Ready 0.3 → 0.4 (ms) | Private 0.3 → 0.4 (MiB) | CPU 0.3 → 0.4 (ms) |
| --- | ---: | ---: | ---: | ---: |
| Text | 39.9 → 33.6 | 58.9 → 57.2 | 3.9 → 3.8 | 70.3 → 46.9 |
| JPEG, 3840 × 2400 | 40.1 → 38.3 | 87.9 → 86.3 | 10.6 → 10.5 | 93.8 → 101.6 |
| Two-page PDF | 41.9 → 36.7 | 89.4 → 78.3 | 31.9 → 30.1 | 78.1 → 93.8 |
| WAV | 38.7 → 26.4 | 58.6 → 56.8 | 7.0 → 6.7 | 70.3 → 62.5 |
| MP4 | 39.2 → 32.4 | 61.1 → 60.9 | 5.9 → 5.8 | 78.1 → 78.1 |

The clock starts at process launch and stops after the matching controls appear, a redraw and a UI round trip. Audio and video timings cover player controls only. Explorer selection, first audio sample, first video frame and peak memory are outside this test. Private bytes are sampled when the viewer is ready. Process CPU time covers all threads and has coarse timer granularity. The JPEG and PDF samples used more CPU time during startup in this run even though the windows were ready sooner.

In a matching session, 20 alternating page turns after two warm-ups on the two-page fixture went from **28.8 to 19.0 ms** at the median and **39.5 to 24.4 ms** at the 95th percentile. Final private memory decreased from 33.6 to 31.8 MiB. The script waits for the next page control to return in 0.3 and for its accessible page number to update in 0.4, then redraws the window. Timing excludes physical monitor refresh. Keeping the WinRT document and renderer alive across pages increased memory in longer runs, so the viewer releases them at each page change. The panel retains the previous pixels for up to 130 ms during a short transition.

The 643 KiB executable had a resident tray of **1.95 MiB private** and 11.58 MiB working set. Windows reported 0 ms CPU over a five-second idle interval. The previous tray was also 1.95 MiB private. OCR, PDFium, Windows PDF, D3D11 and Media Foundation were absent from the idle tray module list. Text extraction, image recognition, markup and high-zoom rendering use additional temporary resources when requested. The optional native PDFium library occupies 8,082,944 bytes on disk, plus notices. A zoom tile is capped at 4,194,304 pixels. OCR receives a grayscale snapshot up to 2,400 pixels per side.

For the paired runs, save the previous binary as `build\lp030.exe` before updating. Use the fixture instructions below, then run these commands from the project root.

```powershell
.\scripts\measure.ps1 -Samples .\build\bench-inputs -Baseline .\build\lp030.exe -Runs 14
.\scripts\measure-pages.ps1 -Pdf '.\build\bench-inputs\two pages.pdf' -Baseline .\build\lp030.exe
```

## Earlier 0.3.0 measurements

Windows 11 Pro x64 build 26300, AMD Ryzen 9 9900X, 29 December 2026. The 0.2.1 reference executable and the installed 0.3.0 candidate were measured on the same PC using the same files. Each measurement launches a fresh viewer process with a local path, after one warm-up per format. The table reports medians over seven runs. Results vary with machine load, codecs and file contents.

| Input | 0.2.1 ready (ms) | 0.3.0 window (ms) | 0.3.0 ready (ms) | 0.2.1 private (MiB) | 0.3.0 private (MiB) |
| --- | ---: | ---: | ---: | ---: | ---: |
| Text | 62.7 | 37.4 | 64 | 4 | 3.9 |
| JPEG | 167.9 | 42.9 | 98.6 | 39.5 | 10.6 |
| PDF | 276.6 | 42.6 | 100.7 | 97.1 | 32 |
| WAV | 63.8 | 42 | 67.5 | 5 | 6.7 |
| MP4 | 62.5 | 48 | 74.4 | 5.5 | 6 |

The initial window time is the first observation of a main window. The ready time includes the format-specific control becoming visible, a synchronous redraw request and a UI message round trip. For audio and video this measures player controls. It does not time the first audible sample or displayed video frame. Private bytes are measured at this point and may grow during playback. These timings exclude Explorer selection lookup and system sign-in. A separate manual Explorer test reached the JPEG window title at 88 ms and controls at 160 ms from Space, including polling overhead.

- The executable is 573 KiB. The optional 4,574,861-byte model is stored separately and is loaded on subject selection only.
- The running tray measured 1.95 MiB private and 11.68 MiB working set. Windows reported 0 ms of CPU time over a five-second idle sample. This is a short observation with limited timer resolution.
- The JPEG is the 3840 × 2400 Windows wallpaper. At fit size the viewer can decode a smaller image with enough pixels to cover the viewport. Editing, copying, saving or zooming past this resolution requests the original pixels.
- The PDF has two portrait pages. Rendering uses an application-owned Direct3D WARP device when available. At standard display density it renders at up to 144 dpi. Higher density displays use up to 192 dpi. Page dimensions are bounded at 2,800 pixels per side. The text-preserving export keeps the original document data.

## Reproduction

See the README for optional Python and FFmpeg test dependencies. Run these commands from the repository root in an interactive Windows desktop session. Use a new directory for generated inputs. The helper uses the installed Windows wallpaper if present, so image dimensions can vary on other installations.

```powershell
.\scripts\build.bat
python scripts\test_formats.py --samples build\bench-inputs
.\scripts\measure.ps1 -Exe .\build\LightPreview.exe -Samples .\build\bench-inputs -Runs 7
```
