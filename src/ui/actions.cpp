#include "view.h"
#include <roapi.h>
#include <commdlg.h>

namespace lp {
double ViewWindow::duration() const {
    double d = player.engine ? player.engine->GetDuration() : 0.;
    return std::isfinite(d) && d > 0 ? d : 0.;
}
double ViewWindow::time() const {
    double t = player.engine ? player.engine->GetCurrentTime() : 0.;
    return std::isfinite(t) ? std::clamp(t, 0., duration()) : 0.;
}
void ViewWindow::seek(double t) {
    if (player.engine) player.engine->SetCurrentTime(std::clamp(t, 0., duration()));
}

void ViewWindow::rememberPage() {
    if (kind() != Kind::pdf) return;
    if (editedPages.count(page) || !strokes.empty() || !transforms.empty()) mini[page % 12] = {};
    if (strokes.empty() && transforms.empty())
        editedPages.erase(page);
    else
        editedPages[page] = {transforms, strokes, int(content->width), int(content->height)};
}

void ViewWindow::refresh(bool reset) {
    if (closingView) return;
    auto now = GetTickCount64();
    pendingFade = owner && reset && picture() && !transition && now - lastChange >= 180;
    lastChange = now;
    finishTransition();
    endText(false);
    findJob.reset();
    found = -1;
    if (reset) closeFind();
    endScrub(false);
    endHover(true);
    pageReset(reset);
    markRelease();
    changes.clear();
    editingMarks = false;
    selectedMark = -1;
    bool keep = (!reset && reading && kind() == Kind::pdf) || (!reset && !content && autoRead);
    stopReading();
    autoRead = keep;
    resetTile();
    if (reset) pageCount = 0;
    // Keep the last painted pixels for short transitions, without retaining a
    // second decoded image. The regular loading state takes over on slow files.
    bool waiting = holdFrame;
    holdFrame = !grid && (waiting || picture());
    if (holdFrame && !waiting)
        SetTimer(window, Waiting, 130, nullptr);
    else if (!holdFrame)
        KillTimer(window, Waiting);
    if (reset) editedPages.clear();
    transforms.clear();
    loader.reset(++serial);
    KillTimer(window, Animation);
    KillTimer(window, Playback);
    player.close();
    imageEdited = error = drawing = trimming = hasVideo = pausedGif = live = false;
    if (drag || tracking) ReleaseCapture();
    pickingSubject = false;
    tracking = 0;
    drag = false;
    if (reset) {
        ShowWindow(video, SW_HIDE);
        if (edit) {
            ShowWindow(edit, SW_HIDE);
            SetWindowTextW(edit, L"");
        }
        ShowWindow(officeHost, SW_HIDE);
        hasOffice = false;
    }
    if (!findEdit && GetForegroundWindow() == window) SetFocus(window);
    content.reset();
    syncHdr();
    for (auto& item : thumbs)
        item.reset();
    strokes.clear();
    note.clear();
    range = {};
    zoom = 1.;
    panX = panY = 0;
    frame = 0;
    if (reset) {
        page = 0;
        selectSize();
        SetWindowTextW(window, (Path(basename(path())) + L"  —  Light Preview").c_str());
    }
    if (grid) {
        pageBase = selection.index / gridSize * gridSize;
        for (int i = 0; i < gridSize && pageBase + i < count(); ++i)
            loader.submit({window, serial, selection.files[pageBase + i], 0, true, true, i});
    } else {
        loader.submit(fileRequest());
    }
    // Preserve toolbar geometry and the current page until its replacement is ready.
    if (reset || !holdFrame) controls();
}
Request ViewWindow::fileRequest(HMONITOR display) const {
    Request job{window, serial, path(), page, false, false, -1, selection.temporary ? nullptr : officeHost};
    auto ext = extension(path());
    if (ext == L"pdf" || ext == L"svg") {
        job.pdfWidth = ext == L"pdf" && preferred.fitWidth != 0;
        if (full || (!startFull && preferred.width && !preferred.maximized)) {
            if (!window) return {};
            job.viewport = {unsigned(std::max(1, width() - (strip ? px(122) : 0))),
                            unsigned(std::max(1, height()))};
        } else {
            MONITORINFO screen{sizeof(screen)};
            if (GetMonitorInfoW(display ? display : MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                                &screen)) {
                if (startFull) {
                    auto& area = screen.rcMonitor;
                    job.viewport = {unsigned(area.right - area.left),
                                    unsigned(std::max(1L, area.bottom - area.top - px(46) - px(44)))};
                    return job;
                }
                auto& r = screen.rcWork;
                WindowExtent work{int(r.right - r.left), int(r.bottom - r.top)};
                RECT border{};
                AdjustWindowRectExForDpi(&border, WS_OVERLAPPEDWINDOW, FALSE, 0, dpi);
                WindowExtent chrome{int(border.right - border.left),
                                    int(border.bottom - border.top) + px(46) + px(44)};
                job.viewport = preferred.maximized ? Extent{unsigned(std::max(1, work.w)),
                                                            unsigned(std::max(1, work.h - chrome.h))}
                                                   : pdfRoom(work, chrome);
                if (ext == L"svg" && !preferred.maximized) {
                    auto outer = previewSize(work, chrome, int(dpi), Kind::svg, {}, preferred);
                    job.viewport = {unsigned(std::max(1, outer.w - chrome.w)),
                                    unsigned(std::max(1, outer.h - chrome.h))};
                }
                if (strip && ext == L"pdf") job.viewport.w -= std::min(job.viewport.w - 1, unsigned(px(122)));
            }
        }
    } else if (classify(path()) == Kind::image) {
        MONITORINFO screen{sizeof(screen)};
        if (!window && preferred.width && !preferred.maximized) return {};
        if (full || (preferred.width && !preferred.maximized))
            job.viewport = {unsigned(std::max(width(), 1)), unsigned(std::max(height(), 1))};
        else if (GetMonitorInfoW(display ? display : MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST),
                                 &screen)) {
            auto& area = screen.rcWork;
            job.viewport = {unsigned(std::lround((area.right - area.left) * .84)),
                            unsigned(std::lround((area.bottom - area.top) * .80))};
        }
    }
    return job;
}
void ViewWindow::loaded() {
    Result item{};
    while (loader.take(item)) {
        if (item.serial != serial) continue;
        if (item.task) {
            if (item.task == timelineJob)
                timelineReady();
            else if (item.task == findJob)
                foundPage();
            else if (item.task == miniJob) {
                auto& slot = mini[miniJob->page % 12];
                slot.page = int(miniJob->page);
                slot.image = std::move(miniJob->image);
                miniJob.reset();
                queueMini();
                RECT area = {pageWidth(), body.top, body.right, body.bottom};
                InvalidateRect(window, &area, FALSE);
            } else if (item.task == neighborJob) {
                following = std::move(neighborJob->image);
                InvalidateRect(window, &body, FALSE);
            } else if (item.task == textLayer)
                textReady();
            else if (item.task == tile && tile->image) {
                tileReady = true;
                InvalidateRect(window, &body, FALSE);
            }
            continue;
        }
        if (item.cell == -2) {
            if (content) {
                content->openLabel = std::move(item.data->openLabel);
                if (width() >= px(840))
                    controls(true);
                else if (auto open = GetDlgItem(window, Open))
                    SetWindowTextW(open, content->openLabel.c_str());
            }
            continue;
        }
        if (item.cell >= 0) {
            thumbs[item.cell] = std::move(item.data);
            auto rect = cellRect(item.cell);
            InvalidateRect(window, &rect, FALSE);
            continue;
        }
        holdFrame = false;
        KillTimer(window, Waiting);
        content = std::move(item.data);
        pageCount = content->pages;
        if (kind() == Kind::pdf && picture()) {
            pdfInk = {content->width, content->height};
            auto previous = editedPages.find(page);
            if (previous != editedPages.end()) {
                float w = 1, h = 1;
                if (transformPage(content->bitmap, previous->second.transforms, w, h, &pdfInk)) {
                    transforms = previous->second.transforms;
                    strokes = previous->second.strokes;
                } else
                    note = tr(L"Failed to restore page edits", L"No se pudieron restaurar los cambios");
            }
        }
        if (!preferred.width && !preferred.maximized && !(preferred.fitWidth && flowJump)) applySize();
        if (preferred.fitWidth) {
            alignPage();
            if (flowJump && picture()) {
                int h = imageRect.bottom - imageRect.top;
                positionPage(flowPosition < 0 ? h + px(10) + flowPosition : flowPosition);
            }
        }
        flowJump = false;
        if (strip && kind() == Kind::pdf) stripScroll(0);
        if (kind() == Kind::media) {
            if (!player.open(video, window, serial, path()))
                playEvent(MF_MEDIA_ENGINE_EVENT_ERROR);
            else {
                // Keep the video surface in place while the decoder starts. Otherwise
                // the audio placeholder flashes before Media Foundation reports video.
                if (videoExtension(extension(path()))) ShowWindow(video, SW_SHOWNA);
            }
        } else if (content->autoplay && picture() && GetForegroundWindow() == window) {
            command(Motion);
        } else if (animated())
            SetTimer(window, Animation, content->delays.front(), nullptr);
        else if (!content->text.empty() || kind() == Kind::text) {
            if (!edit) createTextView();
            SetWindowTextW(edit, content->text.c_str());
            Path().swap(content->text);
            SendMessageW(edit, EM_SETSEL, 0, 0);
            SendMessageW(edit, EM_SCROLLCARET, 0, 0);
            ShowWindow(edit, SW_SHOWNA);
        }
        if (autoRead && picture() && kind() == Kind::pdf) startReading();
        autoRead = false;
        controls();
    }
}
void ViewWindow::playEvent(LPARAM event) {
    if (!content || !media()) return;
    if (event == MF_MEDIA_ENGINE_EVENT_ERROR) {
        endScrub(false);
        endHover(true);
        KillTimer(window, Playback);
        player.close();
        ShowWindow(video, SW_HIDE);
        live = false;
        error = true;
        content->note = tr(L"Cannot play this file. Check Windows codecs.",
                           L"No se pudo reproducir. Revisa los códecs de Windows.");
    } else if (player.engine) {
        if (event == MF_MEDIA_ENGINE_EVENT_ENDED && live) {
            command(Motion);
            return;
        }
        hasVideo = player.engine->HasVideo() != FALSE;
        if (hasVideo) {
            ShowWindow(video, SW_SHOWNA);
            if (event == MF_MEDIA_ENGINE_EVENT_FORMATCHANGE) player.last = {};
            player.resize(video, full || preferred.width || IsZoomed(window));
        } else if (event == MF_MEDIA_ENGINE_EVENT_LOADEDMETADATA || event == MF_MEDIA_ENGINE_EVENT_PLAYING) {
            // A video container can carry only audio.
            ShowWindow(video, SW_HIDE);
        }
        if (!trimming) range = {0, duration()};
        if (!player.engine->IsPaused() && !player.engine->IsEnded())
            SetTimer(window, Playback, 125, nullptr);
        else
            KillTimer(window, Playback);
    }
    controls();
}
void ViewWindow::stopSlide() {
    slides = false;
    KillTimer(window, Slideshow);
}
void ViewWindow::change(int step) {
    if (saving) return;
    auto previous = selection.index;
    if (!selection.adjacent(step)) return;
    if (grid && previous / gridSize == selection.index / gridSize)
        InvalidateRect(window, nullptr, FALSE);
    else
        refresh();
}
void ViewWindow::filePage(int step) {
    if (!grid && !content && pageCount <= 1) return;
    if (grid) {
        selection.index = std::clamp(selection.index + step * gridSize, 0, count() - 1);
        refresh();
    } else if (pageCount > 1) {
        auto dest = unsigned(std::clamp(int(page) + step, 0, int(pageCount) - 1));
        if (dest != page) {
            rememberPage();
            page = dest;
            refresh(false);
        }
    } else if (media())
        seek(time() + step * 5);
    else if (IsWindowVisible(edit))
        SendMessageW(edit, WM_VSCROLL, step < 0 ? SB_PAGEUP : SB_PAGEDOWN, 0);
    else
        change(step);
}
bool ViewWindow::originalPixels() {
    if (!picture() || !content->previewOnly) return true;
    auto cursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    auto fullPhoto = load({nullptr, serial, path(), page, true});
    SetCursor(cursor);
    if (!fullPhoto->bitmap || fullPhoto->width != content->width || fullPhoto->height != content->height ||
        fullPhoto->kind != kind()) {
        note = tr(L"Could not reload the original photo", L"No se pudo volver a cargar la foto original");
        InvalidateRect(window, nullptr, FALSE);
        return false;
    }
    resetTile();
    content->bitmap = std::move(fullPhoto->bitmap);
    content->linear = std::move(fullPhoto->linear);
    content->previewOnly = false;
    return true;
}
void ViewWindow::zoomAt(double step, POINT point) {
    if (picture() && !sourceDetail() && zoom * step * fitScale() > 1. && !originalPixels()) return;
    if (picture()) {
        if (preferred.fitWidth) {
            auto previous = fitScale();
            setWidthMode(false);
            zoom = previous / fitScale();
        }
        double next = std::clamp(zoom * step, .05, zoomLimit());
        panX = int((panX + width() / 2 - point.x) * next / zoom + point.x - width() / 2);
        panY =
            int((panY + body.top + height() / 2 - point.y) * next / zoom + point.y - body.top - height() / 2);
        zoom = next;
    } else if (IsWindowVisible(edit)) {
        textSize = std::clamp(textSize * step, 9., 56.);
        fonts();
    }
    controls();
}

