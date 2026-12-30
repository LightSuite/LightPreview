#pragma once
#include "windows.h"

namespace lp {
// Outlives all viewers and workers that might still have a stream open.
struct Attachments {
    Path directory;
    Paths scratch;
    void read(IDataObject* source, Selection& selection);
    ~Attachments();
};
ComPtr<IDropTarget> attachmentTarget(HWND, Attachments&, Selection&);
void receiveDrop(Attachments&, Selection&);
} // namespace lp
