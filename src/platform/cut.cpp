#include "windows.h"
#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <mfreadwrite.h>

namespace lp {
namespace {
// Copy complete interleaved sample frames. Never decode or allocate a track-sized buffer.
bool waveCopy(const Path& path, const Path& out, Range range) {
    ComPtr<IStream> source;
    if (FAILED(
            SHCreateStreamOnFileEx(path.c_str(), STGM_READ | STGM_SHARE_DENY_NONE, 0, FALSE, nullptr, &source)))
        return false;
    auto read = [&](void* p, ULONG n) {
        ULONG got{};
        return SUCCEEDED(source->Read(p, n, &got)) && got == n;
    };
    auto seek = [&](uint64_t n) {
        LARGE_INTEGER pos{};
        pos.QuadPart = n;
        return SUCCEEDED(source->Seek(pos, STREAM_SEEK_SET, nullptr));
    };
    DWORD header[3]{};
    if (!read(header, sizeof(header)) || header[0] != 0x46464952 || header[2] != 0x45564157) return false;
    uint64_t limit = uint64_t(header[1]) + 8;
    WAVEFORMATEXTENSIBLE fmt{};
    DWORD len{}, bytes{};
    for (uint64_t pos = 12; pos + 8 <= limit;) {
        DWORD chunk[2]{};
        if (!seek(pos) || !read(chunk, 8) || chunk[1] > limit - pos - 8) return false;
        if (chunk[0] == 0x20746d66) {
            len = chunk[1];
            if ((len != 16 && len != 18 && len != 40) || !read(&fmt, len)) return false;
        } else if (chunk[0] == 0x61746164) {
            bytes = chunk[1];
            break;
        }
        pos += 8ull + chunk[1] + (chunk[1] & 1);
    }
    const auto& f = fmt.Format;
    if (!len || !bytes || !f.nSamplesPerSec || !f.nBlockAlign || !f.nChannels || !f.wBitsPerSample ||
        f.wBitsPerSample % 8 || f.wBitsPerSample / 8 * f.nChannels != f.nBlockAlign ||
        (f.wFormatTag != WAVE_FORMAT_PCM && f.wFormatTag != WAVE_FORMAT_IEEE_FLOAT &&
         !(f.wFormatTag == WAVE_FORMAT_EXTENSIBLE && len == 40 && f.cbSize == 22 &&
           (fmt.SubFormat == MFAudioFormat_PCM || fmt.SubFormat == MFAudioFormat_Float))))
        return false;
    auto offset = [&](double time) {
        return DWORD(std::min(std::round(time * f.nSamplesPerSec), double(bytes / f.nBlockAlign))) *
               f.nBlockAlign;
    };
    auto first = offset(range.start), end = offset(range.end);
    if (first >= end) return false;
    LARGE_INTEGER skip{};
    skip.QuadPart = first;
    if (FAILED(source->Seek(skip, STREAM_SEEK_CUR, nullptr))) return false;
    DWORD size = end - first;
    if (size > 0xffffff00u) return false;
    header[1] = 20 + len + size + (size & 1);
    DWORD format[]{0x20746d66, len}, data[]{0x61746164, size};
    ComPtr<IStream> output;
    if (FAILED(SHCreateStreamOnFileEx(out.c_str(), STGM_WRITE | STGM_SHARE_EXCLUSIVE | STGM_FAILIFTHERE,
                                      FILE_ATTRIBUTE_NORMAL, TRUE, nullptr, &output)))
        return false;
    auto write = [&](const void* p, ULONG n) {
        ULONG done{};
        return SUCCEEDED(output->Write(p, n, &done)) && done == n;
    };
    ULARGE_INTEGER count{}, copied{};
    count.QuadPart = size;
    if (write(header, sizeof(header)) && write(format, 8) && write(&fmt, len) && write(data, 8) &&
        SUCCEEDED(source->CopyTo(output.Get(), count, nullptr, &copied)) && copied.QuadPart == size &&
        (!(size & 1) || write("", 1)) && SUCCEEDED(output->Commit(STGC_DEFAULT)))
        return true;
    output.Reset();
    DeleteFileW(out.c_str());
    return false;
}

// Media Foundation can expose AAC pre-roll as an ordinary packet at time
// zero. Read just the container timing boxes before opening its source reader.
// Accept the common single 1024-sample edit, reject other nontrivial edits.
struct BoxReader {
    IMFByteStream* input{};
    unsigned budget = 512;
    struct Atom {
        UINT64 start{}, end{};
    };
    bool read(UINT64 offset, void* buffer, ULONG size) {
        ULONG got{};
        return SUCCEEDED(input->SetCurrentPosition(offset)) &&
               SUCCEEDED(input->Read(static_cast<BYTE*>(buffer), size, &got)) && got == size;
    }
    bool find(Atom parent, const char* tag, Atom& result) {
        result = {};
        while (parent.start < parent.end) {
            DWORD header[2]{};
            if (!budget || parent.end - parent.start < 8 || !read(parent.start, header, 8)) return false;
            --budget;
            UINT64 size = _byteswap_ulong(header[0]);
            unsigned skip = 8;
            if (size == 1) {
                if (parent.end - parent.start < 16 || !read(parent.start + 8, &size, 8)) return false;
                size = _byteswap_uint64(size);
                skip = 16;
            }
            if (size < skip || size > parent.end - parent.start) return false;
            if (!memcmp(header + 1, tag, 4)) {
                result = {parent.start + skip, parent.start + size};
                return true;
            }
            parent.start += size;
        }
        return true;
    }
    // The Windows MPEG-4 source may enumerate audio in a different order
    // from the file. Accept only a common edit across all audio tracks,
    // then use the selected stream's own timescale.
    unsigned rates[128]{};
    unsigned audioTracks{}, edits{};
    bool parse(IMFByteStream* stream) {
        input = stream;
        Atom root{}, movie{}, track{};
        if (FAILED(input->GetLength(&root.end)) || !find(root, "moov", movie) || !movie.end) return false;
        for (;;) {
            if (!find(movie, "trak", track)) return false;
            if (!track.end) break;
            movie.start = track.end;
            Atom media{}, handler{}, edit{}, list{};
            char kind[4]{};
            if (!find(track, "mdia", media) || !find(media, "hdlr", handler) ||
                handler.end - handler.start < 12 || !read(handler.start + 8, kind, 4))
                return false;
            bool sound = !memcmp(kind, "soun", 4);
            if (sound && ++audioTracks > ARRAYSIZE(rates)) return false;
            if (!find(track, "edts", edit)) return false;
            if (!edit.end) continue;
            DWORD words[5]{};
            if (!find(edit, "elst", list) || list.end - list.start != sizeof(words) ||
                !read(list.start, words, sizeof(words)) || words[0] || _byteswap_ulong(words[1]) != 1 ||
                _byteswap_ulong(words[4]) != 65536)
                return false;
            auto start = _byteswap_ulong(words[3]);
            if (!start) continue;
            if (!sound || start != 1024) return false;
            Atom mdhd{};
            if (!find(media, "mdhd", mdhd) || mdhd.end - mdhd.start < 16 || !read(mdhd.start, words, 16) ||
                words[0])
                return false;
            rates[edits] = _byteswap_ulong(words[3]);
            if (!rates[edits++]) return false;
        }
        return (!edits || edits == audioTracks) && SUCCEEDED(input->SetCurrentPosition(0));
    }
};

struct Stream {
    ComPtr<IMFMediaType> type;
    DWORD index{}, target{};
    LONGLONG next{};
    bool video{}, wrote{}, done{};
};
constexpr DWORD anyStream = DWORD(MF_SOURCE_READER_ANY_STREAM);
constexpr LONGLONG ticks = 10000000;
bool remux(IMFSourceReader* reader, IMFByteStream* output, Range range, bool video, unsigned audioIndex,
           const BoxReader& timing) {
    unsigned priming{};
    Stream streams[2]{};
    unsigned count = 0, audioCount = 0;
    bool gotVideo = false;
    if (FAILED(reader->SetStreamSelection(DWORD(MF_SOURCE_READER_ALL_STREAMS), FALSE))) return false;
    for (DWORD index = 0; index < 128; index++) {
        ComPtr<IMFMediaType> type;
        auto hr = reader->GetNativeMediaType(index, 0, &type);
        if (hr == MF_E_INVALIDSTREAMNUMBER) break;
        GUID major{}, sub{};
        if (FAILED(hr) || FAILED(type->GetMajorType(&major)) || FAILED(type->GetGUID(MF_MT_SUBTYPE, &sub)))
            return false;
        bool movie = major == MFMediaType_Video;
        if (movie) {
            if (!video || gotVideo || sub != MFVideoFormat_H264 ||
                MFGetAttributeUINT32(type.Get(), MF_MT_VIDEO_ROTATION, 0))
                return false;
            gotVideo = true;
        } else if (major == MFMediaType_Audio) {
            if (audioCount++ != audioIndex) continue;
            if (sub != MFAudioFormat_AAC) return false;
            if (timing.edits) {
                priming = MFGetAttributeUINT32(type.Get(), MF_MT_AUDIO_SAMPLES_PER_SECOND, 0);
                auto end = timing.rates + timing.edits;
                if (!priming || std::find(timing.rates, end, priming) == end) return false;
            }
        } else
            return false;
        if (count == 2 || FAILED(reader->SetStreamSelection(index, TRUE)) ||
            FAILED(reader->SetCurrentMediaType(index, nullptr, type.Get())))
            return false;
        auto& s = streams[count++];
        s.type = type;
        s.index = index;
        s.video = movie;
    }
    if (!count || gotVideo != video || audioCount != timing.audioTracks ||
        (audioCount && audioIndex >= audioCount))
        return false;
    ComPtr<IMFAttributes> settings;
    ComPtr<IMFSinkWriter> sink;
    if (FAILED(MFCreateAttributes(&settings, 2)) ||
        FAILED(settings->SetGUID(MF_TRANSCODE_CONTAINERTYPE, MFTranscodeContainerType_MPEG4)) ||
        FAILED(settings->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE)) ||
        FAILED(MFCreateSinkWriterFromURL(nullptr, output, settings.Get(), &sink)))
        return false;
    for (unsigned i = 0; i < count; i++) {
        auto& s = streams[i];
        if (FAILED(sink->AddStream(s.type.Get(), &s.target)) ||
            FAILED(sink->SetInputMediaType(s.target, s.type.Get(), nullptr)))
            return false;
    }
    LONGLONG start = std::llround(range.start * ticks), end = std::llround(range.end * ticks);
    if (start > 0) {
        PROPVARIANT p{};
        p.vt = VT_I8;
        p.hVal.QuadPart = start;
        if (FAILED(reader->SetCurrentPosition(GUID_NULL, p))) return false;
    }
    if (FAILED(sink->BeginWriting())) return false;
    // Only continuous presentation-order samples on exact packet boundaries.
    // Never round a cut to another keyframe or leave a broken prediction chain.
    unsigned remaining = count;
    while (remaining) {
        DWORD stream{}, flags{};
        LONGLONG stamp{};
        ComPtr<IMFSample> sample;
        if (FAILED(reader->ReadSample(anyStream, 0, &stream, &flags, &stamp, &sample)) ||
            flags & (MF_SOURCE_READERF_ERROR | MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED |
                     MF_SOURCE_READERF_STREAMTICK))
            return false;
        auto s = std::find_if(streams, streams + count, [&](const Stream& x) { return x.index == stream; });
        if (s == streams + count || flags & MF_SOURCE_READERF_ENDOFSTREAM || !sample) return false;
        if (stamp < -ticks * 60 || stamp > end + ticks * 60) return false;
        auto rawStamp = stamp;
        if (priming && !s->video) stamp -= std::llround(1024. * ticks / priming);
        if (s->done || stamp < start - 2) continue;
        LONGLONG duration{};
        if (std::abs(stamp - (s->wrote ? s->next : start)) > 2 ||
            FAILED(sample->GetSampleDuration(&duration)) || duration <= 0 || duration > end - stamp + 2)
            return false;
        if (!s->wrote && s->video && !MFGetAttributeUINT32(sample.Get(), MFSampleExtension_CleanPoint, 0))
            return false;
        UINT64 decode{};
        if (SUCCEEDED(sample->GetUINT64(MFSampleExtension_DecodeTimestamp, &decode))) {
            if (decode > UINT64(end + ticks * 60) || std::abs(LONGLONG(decode) - rawStamp) > 2) return false;
            sample->DeleteItem(MFSampleExtension_DecodeTimestamp);
        }
        if (FAILED(sample->SetSampleTime(std::max<LONGLONG>(0, stamp - start))) ||
            FAILED(sink->WriteSample(s->target, sample.Get())))
            return false;
        s->wrote = true;
        s->next = stamp + duration;
        if (std::abs(s->next - end) <= 2) {
            s->done = true;
            --remaining;
            if (remaining && FAILED(reader->SetStreamSelection(stream, FALSE))) return false;
        }
    }
    return SUCCEEDED(sink->Finalize());
}
} // namespace

