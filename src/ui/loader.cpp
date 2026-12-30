#include "view.h"
#include "../platform/office.h"
#include <roapi.h>

namespace lp {
// Replay edits with the same geometry as the main page. Retain only the
// requested preview size in the strip and the adjacent-page cache.
static Bitmap previewPage(const Request& item, unsigned side) {
    Content other;
    auto& changes = item.task->edits;
    if (!changes) {
        Request preview{item.window, item.serial, item.path, item.page};
        preview.viewport = {side, side};
        if (auto raster = renderPdfView(preview, other)) return raster;
    }
    auto image = renderPdf(item.path, item.page, changes ? maxSide : side, other);
    if (!changes || !image) return image;
    float w = 1, h = 1;
    if (!transformPage(image, changes->transforms, w, h)) return {};
    auto size = bounded(image->GetWidth(), image->GetHeight(), side);
    auto result = std::make_unique<Gdiplus::Bitmap>(size.w, size.h, PixelFormat32bppPARGB);
    Gdiplus::Graphics g(result.get());
    g.ScaleTransform(float(size.w) / image->GetWidth(), float(size.h) / image->GetHeight());
    g.DrawImage(image.get(), 0, 0, int(image->GetWidth()), int(image->GetHeight()));
    drawStrokes(g, changes->strokes);
    return result;
}
static Bitmap visibleRegion(const Request& item) try {
    auto& task = *item.task;
    auto kind = classify(item.path);
    if (kind == Kind::image || kind == Kind::svg) return std::move(load(item)->bitmap);
    auto image = renderPdfRegion(item.path, item.page, task.source, task.w, task.h);
    if (!image) {
        PdfSource pdf;
        pdf.open(item.path);
        image = pdf.tile(item.page, task.source, task.w, task.h);
    }
    if (image && task.turns && image->RotateFlip(Gdiplus::RotateFlipType(task.turns)) != Gdiplus::Ok) return {};
    return image;
} catch (...) {
    return {};
}

bool Loader::start(Request first) {
    initial = std::move(first);
    if (wake) thread = CreateThread(nullptr, 0, work, this, 0, nullptr);
    return thread != nullptr;
}
DWORD WINAPI Loader::work(void* context) {
    auto self = static_cast<Loader*>(context);
    auto hr = RoInitialize(RO_INIT_MULTITHREADED);
    // Start decoding before the HWND exists. Only the ordinary queued
    // request can deliver the result, after the UI supplies its handles.
    auto initial = std::move(self->initial);
    auto decoded = initial.path.empty() ? nullptr : load(initial);
    OfficePreview office;
    Path lastExtension, lastLabel;
    for (;;) {
        AcquireSRWLockExclusive(&self->lock);
        if (self->stop) {
            ReleaseSRWLockExclusive(&self->lock);
            break;
        }
        if (self->resizeOffice && self->queue.empty()) {
            self->resizeOffice = false;
            ReleaseSRWLockExclusive(&self->lock);
            office.resize();
            continue;
        }
        if (self->queue.empty()) {
            ReleaseSRWLockExclusive(&self->lock);
            WaitForSingleObject(self->wake, INFINITE);
            continue;
        }
        Request item = std::move(self->queue.front());
        self->queue.pop_front();
        ReleaseSRWLockExclusive(&self->lock);
        if (decoded && (item.serial != initial.serial || item.path != initial.path || item.page || item.thumb ||
                        item.task || item.pdfWidth != initial.pdfWidth ||
                        item.viewport.w != initial.viewport.w || item.viewport.h != initial.viewport.h))
            decoded.reset();
        if (item.task) {
            if (item.task.use_count() == 1) continue;
            auto& job = *item.task;
            if (job.type == Task::pdfText)
                readPdfText(item.path, item.page, job.layer);
            else if (job.type == Task::ocrText) {
                if (!job.gray && job.source.r > job.source.l) {
                    if (auto image = visibleRegion(item)) captureText(*image, job);
                }
                recognizeText(job);
            } else if (job.type == Task::videoFrame || job.type == Task::wave) {
                timelineSample(item.path, job);
            } else if (job.type == Task::searchPage) {
                if (!readPdfText(item.path, item.page, job.layer)) {
                    try {
                        Content page;
                        auto raster = renderPdf(item.path, item.page, 1600, page);
                        if (raster && captureText(*raster, job)) {
                            raster.reset();
                            recognizeText(job);
                        }
                    } catch (...) {
                    }
                }
            } else if (job.type == Task::miniature || job.type == Task::neighbor) {
                try {
                    job.image = previewPage(item, job.type == Task::miniature ? 192u : 1440u);
                } catch (...) {
                }
            } else
                job.image = visibleRegion(item);
            AcquireSRWLockExclusive(&self->lock);
            if (!self->stop && self->active == item.serial) {
                self->complete.push_back({item.serial, -3, nullptr, std::move(item.task)});
                PostMessageW(item.window, loadedMessage, 0, 0);
            }
            ReleaseSRWLockExclusive(&self->lock);
            continue;
        }
        office.clear();
        // Keep the WinRT document and render surfaces local to one page.
        // Retaining either across navigation also retains the renderer's native caches.
        auto data = decoded ? std::move(decoded) : load(item);
        if (!initial.path.empty()) Path().swap(initial.path);
        bool tryOffice = item.officeHost && data->kind == Kind::office;
        bool labelRequested = !item.thumb && item.officeHost && localPath(item.path) && canOpen(item.path);
        auto ext = labelRequested ? L"." + extension(item.path) : Path{};
        bool lookup = labelRequested && ext != lastExtension;
        if (labelRequested && !lookup) data->openLabel = lastLabel;
        AcquireSRWLockExclusive(&self->lock);
        if (!self->stop && self->active == item.serial) {
            self->complete.push_back({item.serial, item.cell, std::move(data)});
            PostMessageW(item.window, loadedMessage, 0, 0);
        }
        bool current = !self->stop && self->active == item.serial;
        ReleaseSRWLockExclusive(&self->lock);
        // The registered application name can require shell activation. Let the
        // preview paint first and deliver the optional label separately.
        if (current && lookup) {
            wchar_t name[128]{};
            DWORD length = ARRAYSIZE(name);
            lastExtension = ext;
            lastLabel.clear();
            if (AssocQueryStringW(ASSOCF_NONE, ASSOCSTR_FRIENDLYAPPNAME, ext.c_str(), L"open", name, &length) ==
                    S_OK &&
                name[0])
                lastLabel = Path(tr(L"Open with ", L"Abrir con ")) + name;
            if (!lastLabel.empty()) {
                auto label = std::make_unique<Content>();
                label->openLabel = lastLabel;
                AcquireSRWLockExclusive(&self->lock);
                current = !self->stop && self->active == item.serial;
                if (current) {
                    self->complete.push_back({item.serial, -2, std::move(label)});
                    PostMessageW(item.window, loadedMessage, 0, 0);
                }
                ReleaseSRWLockExclusive(&self->lock);
            }
        }
        if (current && tryOffice && office.show(item.officeHost, item.path))
            PostMessageW(item.window, officeReady, item.serial, 0);
    }
    office.clear();
    if (SUCCEEDED(hr)) RoUninitialize();
    return 0;
}
void Loader::resize() {
    AcquireSRWLockExclusive(&lock);
    resizeOffice = true;
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
}
void Loader::reset(unsigned serial) {
    AcquireSRWLockExclusive(&lock);
    active = serial;
    queue.clear();
    complete.clear();
    ReleaseSRWLockExclusive(&lock);
}
void Loader::submit(Request request) {
    AcquireSRWLockExclusive(&lock);
    if (request.task) {
        auto type = request.task->type;
        queue.erase(std::remove_if(queue.begin(), queue.end(),
                                   [&](const Request& old) { return old.task && old.task->type == type; }),
                    queue.end());
    }
    queue.push_back(std::move(request));
    ReleaseSRWLockExclusive(&lock);
    SetEvent(wake);
}
bool Loader::take(Result& result) {
    AcquireSRWLockExclusive(&lock);
    bool ok = !complete.empty();
    if (ok) {
        result = std::move(complete.front());
        complete.pop_front();
    }
    ReleaseSRWLockExclusive(&lock);
    return ok;
}
Loader::~Loader() {
    if (thread) {
        AcquireSRWLockExclusive(&lock);
        stop = true;
        ReleaseSRWLockExclusive(&lock);
        SetEvent(wake);
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    if (wake) CloseHandle(wake);
}
} // namespace lp
