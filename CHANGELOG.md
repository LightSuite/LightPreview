# Light Preview changes

## 0.5.4

- Fit video automatically and preserve display proportions. Show small clips at natural size in automatically sized windows.
- Coalesce seeks while dragging, use a precise seek on release and preserve playback state. Generate rotated, filtered video thumbnails on demand.
- Carry volume and mute between files in one viewer. Choose an audio track from the menu when a file has more than one.
- Copy compatible WAV samples and aligned H.264 or AAC packets to a new file. Ask before re-encoding a supported cut.
- Animate Explorer previews through DirectComposition when Windows allows motion. Keyboard input can interrupt a transition.

## 0.5.3 · Release candidate

- Recover original detail in oversized photos after zoom and pan. Honor EXIF orientation and use the original dimensions for the 100% command.
- Render SVGs at the preview size and redraw the visible region from vector data after zooming. Keep copy, editing and OCR resolution independent of the initial window.
- Convert supported embedded RGB profiles to sRGB. Apply common matrix profiles in the decoder buffer, preserve alpha and use Windows color management for more complex profiles.

## 0.5.2 · Release candidate

- Render PDFs at the displayed size with the optional PDFium component. Reuse Windows PDF when the component is unavailable, a page fails or the document has form fields.
- Refresh the visible area after zooming in or out, resizing or entering full screen. Keep the same pixel limit for the detail view.
- Keep annotation and crop coordinates independent of preview resolution. Render small scanned pages separately for OCR on demand.

## 0.5.1 · Release candidate

- Size the first preview and lay out its controls before showing it. Show loading feedback if a file takes longer than 180 ms.
- Keep the toolbar in place while Windows resolves the default application name.
- Show the video surface from the start while the decoder initializes.

## 0.5.0 · Release candidate

- Follow selection changes in the originating Explorer window without polling. Pause automatic changes while editing.
- Show the next PDF page while scrolling in width mode (W). Toggle a clickable page strip with B.
- Search with Ctrl+F across PDF pages, still images, text, code and available Office excerpts. Highlight matches and navigate in either direction.
- Preview selected local files with Space in compatible native Open and Save As dialogs.
- Show video frames and audio waveforms while using the timeline. Load the decoder on demand and cancel obsolete requests.

## 0.4.0 · Release candidate

- Select and copy text on PDF pages and follow embedded links with the optional native PDFium component. Refresh fine detail at high zoom by rendering the visible region only.
- Recognize text in photos and scanned pages locally with Windows OCR.
- Move, resize, duplicate, restyle and remove marks. Edit existing text boxes. Save a handwritten signature for reuse with Windows user-level encryption.
- Drag attachments directly from compatible apps to the Ctrl+Shift+Space panel. Preserve the previous clipboard shortcut.
- Overlap decoding with window creation. Release PDF render resources between page changes, discard superseded requests and keep the last painting visible during short transitions.

## 0.3.0 · Release candidate

- Preview selections from Windows Explorer, Home and the desktop. Set independent window sizes for PDF and other files, including fit to width.
- Choose whether to launch at sign-in and whether media pauses when another window gets focus.
- Save a PDF copy with its original text and links intact on supported files. Flattening is a separate export. Cropping changes the visible area and does not redact content.
- Add text, freehand signatures and ellipses. Use optional local subject segmentation and copy a transparent foreground.
- Preview copied attachments and images with Ctrl+Alt+Space. Keep Space available in text editors and conversations.
- Read supported HDR gain maps and recognize more matching JPEG/HEIC and MOV pairs.
- Scale large JPEGs during decoding, restore detail for editing, and render PDF pages into an application-owned surface.
- Add automated checks for repeated PDF saves, temporary attachments, mixed media navigation and clean shutdown.
