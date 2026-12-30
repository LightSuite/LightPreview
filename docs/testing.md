# Windows desktop regression checks

Use a desktop session with one copy of the tray process and local test files. Check the path of the running tray before testing a new build. Launching a second tray opens the picker in the existing session.

## Quick media previews and motion

1. Run `python scripts/test_formats.py` with FFmpeg 7 or newer and ffprobe on PATH. Check the portrait thumbnail, selected-track waveform, WAV samples, packet hashes and times for video, audio and combined cuts. A cut between keyframes must leave no output. Check for `PACKETS_OK`.
2. Open small, portrait, anamorphic and 4K clips. Check the aspect ratio in automatic sizing, manual sizing and full screen. Scrub slowly, rapidly and with a single click, both paused and playing. Confirm the clock updates immediately, the released position wins and playback returns to its earlier state.
3. Mute, lower the volume, change files in the same window and check the first sample. Switch between two audio tracks in the menu, then trim a copy. Check that a declined re-encode creates no file and a preexisting destination stays intact.
4. With Windows animations enabled, open a local selection in Explorer, Home and the desktop. Interrupt opening with arrows, Escape and Space. Check focus after close, slow loads and rapid file changes. Repeat with animations disabled and in full screen. Check for a single visible window after each transition.
5. Compare resource use in the viewer and tray separately. Include CPU time, private bytes, GPU engine utilization, dedicated and shared GPU memory, rendered and dropped frames. Use the same screen and files for both builds. Check the viewer after 50 file changes and after closing.

For an active comparison install Python's `psutil` in the test environment. Run `python scripts/measure_media.py --baseline build/old/LightPreview.exe --runs 5 --seconds 5.5 path/to/silent.mp4`, then repeat with `--drag --seconds 2.5`. The script alternates order and outputs one JSON row per launch. Controls time is not a first-frame measurement. GPU counters can be null on unsupported systems. The script only starts and closes the processes it measures.

## Image detail and color

1. Run `python scripts/test_formats.py`. The generated inputs cover a 20,000-pixel panorama, EXIF orientations 1 through 8, a fine SVG rectangle, invalid regions, a linear RGB profile, transparency and malformed profile data.
2. Open a local JPEG and PNG larger than 25,165,824 pixels with a fine pattern. Press 1, wait for detail to appear and capture the client using PrintWindow. Compare the center of the source at native resolution with the area inside the toolbar and footer. Drag a known distance, wait, and compare the shifted crop. Repeat with 0, 1, rapid navigation and a crop. Check that no obsolete tile replaces the new image.
3. Zoom into an SVG with fine lines and transparent areas. Check edges after the gesture ends, resize and verify that copying or saving keeps the export dimensions. Run OCR in a small window with a large text image.
4. Compare SDR JPEG and PNG samples with embedded Display P3 and Adobe RGB profiles to a conversion to sRGB using LittleCMS. Check alpha compositing separately. Use an untagged image, an sRGB image and an HDR file as controls.

## PDF rendering and zoom

1. Generate the integration fixtures and run the native format checks with PDFium installed. Look for `PDF_VIEW_OK` and `PDF_TEXT_OK`. The tests cover aspect fit, width fit, the pixel budget, visible-area rendering, invalid regions and a form that uses Windows PDF.
2. On a raster-only PDF, compare a page in fit mode, at 100% (1), in fit again (0) and in full screen (F11). Wait for the zoom timer to settle. Capture the client area with PrintWindow, exclude the toolbar, footer and margins, and compare its BGR channels to a direct PDFium render into the same rectangle. Use the original document as the reference input.
3. Draw a line, rotate, crop, change pages and return in a larger window. Check the line relative to the **page** edges. Confirm that the saved copy and the flattened export retain the same mark and crop. Check text selection, zoom and OCR in a small window.
4. Repeat with the component absent on a clean installation. Opening, page changes and zoom should still work. Do not remove a user's existing library to simulate this case.

## Opening a preview

