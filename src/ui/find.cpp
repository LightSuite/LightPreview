#include "view.h"
namespace lp {
namespace {
Path needle(HWND edit) {
    wchar_t value[257]{};
    int n = GetWindowTextW(edit, value, ARRAYSIZE(value));
    while (n && value[n - 1] == L' ')
        --n;
    int i = 0;
    while (i < n && value[i] == L' ')
        ++i;
    return Path(value + i, n - i);
}
} // namespace
void ViewWindow::layoutFind() {
    int row = px(48), w = px(38), x = width() - px(10) - 3 * w;
    MoveWindow(findEdit, px(10), row, x - px(16), px(28), TRUE);
    SendMessageW(findEdit, WM_SETFONT, WPARAM(normal), TRUE);
    for (int n = 0; n < 3; n++) {
        HWND btn = GetDlgItem(window, 503 + n);
        MoveWindow(btn, x + w * n, row, w - px(2), px(28), TRUE);
        SendMessageW(btn, WM_SETFONT, WPARAM(normal), TRUE);
    }
}
void ViewWindow::showFind() {
    if (grid || !content || saving) return;
    if (!findEdit) {
        if (!(picture() && !animated()) && !IsWindowVisible(edit) && !hasOffice) return;
        stopSlide();
        if (IsWindowVisible(officeHost)) {
            ShowWindow(officeHost, SW_HIDE);
            ShowWindow(edit, SW_SHOWNA);
        }
        wasReading = reading;
        if (picture() && !reading) command(ReadText);
        auto module = GetModuleHandleW(nullptr);
        findEdit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", L"", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 0,
                                   0, 0, window, HMENU(502), module, nullptr);
        if (!findEdit) return;
        SendMessageW(findEdit, EM_SETLIMITTEXT, 256, 0);
        SendMessageW(
            findEdit, EM_SETCUEBANNER, TRUE,
            LPARAM(tr(L"Find in file · Enter / Shift+Enter", L"Buscar en el archivo · Enter / Mayús+Enter")));
        for (int i = 0; i < 3; i++)
            CreateWindowW(L"BUTTON",
                          i == 0   ? tr(L"Previous match", L"Coincidencia anterior")
                          : i == 1 ? tr(L"Next match", L"Coincidencia siguiente")
                                   : tr(L"Close search", L"Cerrar búsqueda"),
                          WS_CHILD | WS_VISIBLE | BS_OWNERDRAW, 0, 0, 0, 0, window, HMENU(INT_PTR(503 + i)),
                          module, nullptr);
        found = -1;
        findStep = 1;
        layout();
    }
    SetFocus(findEdit);
    SendMessageW(findEdit, EM_SETSEL, 0, -1);
}
void ViewWindow::closeFind() {
    if (!findEdit) return;
    KillTimer(window, FindLater);
    findJob.reset();
    findArrival = false;
    findRemaining = 0;
    findEdit = nullptr;
    if (GetForegroundWindow() == window) SetFocus(window);
    for (int id = 502; id <= 505; ++id)
        DestroyWindow(GetDlgItem(window, id));
    if (!wasReading) {
        autoRead = false;
        if (reading) stopReading();
    }
    if (hasOffice && !preferText) {
        ShowWindow(edit, SW_HIDE);
        ShowWindow(officeHost, SW_SHOWNA);
    }
    note.clear();
    layout();
}
void ViewWindow::findMore(unsigned after) {
    if (!findRemaining || !findEdit) return;
    --findRemaining;
    auto n = unsigned(wrap(int(after), findStep, int(pageCount)));
    findJob = std::make_shared<Task>();
    findJob->type = Task::searchPage;
    findJob->page = n;
    Request job{window, serial, path(), n};
    job.task = findJob;
    loader.submit(std::move(job));
    note = format(tr(L"Searching page %u / %u…", L"Buscando en página %u / %u…"), n + 1, pageCount);
    RECT bar{0, body.bottom, width(), body.bottom + px(44)};
    InvalidateRect(window, &bar, FALSE);
}
void ViewWindow::foundPage() {
    auto task = std::move(findJob);
    if (!findEdit || !picture()) return;
    int a{}, b{};
    if (task->layer.find(needle(findEdit), -1, findStep < 0, a, b) >= 0) {
        findArrival = true;
        filePage(int(task->page) - int(page));
    } else if (findRemaining)
        findMore(task->page);
    else {
        if (found >= 0) {
            found = -1;
            runFind(0);
            return;
        }
        note = tr(L"No matches", L"Sin coincidencias");
        InvalidateRect(window, nullptr, FALSE);
    }
}
void ViewWindow::runFind(int step) {
    KillTimer(window, FindLater);
    if (!findEdit || !content) return;
    findJob.reset();
    auto query = needle(findEdit);
    if (query.empty()) {
        found = firstWord = lastWord = -1;
        note.clear();
        SendMessageW(edit, EM_SETSEL, 0, 0);
        InvalidateRect(window, nullptr, FALSE);
        return;
    }
    if (step) findStep = step;
    bool back = findStep < 0;
    int from = step && found >= 0 ? found + (back ? 0 : int(query.size())) : -1;
    int hit = -1;
    if (picture()) {
        if (!layerReady) return;
        // A second OCR pass or a crop can hide a match. Keep the original scan bound.
        if (!findArrival || step) findRemaining = pageCount ? pageCount - 1 : 0;
        findArrival = false;
        auto& layer = textLayer->layer;
        hit = layer.find(query, from, back, firstWord, lastWord);
        if (hit < 0 && kind() == Kind::pdf && findRemaining) {
            findMore(page);
            return;
        }
        if (hit < 0 && from >= 0) hit = layer.find(query, -1, back, firstWord, lastWord);
        if (hit >= 0) {
            imageBounds();
            auto b = layer.words[firstWord].box;
            int x = int(imageRect.left + b.l * (imageRect.right - imageRect.left));
            int y = int(imageRect.top + b.t * (imageRect.bottom - imageRect.top));
            if (x < 0 || x > pageWidth() - px(35)) panX += pageWidth() / 3 - x;
            if (y < body.top || y > body.bottom - px(36)) panY += body.top + height() / 3 - y;
            imageBounds();
        } else
            firstWord = lastWord = -1;
    } else if (IsWindowVisible(edit)) {
        int n = GetWindowTextLengthW(edit);
        Path data(size_t(n) + 1, 0);
        n = GetWindowTextW(edit, data.data(), n + 1);
        auto locate = [&](int start, int end) {
            if (end - start < int(query.size())) return -1;
            int index = FindStringOrdinal(back ? FIND_FROMEND : FIND_FROMSTART, data.data() + start,
                                          end - start, query.c_str(), int(query.size()), TRUE);
            return index < 0 ? -1 : index + start;
        };
        hit = locate(back ? 0 : std::max(0, from), back && from >= 0 ? std::min(n, from) : n);
        if (hit < 0 && from >= 0) hit = locate(0, n);
        SendMessageW(edit, EM_SETSEL, WPARAM(std::max(0, hit)), hit < 0 ? 0 : hit + int(query.size()));
        if (hit >= 0) SendMessageW(edit, EM_SCROLLCARET, 0, 0);
    }
    found = hit;
    note = hit < 0 ? tr(L"No matches", L"Sin coincidencias")
           : kind() == Kind::pdf
               ? format(tr(L"Match · Page %u / %u", L"Coincidencia · Página %u / %u"), page + 1, pageCount)
               : tr(L"Match · F3 for next", L"Coincidencia · F3 para la siguiente");
    InvalidateRect(window, nullptr, FALSE);
}
} // namespace lp