bool copyRange(const Path& path, const Path& out, Range range, bool video, unsigned audioIndex) {
    if (!(range.start >= 0 && range.end > range.start && range.end < 1.e9)) return false;
    auto ext = extension(path);
    if (!video && ext == L"wav" && extension(out) == L"wav") return waveCopy(path, out, range);
    if (!oneOf(L"mp4 m4a m4v", ext) || extension(out) != (video ? L"mp4" : L"m4a")) return false;
    HMODULE dll = LoadLibraryExW(L"mfreadwrite.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!dll) return false;
    bool ok = false;
    if (SUCCEEDED(MFStartup(MF_VERSION))) {
        BoxReader timing{};
        ComPtr<IMFByteStream> input, output;
        ComPtr<IMFSourceReader> reader;
        if (SUCCEEDED(MFCreateFile(MF_ACCESSMODE_READ, MF_OPENMODE_FAIL_IF_NOT_EXIST, MF_FILEFLAGS_NONE,
                                   path.c_str(), &input)) &&
            timing.parse(input.Get()) &&
            SUCCEEDED(MFCreateSourceReaderFromByteStream(input.Get(), nullptr, &reader)) &&
            SUCCEEDED(MFCreateFile(MF_ACCESSMODE_WRITE, MF_OPENMODE_FAIL_IF_EXIST, MF_FILEFLAGS_NONE,
                                   out.c_str(), &output))) {
            ok = remux(reader.Get(), output.Get(), range, video, audioIndex, timing);
            output->Close();
            output.Reset();
            if (!ok) DeleteFileW(out.c_str());
        }
        reader.Reset();
        input.Reset();
        MFShutdown();
    }
    FreeLibrary(dll);
    return ok;
}
} // namespace lp