Run `scripts/test-opening.ps1` with the local silent samples described in the README. It samples the visible viewer by process ID and window class, records its size and the position of the Open button, and checks for file-specific controls at first visibility. For MP4 the test also checks the video surface. It observes the next 180 ms without requesting a redraw. Use `-ReportOnly` to inspect a baseline or a deliberately slow file.

Repeat with Space and Ctrl+Space from Explorer. Check for an initial blank window, a change of bounds or a moving toolbar. On slow loads the viewer can show loading feedback after 180 ms. Switch to another app before a pending launch completes and check that the viewer does not take focus. Check automatic sizing, saved sizes and maximized previews separately. Window sampling cannot verify a composited frame or the first decoded video frame.

## Selection, page strip, search and timeline

1. Press Space on a local file and return to the same Explorer list. Select another item by mouse and then by keyboard. Check the same viewer updates and the list retains focus. Draw a mark, then change the selection in the list. The marked preview must stay open. Close only after saving any edits.
2. Repeat in native Open and Save As lists. Check that a second Space closes the preview. Verify a space in the file name box, search field and address bar remains an ordinary space. A typed file name alone must never trigger preview.
3. On a two-page PDF press W, then B. Scroll slowly across the gap and back. Scroll the strip independently. Check the current page marker, click a thumbnail and try a rotated or annotated page. Close the strip and press 0. Check automatic size preferences after closing.
4. In the generated PDF type Page 2 in Ctrl+F. Verify the page changes, words are highlighted and Esc returns to the viewer. Check Enter, Shift+Enter, a missing term, a new query while searching and a file change. Repeat with a screenshot and with a Word excerpt. The interactive test checks the PDF jump using the accessible page number. It needs the PDF component or a Windows OCR language that reads the fixture.
5. Use the silent video fixture. Hover at two times and check that the frame changes, the clock follows the cursor and leaving the timeline removes the popup. Enter trim mode, move a handle and change files rapidly. Open silence.wav and verify a flat waveform. The native suite decodes the separate impulse fixture without playing it.

## Text, annotations and attachments

1. Run the PDF component installer, generate fixtures and open the two-page PDF. Press T, drag over the title, and use Ctrl+C. Check Unicode output in an empty editor. Click the underlined web address and cancel the confirmation. Verify that Ctrl+A selects only this page. Try a document with an internal link.
2. Zoom past 200%, pan, crop and rotate the page. Check that letters sharpen after movement and text selection matches the page. Rapidly alternate PgDn and PgUp while zooming. The last requested page must win.
3. Press T on a screenshot or scanned page. Check the recognized words and repeat while offline. Without PDFium, still verify OCR and zoom. No recognition should run when simply opening a photo.
4. Add a text box with X, then use A, drag, resize, Enter, C, Ctrl+D, Delete and Ctrl+Z. Return to the page after navigating away. Save a copy and verify its appearance. The native signature test uses a temporary registry mapping so it cannot replace a saved signature.
5. Run `LightPreview.exe --drop` or press Ctrl+Shift+Space. Drop a local file, a virtual mail attachment and a bitmap from compatible applications. Check Escape, unsupported text, and temporary-file removal. The native test sends synthetic virtual file data directly through IDropTarget and checks that a move is refused.

## Windows 11 Home

1. Open Home in Explorer with both a regular folder and Home open in tabs. Select a file row in Recent. Press Space and verify the title and contents match that file.
2. Press Right and Left. Each step follows the Shell view order. Close with Space. Verify the initial row is still selected. Press Space again without clicking and confirm the same file opens.
3. Repeat for a Recommended card. Check Ctrl+Space opens full screen, Esc leaves full screen, and Space closes. Also try a file name with hidden extensions.
4. Move keyboard focus from a file to a filter and a section header. Space must activate the focused control. In Search, the address bar and an in-place rename field, a space must be typed normally. Cancel any edits.
5. Return to a regular folder. With one selected item, the arrow keys should update Explorer’s selection. With two or more items, the viewer should cycle within the selection. Check Ctrl+Enter, Enter, F5 and Esc.
6. Pause from the tray, test that Explorer handles Space itself, then resume. Switch to another application and confirm Space is released.

