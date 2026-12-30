# Third-party notices

Light Preview includes puff 2.3 by Mark Adler to read compressed PDF object and cross-reference streams. The original files are in `third_party/puff` from [zlib v1.3.1](https://github.com/madler/zlib/tree/v1.3.1/contrib/puff).

```
puff.h
  Copyright (C) 2002-2013 Mark Adler, all rights reserved
  version 2.3, 21 Jan 2013

  This software is provided 'as-is', without any express or implied
  warranty.  In no event will the author be held liable for any damages
  arising from the use of this software.

  Permission is granted to anyone to use this software for any purpose,
  including commercial applications, and to alter it and redistribute it
  freely, subject to the following restrictions:

  1. The origin of this software must not be misrepresented; you must not
     claim that you wrote the original software. If you use this software
     in a product, an acknowledgment in the product documentation would be
     appreciated but is not required.
  2. Altered source versions must be plainly marked as such, and must not be
     misrepresented as being the original software.
  3. This notice may not be removed or altered from any source distribution.

  Mark Adler    madler@alumni.caltech.edu
```

## Optional PDF renderer and text component

The portable executable and ZIP do not redistribute PDFium. `install-pdf.ps1` extracts the native DLL and license notices from the Windows x64 [pypdfium2 5.16.1 distribution](https://pypi.org/project/pypdfium2/5.16.1/). It verifies SHA-256 for both the archive and the DLL, and accepts a local archive via `-Archive`. See the installed notices in `%LOCALAPPDATA%\LightPreview\Pdfium-8216` for the [PDFium license](https://pdfium.googlesource.com/pdfium/+/main/LICENSE) and component attributions.

## Optional local model

The application and ZIP contain no model weights. The optional install script retrieves [U²-NetP](https://github.com/xuebinqin/U-2-Net) in ONNX format from the [rembg model release](https://github.com/danielgatis/rembg/releases/tag/v0.0.0) and verifies its SHA-256 digest before installation. See the upstream projects for usage terms and attribution. The script requires Internet access. Inference runs locally through Windows ML.