Bitmap ViewWindow::flattened() {
    if (!picture() || !originalPixels()) return {};
    // Clipboard and PNG copies remain independent of the preview window size.
    auto source = content->directPdf ? load({nullptr, serial, path(), page, true}) : nullptr;
    if (source) {
        float w = 1, h = 1;
        if (!source->bitmap || source->kind != Kind::pdf || source->pages != pageCount ||
            !transformPage(source->bitmap, transforms, w, h))
            return {};
    }
    auto& pic = source ? source->bitmap : content->bitmap;
    auto copy = std::make_unique<Gdiplus::Bitmap>(pic->GetWidth(), pic->GetHeight(), PixelFormat32bppPARGB);
    if (copy->GetLastStatus() != Gdiplus::Ok) return {};
    Gdiplus::Graphics g(copy.get());
    g.DrawImage(pic.get(), 0, 0, int(pic->GetWidth()), int(pic->GetHeight()));
    drawStrokes(g, strokes);
    return copy;
}
Bitmap ViewWindow::subjectAt(const POINT* point) {
    if (kind() != Kind::image || !picture() || animated()) return {};
    auto image = flattened();
    if (!image) return {};
    unsigned w = image->GetWidth(), h = image->GetHeight(), x = w / 2, y = h / 2;
    if (point) {
        if (!PtInRect(&imageRect, *point) || !PtInRect(&body, *point)) return {};
        x = unsigned((point->x - imageRect.left) * uint64_t(w) / (imageRect.right - imageRect.left));
        y = unsigned((point->y - imageRect.top) * uint64_t(h) / (imageRect.bottom - imageRect.top));
    }
    auto cursor = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    bool ok = predictSubject(*image, x, y, point != nullptr) || selectSubject(*image, x, y);
    SetCursor(cursor);
    if (!ok) return {};
    return image;
}
void ViewWindow::copy(bool subject, const POINT* point) {
    auto image = subject ? subjectAt(point) : flattened();
    bool ok = image && copyBitmap(*image, window);
    note = ok ? tr(L"Copied to clipboard", L"Copiado al portapapeles")
              : tr(L"Could not copy", L"No se pudo copiar");
    InvalidateRect(window, nullptr, FALSE);
}

