"""Optional end-to-end checks. The portable application has no Python or FFmpeg dependency."""
import argparse
import json
import os
import fitz
import shutil
import subprocess
import tempfile
import wave
import zipfile
from pathlib import Path

from PIL import Image, ImageCms
from docx import Document
from openpyxl import Workbook
from reportlab.pdfgen import canvas

PROJECT = Path(__file__).resolve().parents[1]


def fixtures(folder):
    pdf = canvas.Canvas(str(folder / "two pages.pdf"))
    for page in range(1, 3):
        pdf.bookmarkPage(f"p{page}")
        pdf.setFont("Helvetica-Bold", 26)
        pdf.drawString(50, 760, "Light Preview")
        pdf.setFont("Helvetica", 17)
        pdf.drawString(50, 710, f"Preview test - Page {page}")
        pdf.linkURL("https://example.org/", (50, 700, 140, 730))
        if page == 1:
            pdf.drawString(50, 650, "Next page")
            pdf.linkRect("", "p2", (50, 645, 150, 670), thickness=0)
            pdf.linkURL("file:///ignored", (50, 600, 130, 620))
        pdf.showPage()
    pdf.save()
    form = canvas.Canvas(str(folder / "form.pdf"))
    form.drawString(50, 780, "Native form fallback")
    form.acroForm.textfield(name="field", value="Hello", x=50, y=700, width=140, height=32)
    form.showPage()
    form.save()
    with fitz.open(folder / "two pages.pdf") as doc:
        doc.save(folder / "compressed.pdf", use_objstms=1, deflate=True)
    (folder / "invalid.pdf").write_bytes(b"%PDF-1.4\nstartxref\n0\n%%EOF")
    (folder / "signature.pdf").write_bytes((folder / "two pages.pdf").read_bytes()+b"\n% /ByteRange")
    doc = Document()
    doc.add_heading("Hello from Word")
    doc.add_paragraph("Light Preview")
    doc.save(folder / "sample.docx")
    workbook = Workbook()
    workbook.active.append(["Hello from Excel", "Light Preview", 42])
    workbook.save(folder / "sample.xlsx")
    with zipfile.ZipFile(folder / "test.zip", "w", zipfile.ZIP_DEFLATED) as archive:
        archive.writestr("light.txt", b"123")
    with zipfile.ZipFile(folder / "test.msix", "w") as archive:
        archive.writestr("AppxManifest.xml", b"<Package/>")
    with wave.open(str(folder / "silence.wav"), "w") as audio:
        audio.setparams((1, 2, 44100, 0, "NONE", "NONE"))
        audio.writeframes(b"\0\0" * (44100 * 8))
    # For decoder tests only. The interactive scripts use silence.wav.
    with wave.open(str(folder / "impulse.wav"), "w") as audio:
        audio.setparams((1, 2, 8000, 0, "NONE", "NONE"))
        audio.writeframes(b"\0\0" * 32000 + b"\0\x70" + b"\0\0" * 31999)
    shutil.copyfile(PROJECT / "assets/icon.svg", folder / "eye.svg")
    # A thin panorama exceeds the side limit without needing a huge test asset.
    strip = Image.new('RGB', (20000, 64), 'white')
    strip.paste((210, 52, 17), (5000, 8, 5100, 32))
    strip.save(folder / 'panorama.png')
    for i in range(1, 9):
        exif = Image.Exif()
        exif[274] = i
        strip.save(folder / f'oriented{i}.jpg', quality=95, subsampling=0, exif=exif)
    (folder / 'detail.svg').write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">'
        '<rect x="25" y="50" width=".1" height="25" fill="#db5424"/></svg>')
    # Replace the three tone curves of a generated sRGB profile with linear gamma.
    # The gray patch should then display near 137 rather than the stored value 64.
    icc = bytearray(ImageCms.ImageCmsProfile(ImageCms.createProfile('sRGB')).tobytes())
    for entry in range(132, 132 + 12 * int.from_bytes(icc[128:132], 'big'), 12):
        if bytes(icc[entry:entry + 4]) in (b'rTRC', b'gTRC', b'bTRC'):
            offset = int.from_bytes(icc[entry+4:entry+8], 'big')
            icc[offset:offset + 16] = b'para' + bytes(8) + (65536).to_bytes(4, 'big')
    patch = Image.new('RGB', (800, 600), (64, 64, 64))
    patch.save(folder / 'linear.jpg', icc_profile=bytes(icc), quality=99)
    patch.putalpha(128)
    patch.save(folder / 'linear.png', icc_profile=bytes(icc))
    patch.save(folder / 'bad-profile.png', icc_profile=bytes(150))
    source = ["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=size=640x360:rate=24"]
    subprocess.run(source + ["-frames:v", "1", folder / "photo.jpg"], check=True)
    subprocess.run(source + ["-t", "1", folder / "sample.gif"], check=True)
    subprocess.run(source + ["-f", "lavfi", "-i", "anullsrc=r=44100:cl=stereo", "-t", "7",
                             "-c:v", "libx264", "-c:a", "aac", folder / "test.mp4"], check=True)

    subprocess.run(["ffmpeg", "-v", "error", "-display_rotation", "90", "-i", folder / "test.mp4",
                    "-c", "copy", folder / "portrait.mp4"], check=True)
    subprocess.run(source + ["-t", "6", "-c:v", "libx264", "-bf", "0", "-g", "24", "-sc_threshold", "0",
                             folder / "aligned.mp4"], check=True)
    # Low-level noise makes an off-by-one AAC packet detectable. Never used in playback tests.
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "aevalsrc=0.05*random(0):s=48000:d=6",
                    "-ac", "2", "-c:a", "aac", folder / "aligned.m4a"], check=True)
    subprocess.run(["ffmpeg", "-v", "error", "-i", folder / "aligned.mp4", "-i", folder / "aligned.m4a",
                    "-c", "copy", folder / "aligned-av.mp4"], check=True)

    subprocess.run(["ffmpeg", "-v", "error", "-i", folder / "test.mp4", "-i", folder / "aligned.m4a",
                    "-map", "0:a:0", "-map", "1:a:0", "-c", "copy", folder / "tracks.m4a"], check=True)

    # Synthetic metadata tests both the presence of a matching ID and the manual fallback.
    identifier = 'abcdef01-2222-3333-4444-555555555555'
    still = (folder / "photo.jpg").read_bytes()
    def with_xmp(jpeg, metadata):
        data = b"http://ns.adobe.com/xap/1.0/\x00" + metadata
        return jpeg[:2] + b"\xff\xe1" + (len(data)+2).to_bytes(2,"big") + data + jpeg[2:]
    base = with_xmp(still, b'<rdf:Description hdrgm:Version="1.0"/>')
    gain = with_xmp(still, b'<rdf:Description hdrgm:Version="1.0" hdrgm:GainMapMax="2"/>')
    (folder / "gainmap.jpg").write_bytes(base + gain)
    (folder / "invalid.jpg").write_bytes(base + gain.replace(b'GainMapMax="2"', b'GainMapMax="?"'))
    note = b"Apple iOS\x00" + identifier.upper().encode("ascii")
    (folder / "paired.jpg").write_bytes(still[:2] + b"\xff\xef" + (len(note) + 2).to_bytes(2, "big")
                                       + note + still[2:])
    subprocess.run(["ffmpeg", "-v", "error", "-i", folder / "test.mp4", "-t", "2", "-c", "copy",
                    "-metadata", "com.apple.quicktime.content.identifier=" + identifier,
                    "-movflags", "use_metadata_tags", folder / "paired.mov"], check=True)
    shutil.copyfile(folder / "paired.mov", folder / "photo.mov")


