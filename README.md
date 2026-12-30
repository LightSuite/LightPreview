<p align="center">
  <img src="docs/screenshots/icon.png" width="96" height="96" alt="Light Preview icon">
</p>
<h1 align="center">Light Preview</h1>
<p align="center">
  <strong>Select a file in Windows Explorer. Press Space to look inside.</strong><br>
  Browse photos, read PDFs, play a clip or mark up a copy without leaving your folder.<br>
  One portable Windows executable, 738 KiB.
</p>
<p align="center">
  <a href="https://github.com/LightSuite/LightPreview/releases/latest"><img src="https://img.shields.io/github/v/release/LightSuite/LightPreview?style=for-the-badge&amp;logo=github&amp;label=release&amp;color=2ea44f" alt="Latest release"></a>
  <a href="https://github.com/LightSuite/LightPreview/actions/workflows/ci.yml"><img src="https://img.shields.io/github/actions/workflow/status/LightSuite/LightPreview/ci.yml?branch=main&amp;style=for-the-badge&amp;logo=githubactions&amp;label=CI" alt="Windows build and tests"></a>
  <a href="#compatibility"><img src="https://img.shields.io/badge/Windows-10%2022H2%20%7C%2011%20x64-0078D4?style=for-the-badge&amp;logo=windows&amp;logoColor=white" alt="Windows 10 22H2 and Windows 11 x64"></a>
  <a href="#building"><img src="https://img.shields.io/badge/C%2B%2B-17-00599C?style=for-the-badge&amp;logo=c%2B%2B&amp;logoColor=white" alt="C++17"></a>
  <a href="#building"><img src="https://img.shields.io/badge/Framework-Win32-24292F?style=for-the-badge" alt="Win32"></a>
</p>
<p align="center">
  <a href="#download">Download</a> ·
  <a href="#features">Features</a> ·
  <a href="#usage">Usage</a> ·
  <a href="#screenshots">Screenshots</a> ·
  <a href="#performance">Performance</a> ·
  <a href="#building">Building</a> ·
  <a href="README.es.md">Español</a>
</p>

<p align="center">
  <img src="docs/screenshots/demo.gif" width="820" alt="Light Preview switches between two pictures, opens a six-file contact sheet, then previews a picture and an audio clip">
</p>
<p align="center"><sub>Press ← or → to browse, Ctrl+Enter to see the selection, and Space to close.</sub></p>

## Download