struct ExportJob {
    HWND window;
    Path from, to;
    Range crop;
    bool video;
    Bitmap image;
    PageEdits pages;
    unsigned count{};
    std::atomic_bool* cancel{};
    bool flatten{};
    unsigned audioIndex{};
    bool multipleAudio{};
};
static DWORD WINAPI writeCopy(void* param) {
    std::unique_ptr<ExportJob> job(static_cast<ExportJob*>(param));
    auto hr = RoInitialize(RO_INIT_MULTITHREADED);
    if (job->cancel) {
        bool done = !job->flatten
                        ? revisePdf(job->from, job->to, job->pages, job->count, *job->cancel)
                        : writePdf(job->from, job->to, job->pages, job->count, *job->cancel, job->window);
        PostMessageW(job->window, exportMessage, done, job->cancel && !job->flatten);
    } else if (job->image) {
        bool done = savePng(*job->image, job->to);
        job->image.reset();
        PostMessageW(job->window, exportMessage, done, job->cancel && !job->flatten);
    } else
        trim(job->window, job->from, job->to, job->crop, job->video, job->audioIndex, job->multipleAudio);
    if (SUCCEEDED(hr)) RoUninitialize();
    return 0;
}
void ViewWindow::save(bool asPng, bool flatten) {
    if (saving || (!picture() && !trimming)) return;
    stopSlide();
    if (player.engine) player.engine->Pause();
    bool pdf = kind() == Kind::pdf && !asPng;
    bool wav = trimming && !hasVideo && extension(path()) == L"wav";
    const wchar_t* ext = pdf ? L".pdf" : picture() ? L".png" : hasVideo ? L".mp4" : wav ? L".wav" : L".m4a";
    auto stem = Path(basename(path()));
    stem = stem.substr(0, stem.rfind('.')) + L" - Light Preview";
    wchar_t target[32768]{};
    wcscpy_s(target, (stem + ext).c_str());
    Path dir = path().substr(0, path().find_last_of(L'\\') + 1);
    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = window;
    dialog.lpstrFile = target;
    dialog.lpstrInitialDir = selection.temporary ? nullptr : dir.c_str();
    dialog.nMaxFile = ARRAYSIZE(target);
    dialog.lpstrDefExt = ext + 1;
    dialog.lpstrTitle = pdf && !flatten ? tr(L"Save annotated copy (crop is not redaction)",
                                             L"Guardar copia anotada (recortar no borra datos)")
                        : pdf           ? tr(L"Save PDF as images (text will not be selectable)",
                                             L"Guardar PDF en imágenes (sin texto seleccionable)")
                                        : tr(L"Save a new copy", L"Guardar una copia nueva");
    dialog.lpstrFilter =
        pdf && !flatten ? tr(L"PDF with original text\0*.pdf\0", L"PDF con texto original\0*.pdf\0")
        : pdf       ? tr(L"Flattened PDF (all pages)\0*.pdf\0", L"PDF en imágenes (todas las páginas)\0*.pdf\0")
        : picture() ? L"PNG\0*.png\0"
        : wav ? tr(L"Lossless WAV\0*.wav\0M4A (AAC)\0*.m4a\0", L"WAV sin pérdida\0*.wav\0M4A (AAC)\0*.m4a\0")
        : hasVideo ? L"MP4\0*.mp4\0"
                   : L"M4A\0*.m4a\0";
    dialog.Flags =
        OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | OFN_DONTADDTORECENT | OFN_NOREADONLYRETURN | OFN_EXPLORER;
    if (!GetSaveFileNameW(&dialog)) return;
    if (wav && dialog.nFilterIndex == 2) ext = L".m4a";
    if (!local(target) || extension(target) != ext + 1 ||
        GetFileAttributesW(target) != INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(window,
                    tr(L"Choose a new local name with the suggested extension.",
                       L"Elige un nombre local nuevo con la extensión sugerida."),
                    L"Light Preview", MB_ICONWARNING);
        return;
    }
    auto job = std::make_unique<ExportJob>(
        ExportJob{window, live ? content->companion : path(), target, range, hasVideo, {}, {}});
    if (pdf) {
        rememberPage();
        job->pages = editedPages;
        job->count = content->pages;
        job->flatten = flatten;
        cancelPdf = false;
        job->cancel = &cancelPdf;
    } else if (picture()) {
        job->image = flattened();
        if (!job->image) return;
    } else {
        job->audioIndex = player.audioIndex(&job->multipleAudio);
    }
    auto raw = job.release();
    HANDLE thread = CreateThread(nullptr, 0, writeCopy, raw, 0, nullptr);
    if (thread) {
        saving = true;
        savingPdf = pdf;
        CloseHandle(thread);
        note = tr(L"Saving copy…", L"Guardando copia…");
    } else {
        delete raw;
        note = tr(L"Could not save the copy", L"No se pudo guardar la copia");
    }
    controls();
}