def streams(path):
    result = subprocess.check_output(["ffprobe", "-v", "error", "-show_streams", "-of", "json", path])
    tracks = json.loads(result)["streams"]
    if any(abs(float(track["duration"]) - 2) > 0.09 for track in tracks):
        raise ValueError(f"Incorrect trim duration in {path}")
    return {track["codec_type"]: track for track in tracks}


def check_packets(original, result, start, end):
    def packets(path):
        info = subprocess.check_output(["ffprobe", "-v", "error", "-show_packets", "-show_data_hash",
                                        "sha256", "-of", "json", path])
        return json.loads(info)["packets"]
    source, copied = packets(original), packets(result)
    tracks = {p["stream_index"] for p in source}
    if tracks != {p["stream_index"] for p in copied}:
        raise ValueError("Lost media track")
    for track in tracks:
        expected = [p for p in source if p["stream_index"] == track and start <= float(p["pts_time"]) < end]
        actual = [p for p in copied if p["stream_index"] == track]
        if not expected or len(expected) != len(actual):
            raise ValueError(f"Packet count mismatch for {result}")
        for before, after in zip(expected, actual):
            if (before["data_hash"] != after["data_hash"] or
                    abs(float(before["pts_time"]) - start - float(after["pts_time"])) > .001):
                raise ValueError(f"Packet or timestamp mismatch for {result} at {after['pts_time']}")