[**Download LightPreview.exe**](https://github.com/LightSuite/LightPreview/releases/latest/download/LightPreview.exe) · [Portable ZIP and SHA-256 checksums](https://github.com/LightSuite/LightPreview/releases/latest) · [Changelog](CHANGELOG.md)

Run `LightPreview.exe` once. An eye icon appears in the system tray. Select a file in Explorer or on the desktop and press **Space**. Press **Space** again to return to the list. To keep the shortcut available after you sign in, choose **Start with Windows** from the tray icon.

The standalone executable needs no installer, administrator rights or account. The ZIP includes the same executable, a bilingual guide, third-party notices and two optional setup scripts. Windows SmartScreen may show a warning because the executable is unsigned.

## Features

- **Browse a selection.** Step through a folder, switch to a grid of thumbnails or start a full-screen slideshow. Selecting another file in Explorer updates the preview.
- **Check a photo.** Zoom to actual pixels, rotate, crop or copy a subject. Large photos reload the visible area from the original after you zoom or pan.
- **Read a PDF.** Scroll across pages, jump from the thumbnail strip, search or select text. The viewer remembers a separate window size and width preference for PDFs.
- **Listen and watch.** Hover over the timeline for a video frame or an audio waveform. Drag to seek, switch audio tracks and trim a copy. Compatible cuts keep the original samples or packets.
- **Make a quick correction.** Add a note, arrow or handwritten signature to a picture or PDF. Save a new file and keep the original intact.
- **Look inside other files.** Read text, code and Office excerpts, inspect a ZIP or folder, or try a font without installing it. Preview supported attachments by dropping or pasting them into the viewer.

## Usage

| To do this | Use |
| --- | --- |
| Preview a selection or close the preview | **Space** |
| Open directly in full screen | **Ctrl+Space** |
| Browse files | **←** / **→** |
| Toggle the grid / open the highlighted file | **Ctrl+Enter** / **Enter** |
| Toggle the slideshow / full screen | **F5** / **F11** |
| Fit a PDF to the window width / show page thumbnails | **W** / **B** |
| Search / select text in a picture or PDF | **Ctrl+F** / **T** |
| Play or pause, mute, adjust volume | **K**, **M**, mouse wheel |
| Trim audio or video | **T**, then drag the yellow handles |
| Save an edited copy | **Ctrl+S** |

Save any edits before switching files, opening the grid or closing. **Share** sends the original, so save and select the new copy to share your edits. A PDF crop hides content and is unsuitable for redaction.

[Full controls and command line](docs/guide.md) · [Attachments, formats and limits](docs/guide.md#what-the-viewer-reads) · [Window size and background audio](docs/guide.md#window-size)

## Screenshots

<p align="center">
  <a href="docs/screenshots/main.png"><img src="docs/screenshots/main.png" width="48%" alt="A landscape shown at 100 percent"></a>
  <a href="docs/screenshots/grid.png"><img src="docs/screenshots/grid.png" width="48%" alt="Images, a PDF and an MP3 in a single selection"></a>
</p>
<p align="center">
  <a href="docs/screenshots/pdf.png"><img src="docs/screenshots/pdf.png" width="48%" alt="A three-page travel journal with a PDF thumbnail strip"></a>
  <a href="docs/screenshots/audio.png"><img src="docs/screenshots/audio.png" width="48%" alt="An MP3 with cover art and two yellow handles marking the section to keep"></a>
</p>

## Performance

**Light Preview v0.5.4** · 738 KiB executable · Windows 11 x64 · Ryzen 9 9900X · 3440 × 1440 at 100% scaling. Results vary with the PC, files and codecs.

### Opening speed

| File | Window visible | Preview ready | Private memory |
| --- | ---: | ---: | ---: |
| TXT | 33.7 ms | 34.3 ms | 3.9 MiB |
| PNG · 944 × 571 | 30.5 ms | 34.2 ms | 6.2 MiB |
| JPEG · 3840 × 2400 | 50.1 ms | 71.7 ms | 11.3 MiB |
| PDF · 3 pages | 37.2 ms | 44.5 ms | 7.5 MiB |
| SVG · 500 shapes | 46.6 ms | 82.6 ms | 9.7 MiB |
| JPEG · 48 MP | 220.7 ms | 264.6 ms | 14.1 MiB |
| PNG · 48 MP | 162.2 ms | 268.1 ms | 16.3 MiB |

Medians of 15 launches per local file after one warm-up. Timing starts at process launch. A preview counts as ready after the viewer paints and responds. Memory was sampled at that point. In a separate 50-file sequence, switching to the next title and controls took **22 ms** at the median.

### Media startup

| Format | Controls visible | First frame ready | Playback started |
| --- | ---: | ---: | ---: |
| WAV | 39 ms | — | 82 ms |
| MP3 | 135 ms | — | 232 ms |
| FLAC | 110 ms | — | 268 ms |
| 1080p · H.264 | 39 ms | 358 ms | 370 ms |
| 4K · H.264 | 38 ms | 343 ms | 357 ms |

Medians of three launches per format in a diagnostic build. Times run from process launch. The last two columns use Windows Media Foundation events. A ready frame may reach the display later.

### Resource use

| Activity | Private memory | CPU | GPU engine |
| --- | ---: | ---: | ---: |
| Tray at rest | 2.01 MiB | 0.00% | — |
| WAV | 9.0 MiB | 0.03% | — |
| MP3 | 13.2 MiB | 0.03% | — |
| FLAC | 12.3 MiB | 0.03% | — |
| Play 1080p | 129.7 MiB | 0.11% | 3.75% |
| Play 4K | 307.5 MiB | 0.12% | 13.94% |
| Scrub 1080p | 168.2 MiB | 0.46% | 35.53% |
| Scrub 4K | 316.9 MiB | 2.37% | 75.85% |

The tray and viewer run separately. The tray recorded no additional CPU time in a six-second idle sample. The other rows cover the viewer alone. CPU is a share of total CPU capacity. GPU shows the busiest engine attributed to the viewer during video playback or continuous dragging. A dash means the metric is omitted or inapplicable.

[Test setup, GPU memory and comparisons with v0.5.3](docs/performance.md)

## Compatibility

Light Preview targets **Windows 10 22H2 and Windows 11 x64**. The app follows the Windows language setting for Spanish and otherwise uses English. It works in File Explorer, including supported Windows 11 Home items, on the desktop and in compatible Open and Save As dialogs.

Windows supplies the media codecs, OCR languages and optional Office handlers. The app runs locally without telemetry. Two optional scripts in the ZIP download extra components only when you run them.

- `install-pdf.ps1` adds PDFium for rendering, text selection and links. Windows can display PDFs without it.
- `install-model.ps1` adds a local model for subject selection. The built-in selection tool also works offline without the model.

See [privacy and how previews work](docs/guide.md#design-and-privacy) and [third-party notices](THIRD_PARTY.md).

## Building

Use Visual Studio 2022 or newer with **Desktop development with C++**, x64 MSVC and a recent Windows SDK with C++/WinRT.

```powershell
.\scripts\build.bat
.\scripts\package.ps1
```

The build checks native readers, navigation, imports and the 768 KiB executable limit. Packaging verifies the extracted executable and writes a ZIP and checksum to `dist`.

[Build and integration tests](docs/guide.md#build-and-test) · [Desktop checks](docs/testing.md) · [Source map](docs/guide.md#source-map)

## Author

A gift to the [LightSuite](https://github.com/LightSuite) community from [j0KZ](https://github.com/j0KZ).
