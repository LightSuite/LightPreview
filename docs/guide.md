# Light Preview user guide

[Download](https://github.com/LightSuite/LightPreview/releases/latest) · [Overview](../README.md) · [Español](../README.es.md) · [Controls](#controls) · [File formats](#what-the-viewer-reads) · [Building](#build-and-test)

## Quick start

Run `LightPreview.exe` once to enable the tray icon. Press **Space** on a selection in Explorer or on the desktop. Press it again to close. Click the tray icon to pick files, pause the shortcut, see keyboard help or quit. Starting a second copy opens the file picker. You can also drop files on the viewer or start it directly with paths.

```powershell
.\LightPreview.exe
.\LightPreview.exe "C:\Pictures\photo.jpg" "C:\Movies\clip.mp4"
```

<p align="center"><img src="screenshots/grid.png" width="760" alt="Selection of pictures, a PDF and an audio file"></p>

## Window size

By default the viewer fits the window to photos and PDF pages, allowing about 80% of the monitor’s usable height for the content. Drag a border to set a preferred size. PDFs and all other files have separate settings. A saved size is scaled for the current monitor and limited to its work area. Maximize is remembered. F11 and Ctrl+Space are temporary. Use **… → Restore automatic window size** to reset the current group.

Light Preview stores window dimensions, DPI, maximization, PDF width mode and the background playback preference in `HKCU\Software\LightPreview`. These settings contain no filenames, paths or document history. Other zoom levels are temporary. By default, media pauses on focus loss. Uncheck **Pause media when switching windows** in the tray for background playback. **Start with Windows** registers the current executable for the current user under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`. Turn this off before moving or removing the executable and re-enable it at its new location.

## Controls

| Keys or action | Result |
| --- | --- |
| Space / Ctrl+Space in Explorer or a compatible Open or Save As list | Preview / preview full screen |
| Select another item in the original list | Update the open viewer without taking focus from the list. Automatic updates pause while trimming or editing |
| Ctrl+F | Find in a PDF, still image, text, code or Office excerpt. Enter or F3 advances, Shift+Enter goes back and Esc closes search |
| Ctrl+Shift+Space | Open an always-on-top drop target for mail and chat attachments. Esc cancels it. Also available from the tray or with `--drop` |
| Ctrl+Alt+Space | Preview a copied local file, supported virtual attachment, PNG or Windows bitmap. The tray menu also works if the shortcut is taken |
| Space / Esc | Close / leave the grid or full screen, then close |
| ← → | Browse selected files. With one file, follow Explorer’s view order. Home retains the original selection |
| Ctrl+Enter / Enter | Toggle the index sheet / show the highlighted item |
| F5 / F11 | Start or stop a slideshow of selected files / toggle full screen |
| PgUp / PgDn | Switch PDF or TIFF pages, browse the grid or skip five seconds |
| + / − / 0 / 1 | Zoom in / out / fit / actual pixels or 100% for PDF |
| W in a PDF | Toggle fit to width. This preference persists across pages and sessions. Wheel or ↑/↓ scrolls within pages and across their boundaries. Press 0 for the full page |
| B in a PDF | Toggle page thumbnails. Scroll the strip and click a page to jump to it |
| Mouse wheel | Zoom images, change or scroll pages, scroll text or adjust playback volume. Ctrl+wheel zooms PDF pages |
| Drag / double-click | Pan a zoomed image / switch between fit and actual pixels |
| R / Shift+R | Rotate a still image or rendered page left / right |
| T on a still image or PDF | Select words by dragging. Ctrl+A selects all, Ctrl+C copies and Alt+drag pans. Click an underlined PDF link to follow it. Esc exits selection |
| A / C | Edit a mark / change color or text style. Drag to move, drag the blue handle to resize. Enter edits text, Ctrl+D duplicates, Delete removes, [ and ] adjust stroke width |
| D / Ctrl+Z | Draw / undo a mark or edit. The **…** menu has pens, a highlighter, rectangles, arrows and crop |
| X / J / E | Place a text box / sign by hand / draw an ellipse. Enter applies text, Shift+Enter inserts a line, Esc cancels the box. A handwritten signature is a drawing |
| Ctrl+C | Copy the preview image or selected text |
| Right-click a subject / S then click | Copy that subject / preview a transparent cutout. Revert restores the picture |
| V | Toggle a native Office preview and the text excerpt when both are available |
| K / M | Play or pause media or animated GIF / mute media |
| Wheel / … → Audio track | Adjust volume or choose between available audio tracks. Volume and mute carry over to the next file in the same window |
| Drag the timeline | Preview approximate positions while dragging video. Release for a precise seek and return to the previous play or pause state |
| Hover over the timeline | Preview video frames or show an audio waveform. Recordings longer than three minutes use a sampled overview. Decoder support varies |
| T on audio or video | Trim media. Drag the two yellow handles, press K to review, Ctrl+S to save |
| L | Play or stop a local MOV next to a JPEG or HEIC photo with the same base name |
| Ctrl+S | Save a new PNG, PDF, MP4, WAV or M4A copy. Existing names are rejected |
| Ctrl+O / Tab | Choose files / move through controls. Enter activates a focused button |

**Open** uses the registered Windows application for supported document types. **Share** opens the Windows share sheet for the original file. To share edits, first save and select the new copy. Changing files, opening the grid or closing the viewer discards unsaved edits. Edits survive page changes in PDF only.

**Markup and signatures** in the **…** menu lets you save, insert or delete one reusable handwritten signature. Save right after drawing with J to include consecutive pen strokes, or select a single stroke first. Only an explicit save writes the encrypted drawing to `HKCU\Software\LightPreview\SignatureV1` using Windows DPAPI. It provides a visual mark, with no signing certificate. Other annotations stay editable only during this session.

### Optional PDF renderer, text and local OCR

Run `install-pdf.ps1` from the ZIP or the scripts folder once to install a pinned native PDFium library and notices in `%LOCALAPPDATA%\LightPreview\Pdfium-8216`. No Python installation is required. Remove that directory to uninstall. The viewer renders to the display size on its background thread. It redraws the visible region after zooming or resizing, with a limit of 4,194,304 pixels per render. Forms, unsupported pages and installations without PDFium use the Windows renderer. The tray never loads PDFium.

T reads the current page. Ctrl+F searches one page at a time and stops at the next match. A scanned document can take longer to search. Text, source and Office searches cover the preview excerpt. PDFium exposes embedded text and link annotations, including internal page destinations and confirmed HTTP(S) destinations. Windows OCR handles still images, scanned pages and fallback when the library is missing. OCR depends on installed Windows recognition languages and can misread text. Selection is by word, and PDF reading order follows the document.

## What the viewer reads

| Type | Support and limits |
| --- | --- |
| Photos and graphics | Windows Imaging Component with EXIF orientation, animated GIF via GDI+, SVG via Direct2D. JPEG, PNG, BMP, ICO, TIFF and installed codecs such as WebP, HEIF, AVIF and RAW. Supported floating-point images such as JPEG XR can display in HDR in the foreground on an active HDR monitor. This requires normal orientation, extended highlights and at most 12,582,912 decoded pixels. JPEG gain maps require an SDR base, scalar hdrgm XMP parameters including GainMapMax, matching aspect ratio and a file up to 48 MiB. Other encodings fall back to the base image. Editing and export use SDR. Press **1** for actual pixels. Large still images reload the visible area and SVGs redraw from the vector file after zoom or resize. Raster edits and PNG copies retain the 16,384-pixel side and 25,165,824-pixel total limits. SVG copies retain the 2048-pixel side limit |
| Media | Windows Media Foundation plays local audio and video. MP3, WAV, FLAC, AAC, MP4, MOV, MKV, WebM and other formats depend on the installed codecs and Windows edition. Automatic sizing preserves aspect ratio and avoids enlarging small videos. Trimming can copy PCM or float WAV samples and compatible H.264/AAC packets in MP4, M4V and M4A. Packet boundaries must align and video must start on a keyframe without frame reordering. Only the selected audio track is exported. Other supported cuts ask before re-encoding to AAC or H.264/AAC. Windows N editions may require the Media Feature Pack |
| PDF | Native PDFium when installed, with the Windows PDF renderer as fallback. Page navigation and zoom. Markup, rotation and crop are tracked per page. Ctrl+S appends edits to a new copy, preserving the original text and links. Annotations are raster overlays. **Crop is not redaction.** Files over 128 MiB, encrypted, signed and some unusual PDF structures are unsupported for this operation. The separate flattened export renders each page to an image up to 2,800 pixels on its long edge and loses searchable text, links and forms. Esc cancels export. Use **…** for a single-page PNG. No password prompts |
| Text and source code | Read-only selectable text, first 512 KiB. UTF-8, UTF-16 with a BOM and Windows-1252 fallback. HTML, Markdown and scripts are displayed as source |
| Office | DOCX, PPTX and XLSX text extraction up to 64 MiB with an 8 MiB XML budget. When an excerpt is available, unmarked local files can also use installed Office preview handlers for layout. Downloads with a zone marker stay in text mode. Other ZIP-based documents may show a file listing |
| ZIP and folders | Central-directory listing for ZIP, MSIX, APPX and related packages up to 2,000 entries, no extraction or installation. Folder listings stop at 1,000 items and never recurse |
| Fonts and other items | Private TTF/OTF specimen without installing the font. For other types, file details or a Windows thumbnail where available |

### Photo detail and color

The viewer keeps a small first image when possible. After zooming or panning a large photo it reads the visible area on the existing background thread. SVGs render at the window size and redraw from the source after zooming. Each detail surface is limited to 4,194,304 pixels, so a larger viewport may still use interpolation. Rotation, cropping and subject isolation switch to the edited raster. The original file stays untouched.

Compatible embedded RGB profiles, including Display P3 and Adobe RGB, are converted to sRGB for SDR preview and PNG copies. This bounds output to the sRGB gamut. It does not calibrate the display. HDR and animated GIFs follow their separate paths. If the codec cannot use a profile, the viewer falls back to the decoded pixels.

The index sheet accepts up to 512 items and loads at most 12 thumbnails at a time. Subject selection uses local color edges around your click by default. For neural segmentation, run the optional `install-model.ps1` from the ZIP or `scripts` directory. This downloads a 4.6 MB model once into `%LOCALAPPDATA%\LightPreview\Models`. Windows ML runs only on demand. Delete `u2netp.onnx` to remove the model. See [third-party notices](../THIRD_PARTY.md). Fine hair and similar foreground and background colors can be difficult. For a same-name JPEG or HEIC and MOV, the viewer checks limited metadata regions for a shared Apple identifier. A match starts playback in the foreground. Use **L** when no match is found.

### File locations and attachments

File previews support local drives and paths under `\\wsl.localhost` or `\\wsl$` for WSL distributions registered to the Windows user. Open, Share and export destinations require a local Windows drive. Other network paths, many reparse points and cloud-only placeholders are skipped. Space works in Explorer, on the desktop and in compatible native Open and Save As file lists. Dialog support requires an existing, uniquely identified local file. Typed names, virtual locations and custom file pickers are outside this feature. To preview directly from another app, use **Ctrl+Shift+Space** and drop an attachment onto the panel. Support depends on the drag formats exposed by that app. For a copied attachment, use **Ctrl+Alt+Space**, the tray command or `LightPreview.exe --clipboard`. Compatible providers expose files through CF_HDROP, FileGroupDescriptorW/FileContents, PNG, CF_DIB or CF_DIBV5. For virtual files the viewer reads up to 16 entries and 64 MiB in total, uses a temporary folder, disables external Office handlers, Open and Share, and deletes the scratch files on normal exit. A crash can leave temporary files. Plain text and web links are ignored. The app never watches the clipboard.

## Design and privacy

One executable runs in two modes. A small tray process listens for Windows foreground and focus events. It registers Space and Ctrl+Space when an eligible file view has keyboard focus. It rechecks focus before launching the viewer. For Home, UI Automation distinguishes a focused file from filters and headers. Explorer paths come from the Shell selection. In a file dialog the viewer checks the focused row against the local directory shown by Windows. The drop panel and recognition tools run on demand. A separate viewer process loads codecs and owns decoded data, which Windows releases on exit. There is no keyboard logger, service, installer, administrator prompt, telemetry or account. Windows components and explicitly chosen share targets run under the user's existing settings.

When Windows animations are enabled, Explorer previews can expand from the focused item and return to it on close. If the location is unavailable, the viewer can fade in and out. Keyboard input interrupts transitions. Rapid navigation skips the still-image fade. Full screen, maximized windows, remote sessions and large surfaces skip these effects.

The viewer uses one background reader. A newer request clears pending work and invalidates earlier results. The continuous PDF view keeps at most one adjacent page and twelve strip thumbnails. The timeline uses Windows Media Foundation on demand, keeping one small frame or 768 audio peaks. Export runs separately. The application does not overwrite originals or extract archive contents. Treat previews of untrusted files with the same care as other desktop readers. The viewer runs with the current user's permissions.

## Build and test

Use Visual Studio 2022 or later with **Desktop development with C++**, the x64 MSVC toolchain and a recent Windows SDK with C++/WinRT. The Windows 11 x64 build has been tested locally. Windows 10 is a compatibility target.

```powershell
.\scripts\build.bat
.\scripts\package.ps1
```

The build checks native readers, file handling, sizing, navigation and trim ranges, verifies imports and enforces a 768 KiB executable size limit. It prints `TEST_OK` and `BUILD_OK`. Use `build.bat app` to build only the application. Packaging generates a ZIP and SHA-256 sidecar in `dist`, verifies the extracted executable and opens and closes the packaged README.

Run `build\tests.exe --gpu` to check JPEG XR highlight retention and DXGI presentation and resizing on a desktop with a GPU. See [desktop checks](testing.md) in the source tree for the Explorer and keyboard checks.

Optional integration tests use Python with `Pillow`, `python-docx`, `openpyxl`, `reportlab`, `PyMuPDF>=1.24`, and the `ffmpeg` (7+) and `ffprobe` command-line tools on PATH. Run `python scripts/test_formats.py` after the build. It generates isolated fixtures to test multi-page PDF output, cancellation, Office text, MSIX contents, synthetic motion-photo pairs, media streams, duration, resolution and frame rate. These tools are used only for testing.

To run the interactive tests on a Windows desktop, create a **new** fixture directory first. The interactive tests use silent files. The impulse and non-silent AAC fixtures are for decoder and packet tests only.

```powershell
python scripts/test_formats.py --samples build\desktop-fixtures
.\scripts\test-opening.ps1 -Samples .\build\desktop-fixtures
.\scripts\test-viewer.ps1 -Samples .\build\desktop-fixtures
.\scripts\measure.ps1 -Samples .\build\desktop-fixtures -Runs 7
```

See [performance measurements](performance.md) for timings and measurement boundaries. The Windows workflow builds and verifies a portable candidate on each push. It does not create releases, tags or public downloads.

## Source map

- `src/core` contains format classification, size constraints, navigation and trim math.
- `src/platform` contains the tray, Explorer selection, loaders, file export, sharing and media engine.
- `src/ui` contains the native controls, input, drawing, background queue and viewer lifetime.
- `src/tests` contains native tests. `scripts/icon.ps1` regenerates the multi-size icon.