void ViewWindow::menu(const POINT* screen) {
    if (saving || drag || tracking) return;
    if (slides) {
        stopSlide();
        controls();
    }
    POINT client{};
    if (screen) {
        client = *screen;
        ScreenToClient(window, &client);
    }
    bool targeted = screen && PtInRect(&imageRect, client) && PtInRect(&body, client);
    auto before = serial;
    HMENU list = CreatePopupMenu();
    auto add = [&](Command cmd, const wchar_t* name, bool check = false) {
        AppendMenuW(list, MF_STRING | (check ? MF_CHECKED : 0), cmd, name);
    };
    add(Pick, tr(L"Choose files…\tCtrl+O", L"Elegir archivos…\tCtrl+O"));
    add(AutomaticSize, tr(L"Restore automatic window size", L"Restablecer tamaño automático"));
    constexpr UINT trackBase = 3000;
    if (content && !grid) {
        if (media() && player.engine && !live && !saving) {
            auto tracks = player.tracks();
            if (tracks.size() > 1) {
                auto submenu = CreatePopupMenu();
                for (auto& t : tracks)
                    AppendMenuW(submenu, MF_STRING | (t.active ? MF_CHECKED : 0), trackBase + t.stream,
                                t.name.c_str());
                AppendMenuW(list, MF_POPUP, UINT_PTR(submenu), tr(L"Audio track", L"Pista de audio"));
            }
        }
        if ((picture() && !animated()) || IsWindowVisible(edit) || hasOffice)
            add(FindInFile, tr(L"Find…\tCtrl+F", L"Buscar…\tCtrl+F"));
        if (!selection.temporary && local(path()) && canOpen(path()))
            add(Open, tr(L"Open in default app", L"Abrir con aplicación predeterminada"));
        if (!selection.temporary && kind() != Kind::folder && local(path()))
            add(Share, tr(L"Share…", L"Compartir…"));
        if (picture()) {
            AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
            if (kind() == Kind::pdf) {
                add(FitWidth, tr(L"Continuous width view\tW", L"Ancho y desplazamiento continuo\tW"),
                    preferred.fitWidth);
                add(PageStrip, tr(L"Page thumbnails\tB", L"Miniaturas de páginas\tB"), strip);
            }
            add(Actual, kind() == Kind::pdf ? tr(L"Actual size\t1", L"Tamaño real\t1")
                                            : tr(L"Actual pixels\t1", L"Píxeles reales\t1"));
            if (!animated()) add(Rotate, tr(L"Rotate left\tR", L"Girar a la izquierda\tR"));
            if (!animated())
                add(ReadText,
                    kind() == Kind::pdf ? tr(L"Select text and links\tT", L"Seleccionar texto y enlaces\tT")
                                        : tr(L"Recognize text\tT", L"Reconocer texto\tT"),
                    reading);
            add(Copy, reading ? tr(L"Copy text\tCtrl+C", L"Copiar texto\tCtrl+C")
                              : tr(L"Copy image\tCtrl+C", L"Copiar imagen\tCtrl+C"));
            if (kind() == Kind::image && !animated()) {
                add(Subject, tr(L"Select subject…\tS", L"Seleccionar sujeto…\tS"), pickingSubject);
                add(Cutout, targeted ? tr(L"Copy subject", L"Copiar sujeto")
                                     : tr(L"Copy central subject", L"Copiar sujeto central"));
            }
            if (!animated()) {
                add(SelectMark, tr(L"Edit marks\tA", L"Editar marcas\tA"), editingMarks);
                HMENU root = list;
                list = CreatePopupMenu();
                if (selected()) {
                    if (strokes[selectedMark].caption)
                        add(EditLabel, tr(L"Edit text\tEnter", L"Editar texto\tEnter"));
                    add(Style, tr(L"Change style…\tC", L"Cambiar estilo…\tC"));
                    if (!strokes[selectedMark].caption) {
                        add(Thicker, tr(L"Thicker\t]", L"Más grueso\t]"));
                        add(Thinner, tr(L"Thinner\t[", L"Más fino\t["));
                    }
                    add(DuplicateMark, tr(L"Duplicate\tCtrl+D", L"Duplicar\tCtrl+D"));
                    add(DeleteMark, tr(L"Delete\tDel", L"Eliminar\tSupr"));
                    AppendMenuW(list, MF_SEPARATOR, 0, nullptr);
                }
                add(Draw, tr(L"Draw\tD", L"Dibujar\tD"), drawing && tool == Tool::pen);
                add(TextTool, tr(L"Text box\tX", L"Cuadro de texto\tX"), drawing && tool == Tool::text);
                add(SignatureTool, tr(L"Freehand signature\tJ", L"Firma a mano alzada\tJ"),
                    drawing && tool == Tool::signature);
                add(SaveSign, tr(L"Save signature for reuse", L"Guardar firma para reutilizar"));
                if (hasSignature()) {
                    add(InsertSign, tr(L"Insert saved signature", L"Insertar firma guardada"));
                    add(ForgetSign, tr(L"Delete saved signature…", L"Eliminar firma guardada…"));
                }
                add(EllipseTool, tr(L"Ellipse\tE", L"Elipse\tE"), drawing && tool == Tool::ellipse);
                add(ArrowTool, tr(L"Arrow", L"Flecha"), drawing && tool == Tool::arrow);
                add(RectangleTool, tr(L"Rectangle", L"Rectángulo"), drawing && tool == Tool::rectangle);
                add(Crop, tr(L"Crop image", L"Recortar imagen"), drawing && tool == Tool::crop);
                add(Red, tr(L"Red pen", L"Lápiz rojo"), drawing && ink == 0xffed404e);
                add(Blue, tr(L"Blue pen", L"Lápiz azul"), drawing && ink == 0xff286ced);
                add(Yellow, tr(L"Highlighter", L"Resaltador"), drawing && ink == 0x88ffce24);
                add(White, tr(L"White pen", L"Lápiz blanco"), drawing && ink == 0xffffffff);
                AppendMenuW(root, MF_POPUP, UINT_PTR(list), tr(L"Markup and signatures", L"Marcas y firmas"));
                list = root;
            }
            if (kind() == Kind::pdf) {
                add(Export, tr(L"Save with original text…\tCtrl+S", L"Guardar con texto original…\tCtrl+S"));
                add(FlatPdf, tr(L"Save flattened PDF…", L"Guardar PDF en imágenes…"));
                add(AsPng, tr(L"Save current page as PNG…", L"Guardar página actual en PNG…"));
            } else
                add(Export, tr(L"Save PNG copy…\tCtrl+S", L"Guardar copia PNG…\tCtrl+S"));
        }
        if (trimming || picture()) add(Revert, tr(L"Revert", L"Revertir"));
    }
    RECT anchor;
    GetWindowRect(GetDlgItem(window, Menu), &anchor);
    auto id = TrackPopupMenu(list, (screen ? TPM_LEFTALIGN : TPM_RIGHTALIGN) | TPM_RETURNCMD | TPM_RIGHTBUTTON,
                             screen ? screen->x : anchor.right, screen ? screen->y : anchor.bottom, 0, window,
                             nullptr);
    DestroyMenu(list);
    if (before != serial) return;
    if (id >= trackBase && id < trackBase + 128) {
        if (!player.selectTrack(id - trackBase))
            MessageBeep(MB_ICONWARNING);
        else
            endHover(true);
    } else if (id == Cutout && targeted)
        copy(true, &client);
    else if (id)
        command(Command(id));
}
void ViewWindow::command(Command cmd) {
    if (saving || drag || tracking) return;
    if (holdFrame && !content && cmd != BackPage && cmd != ForwardPage && cmd != Previous && cmd != Next &&
        cmd != Grid && cmd != Full && cmd != Pick)
        return;
    if ((cmd == InsertSign || cmd == Rotate || cmd == Draw || (cmd == Actual && !sourceDetail()) ||
         cmd == Subject || (cmd >= Red && cmd <= Crop) || (cmd >= TextTool && cmd <= EllipseTool)) &&
        !originalPixels())
        return;
    POINT center{width() / 2, body.top + height() / 2};
    if (pickingSubject && cmd != Subject) {
        pickingSubject = false;
        note.clear();
    }
    if (editingMarks && (cmd == ReadText || cmd == Draw || cmd == Subject || cmd == Motion || cmd == Revert ||
                         (cmd >= Red && cmd <= Crop) || (cmd >= TextTool && cmd <= EllipseTool))) {
        editingMarks = false;
        selectedMark = -1;
        note.clear();
    }
    if (cmd == FindInFile) {
        showFind();
        return;
    }
    if (findEdit && (cmd == ReadText || cmd == Draw || cmd == Rotate || cmd == OfficeMode || cmd == Subject ||
                     cmd == Motion || cmd == Revert || (cmd >= Red && cmd <= Crop) ||
                     (cmd >= TextTool && cmd <= SelectMark) || cmd == InsertSign)) {
        closeFind();
        if (cmd == ReadText && !reading) return;
    }
    if (cmd == ReadText) {
        if (reading) {
            stopReading();
            note.clear();
            controls();
        } else
            startReading();
        return;
    }
    if (reading && cmd == Copy) {
        copySelection();
        return;
    }
    if (cmd == Rotate || cmd == Draw || cmd == Subject || cmd == Motion || cmd == Revert ||
        (cmd >= Red && cmd <= Crop) || (cmd >= TextTool && cmd <= EllipseTool) || cmd == SelectMark ||
        cmd == InsertSign) {
        if (reading) {
            stopReading();
            note.clear();
        }
        resetTile();
    }
    if (cmd >= SelectMark && cmd <= Thinner) {
        editMark(cmd);
        return;
    }
    switch (cmd) {
    case Subject:
        if (kind() == Kind::image && picture() && !animated()) {
            stopSlide();
            drawing = false;
            pickingSubject = !pickingSubject;
            note = pickingSubject ? tr(L"Click inside the subject  ·  Esc to cancel",
                                       L"Haz clic dentro del sujeto  ·  Esc cancela")
                                  : L"";
        }
        break;
    case OfficeMode:
        if (hasOffice && kind() == Kind::office) {
            preferText = IsWindowVisible(officeHost) != FALSE;
            ShowWindow(edit, preferText ? SW_SHOWNA : SW_HIDE);
            ShowWindow(officeHost, preferText ? SW_HIDE : SW_SHOWNA);
            if (GetForegroundWindow() == window) SetFocus(window);
            note = preferText ? L""
                              : tr(L"Office preview  ·  V for text", L"Vista de Office  ·  V para ver texto");
        }
        break;
    case Previous:
        change(-1);
        return;
    case Next:
        change(1);
        return;
    case Grid:
        if (count() > 1) {
            stopSlide();
            grid = !grid;
            refresh();
        }
        return;
    case Slides:
        if (count() < 2) return;
        if (slides)
            stopSlide();
        else {
            if (grid) {
                grid = false;
                refresh();
            }
            if (!full) setFull(true);
            slides = true;
            SetTimer(window, Slideshow, 3500, nullptr);
        }
        break;
    case Full:
        stopSlide();
        setFull(!full);
        return;
    case BackPage:
        filePage(-1);
        return;
    case ForwardPage:
        filePage(1);
        return;
    case Larger:
        zoomAt(1.25, center);
        return;
    case Smaller:
        zoomAt(.8, center);
        return;
    case AutomaticSize:
        automaticSize();
        break;
    case PageStrip: {
        if (!picture() || kind() != Kind::pdf) return;
        imageBounds();
        auto ratio = double(body.top - imageRect.top) / std::max(pageWidth(), 1);
        strip = !strip;
        if (preferred.fitWidth) positionPage(int(ratio * pageWidth()));
        if (strip)
            stripScroll(0);
        else {
            miniJob.reset();
            for (auto& m : mini)
                m = {};
        }
        break;
    }
    case FitWidth:
        if (kind() != Kind::pdf || !picture()) return;
        setWidthMode(!preferred.fitWidth);
        zoom = 1.;
        panX = panY = 0;
        if (!preferred.width) applySize();
        if (preferred.fitWidth) alignPage();
        break;
    case Fit:
        setWidthMode(false);
        if (pdfProfile && !preferred.width) applySize();
        zoom = 1.;
        panX = panY = 0;
        textSize = 15.;
        fonts();
        break;
    case Actual:
        if (picture()) {
            setWidthMode(false);
            double unit = kind() == Kind::pdf ? dpi / (96. * content->pdfScale) : 1.;
            zoom = std::clamp(unit / fitScale(), .05, zoomLimit());
            panX = panY = 0;
        }
        break;
    case Rotate:
        if (picture() && !animated()) {
            auto& pic = content->bitmap;
            auto size = canvas();
            float w = float(size.w), h = float(size.h);
            bool right = GetKeyState(VK_SHIFT) < 0;
            if (pic->RotateFlip(right ? Gdiplus::Rotate90FlipNone : Gdiplus::Rotate270FlipNone) ==
                Gdiplus::Ok) {
                content->linear.clear();
                resetTile();
                imageEdited = true;
                if (kind() == Kind::pdf) {
                    transforms.push_back({right ? 1 : -1});
                    std::swap(pdfInk.w, pdfInk.h);
                }
                changes.clear();
                for (auto& stroke : strokes) {
                    if (stroke.caption) {
                        stroke.caption = std::make_shared<CaptionStyle>(*stroke.caption);
                        stroke.caption->turns = (stroke.caption->turns + (right ? 1 : 3)) % 4;
                    }
                    for (auto& p : stroke.points)
                        p = right ? Gdiplus::PointF(h - p.Y, p.X) : Gdiplus::PointF(p.Y, w - p.X);
                }
                panX = panY = 0;
                if (preferred.fitWidth) alignPage();
            }
        }
        break;
    case Crop:
    case TextTool:
    case SignatureTool:
    case EllipseTool:
    case RectangleTool:
    case ArrowTool:
        if (picture() && !animated()) {
            stopSlide();
            pickingSubject = false;
            tool = cmd == Crop            ? Tool::crop
                   : cmd == RectangleTool ? Tool::rectangle
                   : cmd == TextTool      ? Tool::text
                   : cmd == SignatureTool ? Tool::signature
                   : cmd == EllipseTool   ? Tool::ellipse
                                          : Tool::arrow;
            drawing = true;
            note = cmd == TextTool
                       ? tr(L"Click to type  ·  Enter to apply  ·  Shift+Enter for a new line",
                            L"Haz clic para escribir  ·  Enter aplica  ·  Mayús+Enter agrega una línea")
                   : cmd == SignatureTool
                       ? tr(L"Drag to sign  ·  Ctrl+Z to undo", L"Arrastra para firmar  ·  Ctrl+Z deshace")
                   : cmd == Crop
                       ? tr(L"Drag to crop  ·  Revert restores the original",
                            L"Arrastra para recortar  ·  Revertir restaura el original")
                       : tr(L"Drag to draw  ·  Ctrl+Z to undo", L"Arrastra para dibujar  ·  Ctrl+Z deshace");
        }
        break;
    case Red:
    case Blue:
    case Yellow:
    case White:
        ink = cmd == Red ? 0xffed404e : cmd == Blue ? 0xff286ced : cmd == Yellow ? 0x88ffce24 : 0xffffffff;
        drawing = false;
        [[fallthrough]];
    case Draw:
        if (picture() && !animated()) {
            stopSlide();
            drawing = !drawing || tool != Tool::pen;
            tool = Tool::pen;
            note = drawing ? tr(L"Draw  ·  Ctrl+Z to undo  ·  Ctrl+S to save a copy",
                                L"Dibuja  ·  Ctrl+Z deshace  ·  Ctrl+S guarda una copia")
                           : L"";
        }
        break;
    case Undo:
        selectedMark = -1;
        if (!changes.empty()) {
            auto& change = changes.back();
            if (change.action == MarkChange::add)
                strokes.erase(strokes.begin() + change.index);
            else if (change.action == MarkChange::remove)
                strokes.insert(strokes.begin() + change.index, std::move(change.before));
            else
                strokes[change.index] = std::move(change.before);
            changes.pop_back();
        } else if (!strokes.empty())
            strokes.pop_back();
        break;
    case Export:
    case AsPng:
    case FlatPdf:
        save(cmd == AsPng, cmd == FlatPdf);
        return;
    case Revert:
        if (trimming) {
            trimming = false;
            range = {0, duration()};
            seek(0);
        } else {
            editedPages.erase(page);
            refresh(false);
        }
        break;
    case Play:
        if (animated()) {
            pausedGif = !pausedGif;
            if (pausedGif)
                KillTimer(window, Animation);
            else
                SetTimer(window, Animation, content->delays[frame], nullptr);
        } else if (player.engine) {
            if (player.engine->IsPaused() || player.engine->IsEnded()) {
                if (time() >= range.end - .03 || time() < range.start) seek(range.start);
                player.engine->Play();
            } else
                player.engine->Pause();
        }
        break;
    case Mute:
        if (player.engine) {
            if (SUCCEEDED(player.engine->SetMuted(!player.muted))) player.muted = !player.muted;
        }
        break;
    case Trim:
        if (player.engine && duration() > 0 && !live) {
            player.engine->Pause();
            stopSlide();
            trimming = !trimming;
            if (trimming && !hasVideo) timelineRequest();
            range = {0, duration()};
        }
        break;
    case Motion:
        endHover(true);
        if (!content || content->companion.empty()) return;
        content->autoplay = false;
        if (live) {
            player.close();
            KillTimer(window, Playback);
            ShowWindow(video, SW_HIDE);
            ++serial;
            live = trimming = hasVideo = false;
        } else {
            live = true;
            if (!player.open(video, window, ++serial, content->companion))
                playEvent(MF_MEDIA_ENGINE_EVENT_ERROR);
        }
        break;
    case Menu:
        menu();
        return;
    case Pick: {
        stopSlide();
        auto files = pickFiles(window);
        if (!files.empty()) {
            detachSource();
            owner = nullptr;
            selection = Selection{};
            selection.files = std::move(files);
            grid = false;
            refresh();
        }
        return;
    }
    case Open:
        if (!selection.temporary && content && !grid && canOpen(path()) && local(path())) {
            stopSlide();
            if (player.engine) player.engine->Pause();
            ShellExecuteW(window, L"open", path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    case Share:
        if (!selection.temporary && content && local(path())) {
            stopSlide();
            share(window, path());
        }
        return;
    case Copy:
    case Cutout:
        if (picture())
            copy(cmd == Cutout);
        else if (IsWindowVisible(edit))
            SendMessageW(edit, WM_COPY, 0, 0);
        return;
    default:
        return;
    }
    controls();
}
} // namespace lp