def check():
    with tempfile.TemporaryDirectory(prefix="Light Preview ") as tmp:
        folder = Path(tmp)
        fixtures(folder)
        subprocess.run([PROJECT / "build/tests.exe", folder], check=True, timeout=90)
        for filename in ("two pages.pdf", "compressed.pdf"):
            original = folder / filename
            revised = folder / ("edited-" + filename)
            if not revised.read_bytes().startswith(original.read_bytes()):
                raise ValueError("Original PDF data changed")
            with fitz.open(revised) as doc:
                if doc.is_repaired or "Light Preview" not in doc[0].get_text():
                    raise ValueError("PDF lost its text or required repair")
                if not doc[0].get_links() or doc[1].rotation != 90 or abs(doc[1].rect.width/doc[1].rect.height - 2) > 0.01:
                    raise ValueError("Lost PDF link or incorrect rotation/crop")
            with fitz.open(folder / ("second-" + filename)) as doc:
                if doc.is_repaired or "Light Preview" not in doc[0].get_text() or not doc[0].get_links():
                    raise ValueError("Saving a second revision lost original content")
        with wave.open(str(folder / "impulse.wav")) as src, wave.open(str(folder / "copy.wav")) as dst:
            src.setpos(8000)
            if dst.getnframes() != 16000 or src.readframes(16000) != dst.readframes(16000):
                raise ValueError("WAV samples changed")
        for name, start, end in ((".mp4", 1, 3), (".m4a", 1.28, 3.84), ("-av.mp4", 0, 8/3)):
            check_packets(folder / ("aligned" + name), folder / ("copy" + name), start, end)
        check_packets(folder / "aligned.m4a", folder / "track-two.m4a", 1.28, 3.84)
        print("PACKETS_OK")
        sound = streams(folder / "result.m4a")
        movie = streams(folder / "result.mp4")
        if set(sound) != {"audio"} or sound["audio"]["codec_name"] != "aac":
            raise ValueError("Expected an audio-only AAC file")
        video = movie["video"]
        if (video["width"], video["height"], video["avg_frame_rate"]) != (640, 360, "24/1"):
            raise ValueError("Source resolution or frame rate changed")
        if video["codec_name"] != "h264" or movie["audio"]["codec_name"] != "aac":
            raise ValueError("Expected H.264 and AAC")
        print("FORMATS_OK")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--samples", type=Path, help="Generate fixtures. Use only silence.wav and test.mp4 for media playback.")
    args = parser.parse_args()
    if args.samples:
        args.samples.mkdir(parents=True, exist_ok=False)
        fixtures(args.samples)
        desktop = Path(os.environ["WINDIR"]) / "Web/Wallpaper/Windows/img0.jpg"
        if desktop.is_file():
            shutil.copyfile(desktop, args.samples / "photo.jpg")
        (args.samples / "prueba.txt").write_text("Light Preview - sample text for the performance test.\r\n", encoding="utf-8")
    else:
        check()