## Window size and PDF reading

1. Open a PDF and select **… → Restore automatic window size**. Compare portrait and landscape pages. Confirm the window stays inside the work area and the whole page fits.
2. Toggle W, scroll from the top through the next page and back, then close and reopen. Confirm width mode is still active. Press 0 to fit the page and 1 for 100%.
3. Resize a PDF, switch to an image with the arrow keys, resize that window differently and go back. Check both sizes again after closing and reopening. Move to another monitor and verify that stored dimensions scale with DPI and fit its work area.
4. Check maximize, F11 twice, close, reopen and restore. The last normal size should return. Repeat with Ctrl+Space and close directly from full screen. Reset each group independently and confirm no saved size remains for it.
5. On a small screen, verify the Ancho / Width button remains visible. Zoom, crop and annotate a PDF, then confirm the drawing matches the selected page location.

### Reference measurements

Measured with the macOS 27.2.1 Quick Look tool (`qlmanage -p`) using generated PDFs on a 1512 × 982 pt screen. The usable area was 1512 × 949 pt. These are observed outer bounds on one Mac. They are not a specification for every display.

| PDF fixture | Panel in points |
| --- | --- |
| A4 portrait | 541 × 793 |
| US Letter portrait | 592 × 793 |
| A4 landscape | 962 × 713 |
| 16∶9 slide | 962 × 576 |
| Square | 762 × 793 |
| Four A4 portrait pages | 651 × 793 |

The Windows sizing rule fits the current page into a region up to 80% of the usable height. It reserves space for the native frame and controls separately. The PDF width limit scales with work area height to keep wide pages comfortable on ultrawide monitors. The optional thumbnail strip uses space within the existing window.

## Content

- Edit a PDF on two pages. Go back to the first page, check that strokes align, then save to a new PDF. Reopen and check both pages and the source. Revert should affect only one page. Esc during export should leave no partial file.
- On a machine with Office, open a multi-page DOCX and scroll with the wheel and Page Down. Toggle V twice and close with Space. Repeat with a spreadsheet and presentation. A test file carrying a Zone.Identifier stream should stay in text mode.
- In a photo with two objects, press S and click the one away from the center. Save a PNG and verify transparency. Try the same area after zooming. Right-click the object to copy it directly when testing clipboard integration.
- A Live Photo pair with the same stem and matching metadata should play once and return to the still. A different ID should leave the still on screen until L is pressed.
- With Windows HDR enabled on a compatible display, open an extended-range JPEG XR. Check the HDR label and highlights. Switch focus, move to an SDR display and start drawing to check SDR fallback.


## Candidate checks

- Sign-in and audio. Enable Start with Windows once, confirm the quoted path in the current user's Run key, and check that Task Manager has not disabled the entry. After a normal sign-in, look for one tray process. With a silent movie, verify that the playhead stops on focus loss by default and continues when the tray option is cleared.
- Markup. Use X, type spaces and accented letters, insert a second line with Shift+Enter and apply with Enter. Test Esc separately. Sign using J, add an ellipse using E, rotate and crop. Check the saved result in a second reader. Confirm the original PDF text and links survive two saves. The separate flattened export should contain only page images.
- Attachments. Use a test provider exposing a local file, a virtual attachment or an inline image. Copy, then use Ctrl+Alt+Space. Confirm a plain web link does not open. Temporary items should offer neither Open nor Share. Check removal on close. The native suite uses local data objects and leaves the clipboard untouched.
- Repeated navigation. Generate silent fixtures using the README instructions. Run `scripts/test-viewer.ps1` in a desktop session. It launches the viewer, requests full image detail, starts video, opens a PDF, loads thumbnails, switches files rapidly and closes a running slideshow. A nonzero exit code fails the run.
- Subject recognition. After installing the optional model, run `build\tests.exe --model C:\path\to\sample.jpg` with a clear foreground object. Also test the built-in selection without the model. The script does not download a model as part of the build.
