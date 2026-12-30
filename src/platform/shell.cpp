#include "windows.h"
#include <exdisp.h>
#include <shlguid.h>
#include <UIAutomation.h>
#include <oleacc.h>

namespace lp {
static bool isClass(HWND window, const wchar_t* name) {
    wchar_t actual[80]{};
    return GetClassNameW(window, actual, ARRAYSIZE(actual)) && !lstrcmpiW(actual, name);
}

static bool desktop(HWND hwnd) {
    return isClass(hwnd, L"Progman") || isClass(hwnd, L"WorkerW");
}

// Home hosts files, section headers and filter buttons under one XAML HWND.
// Only the focused file presenter owns the shortcut. Don't inspect names or
// infer a path from the displayed text (extensions and folders can be hidden).
static bool homeFileFocused(ComPtr<IUnknown>* remember = nullptr) {
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> element;
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))) ||
        FAILED(automation->GetFocusedElement(&element)) || !element)
        return false;
    CONTROLTYPEID type{};
    BSTR name{};
    if (FAILED(element->get_CurrentControlType(&type)) || type != UIA_ListItemControlTypeId ||
        FAILED(element->get_CurrentClassName(&name)))
        return false;
    bool item = name && !wcscmp(name, L"FileExplorerExtensions.HomeItemPresenter");
    if (item && remember) *remember = element;
    SysFreeString(name);
    return item;
}

static bool homeSite(HWND focus) {
    if (!isClass(focus, L"InputSiteWindowClass")) return false;
    HWND island = GetParent(GetParent(focus));
    return isClass(island, L"FileExplorer_FolderViewIsland") && isClass(GetParent(island), L"SHELLDLL_DefView");
}

bool homeActive() {
    GUITHREADINFO gui{sizeof(gui)};
    return GetGUIThreadInfo(0, &gui) && homeSite(gui.hwndFocus);
}

static BOOL CALLBACK addressBar(HWND child, LPARAM context) {
    if (GetDlgCtrlID(child) != 1001 || !isClass(child, L"ToolbarWindow32") || !IsWindowVisible(child))
        return TRUE;
    wchar_t title[4096]{};
    int n = GetWindowTextW(child, title, ARRAYSIZE(title));
    if (n <= 0 || n >= int(ARRAYSIZE(title)) - 1) return TRUE;
    // The prefix of the breadcrumb bar is localized.
    for (int i = 1; i + 1 < n; ++i)
        if (title[i] == L':' && title[i + 1] == L'\\' && iswalpha(title[i - 1])) {
            *reinterpret_cast<Path*>(context) = title + i - 1;
            return FALSE;
        }
    return TRUE;
}
static bool fileDialog(HWND root) {
    return isClass(root, L"#32770") && GetDlgItem(root, IDOK) && GetDlgItem(root, IDCANCEL);
}
static Path dialogPath(HWND owner) {
    Path directory;
    EnumChildWindows(owner, addressBar, LPARAM(&directory));
    if (directory.empty() || !local(directory)) return {};
    ComPtr<IUIAutomation> automation;
    ComPtr<IUIAutomationElement> item;
    ComPtr<IUIAutomationSelectionItemPattern> pattern;
    CONTROLTYPEID type{};
    BOOL selected = FALSE;
    BSTR raw{};
    if (FAILED(CoCreateInstance(__uuidof(CUIAutomation), nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&automation))) ||
        FAILED(automation->GetFocusedElement(&item)) || !item || FAILED(item->get_CurrentControlType(&type)) ||
        type != UIA_ListItemControlTypeId ||
        FAILED(item->GetCurrentPatternAs(UIA_SelectionItemPatternId, IID_PPV_ARGS(&pattern))) || !pattern ||
        FAILED(pattern->get_CurrentIsSelected(&selected)) || !selected || FAILED(item->get_CurrentName(&raw)) ||
        !raw)
        return {};
    Path name(raw);
    SysFreeString(raw);
    if (name.empty() || name == L"." || name == L".." || name.find_first_of(L"\\/:*?\"<>|") != Path::npos ||
        explorerFocus() != owner)
        return {};
    if (directory.back() != L'\\') directory += L'\\';
    // Check the shell display name as well as the real name, including
    // hidden extensions. Never guess between two identically displayed rows.
    WIN32_FIND_DATAW file{};
    HANDLE scan = FindFirstFileW((directory + name + L"*").c_str(), &file);
    if (scan == INVALID_HANDLE_VALUE) return {};
    Path result;
    unsigned checked{};
    do {
        if (++checked > 256) {
            result.clear();
            break;
        }
        if (!available(file.dwFileAttributes) ||
            (file.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
            continue;
        Path candidate = directory + file.cFileName;
        SHFILEINFOW info{};
        if (lstrcmpiW(file.cFileName, name.c_str()) &&
            (!SHGetFileInfoW(candidate.c_str(), file.dwFileAttributes, &info, sizeof(info),
                             SHGFI_DISPLAYNAME | SHGFI_USEFILEATTRIBUTES) ||
             lstrcmpiW(info.szDisplayName, name.c_str())))
            continue;
        if (!result.empty()) {
            result.clear();
            break;
        }
        result = std::move(candidate);
    } while (FindNextFileW(scan, &file));
    FindClose(scan);
    return result;
}

// An Explorer frame also contains an address bar, search, navigation tree and
// in-place editor. Only arm Space for the actual item view.
HWND explorerFocus() {
    // XAML sometimes activates the input site itself when restoring focus.
    HWND active = GetForegroundWindow();
    HWND root = active ? GetAncestor(active, GA_ROOT) : nullptr;
    if (!root || (!desktop(root) && !isClass(root, L"CabinetWClass") && !isClass(root, L"ExploreWClass") &&
                  !fileDialog(root)))
        return nullptr;
    GUITHREADINFO gui{sizeof(gui)};
    if (!GetGUIThreadInfo(0, &gui) || gui.hwndActive != active || gui.hwndCaret ||
        gui.flags & (GUI_INMENUMODE | GUI_INMOVESIZE | GUI_POPUPMENUMODE))
        return nullptr;
    HWND focus = gui.hwndFocus;
    if (!IsChild(root, focus)) return nullptr;
    if (homeSite(focus) && !fileDialog(root)) return homeFileFocused() ? root : nullptr;
    if (!isClass(focus, L"DirectUIHWND") && !isClass(focus, L"SysListView32")) return nullptr;
    for (HWND parent = focus; parent && parent != root; parent = GetParent(parent))
        if (isClass(parent, L"SHELLDLL_DefView")) return root;
    return nullptr;
}

static ComPtr<IFolderView2> folderView(HWND owner) {
    ComPtr<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_LOCAL_SERVER, IID_PPV_ARGS(&windows))))
        return {};
    const bool desk = desktop(owner);
    long count = 1;
    if (!desk) windows->get_Count(&count);
    for (long i = 0; i < count; ++i) {
        VARIANT index{}, empty{};
        index.vt = VT_I4;
        index.lVal = i;
        ComPtr<IDispatch> entry;
        if (desk) {
            long handle{};
            windows->FindWindowSW(&index, &empty, SWC_DESKTOP, &handle, SWFO_NEEDDISPATCH, &entry);
        } else {
            windows->Item(index, &entry);
        }
        ComPtr<IServiceProvider> service;
        ComPtr<IShellBrowser> browser;
        ComPtr<IShellView> view;
        ComPtr<IFolderView2> folder;
        HWND viewWindow{};
        if (entry && SUCCEEDED(entry.As(&service)) &&
            SUCCEEDED(service->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser))) &&
            SUCCEEDED(browser->QueryActiveShellView(&view)) && SUCCEEDED(view->GetWindow(&viewWindow)) &&
            IsWindowVisible(viewWindow) && (desk || IsChild(owner, viewWindow)) && SUCCEEDED(view.As(&folder)))
            return folder;
    }
    return {};
}

static Path itemPath(IShellItem* item) {
    PWSTR raw{};
    if (!item || FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &raw))) return {};
    Path path(raw);
    CoTaskMemFree(raw);
    return path;
}

// Take one screen-space origin while Explorer still owns the focus.
// If a shell view cannot identify the focused item, use a short fade.
void Selection::locate(HWND owner) {
    anchor = {};
    GUITHREADINFO gui{sizeof(gui)};
    RECT item{}, bounds{};
    if (!owner || !GetGUIThreadInfo(0, &gui) || !IsChild(owner, gui.hwndFocus) ||
        !GetWindowRect(gui.hwndFocus, &bounds))
        return;
    ComPtr<IUIAutomationElement> home;
    if (homeFocus && SUCCEEDED(homeFocus.As(&home))) {
        if (FAILED(home->get_CurrentBoundingRectangle(&item))) return;
    } else {
        ComPtr<IAccessible> list;
        if (FAILED(AccessibleObjectFromWindow(gui.hwndFocus, DWORD(OBJID_CLIENT), IID_PPV_ARGS(&list)))) return;
        VARIANT child{};
        if (FAILED(list->get_accFocus(&child))) return;
        if (child.vt == VT_DISPATCH && child.pdispVal) {
            ComPtr<IAccessible> entry;
            child.pdispVal->QueryInterface(IID_PPV_ARGS(&entry));
            VariantClear(&child);
            list = entry;
            child.vt = VT_I4;
            child.lVal = CHILDID_SELF;
        } else if (child.vt != VT_I4 || child.lVal <= 0) {
            VariantClear(&child);
            return;
        }
        LONG w{}, h{};
        if (!list || FAILED(list->accLocation(&item.left, &item.top, &w, &h, child)) || w <= 0 || h <= 0 ||
            h > 512 || w > 32768)
            return;
        item.right = item.left + w;
        item.bottom = item.top + h;
    }
    if (IntersectRect(&anchor, &bounds, &item)) {
        auto side = std::min(256L, anchor.bottom - anchor.top);
        if (anchor.right - anchor.left > side * 3) anchor.right = anchor.left + side;
    }
}

void Selection::restoreFocus(HWND owner) {
    if (!IsWindow(owner) || !SetForegroundWindow(owner) || !homeFocus) return;
    ComPtr<IUIAutomationElement> element;
    if (GetAncestor(GetForegroundWindow(), GA_ROOT) == owner && SUCCEEDED(homeFocus.As(&element)))
        element->SetFocus();
}

bool Selection::fromExplorer(HWND owner) {
    if (fileDialog(owner)) {
        Path current = dialogPath(owner);
        if (current.empty()) return false;
        files.push_back(std::move(current));
        return true;
    }
    folder = folderView(owner);
    ComPtr<IShellItemArray> selected;
    DWORD count{};
    if (!folder || FAILED(folder->GetSelection(FALSE, &selected)) || !selected ||
        FAILED(selected->GetCount(&count)) || !count)
        return false;
    int focused = -1;
    ComPtr<IShellItem> item;
    if (FAILED(folder->GetFocusedItem(&focused))) {
        focused = -1;
        if (homeFileFocused(&homeFocus) && SUCCEEDED(folder->GetSelectedItem(-1, &focused)) && focused >= 0)
            homeIndex = focused;
    }
    if (focused >= 0) folder->GetItem(focused, IID_PPV_ARGS(&item));
    auto current = itemPath(item.Get());
    limited = count > maxSelection;
    for (DWORD n = 0; n < std::min<DWORD>(count, maxSelection); ++n) {
        item.Reset();
        if (FAILED(selected->GetItemAt(n, &item))) continue;
        auto path = itemPath(item.Get());
        if (path.empty()) continue;
        if (path == current) index = int(files.size());
        files.push_back(std::move(path));
    }
    if (count > 1) folder.Reset();
    return !files.empty();
}

bool Selection::adjacent(int step) {
    anchor = {};
    if (files.size() > 1) {
        index = wrap(index, step, int(files.size()));
        return true;
    }
    int pos = homeIndex, count{};
    if (!folder || (pos < 0 && FAILED(folder->GetFocusedItem(&pos))) || pos < 0 ||
        FAILED(folder->ItemCount(SVGIO_ALLVIEW, &count)) || count < 2)
        return false;
    for (int n = 0; n < std::min(count, 64); ++n) {
        pos = wrap(pos, step, count);
        ComPtr<IShellItem> item;
        if (FAILED(folder->GetItem(pos, IID_PPV_ARGS(&item)))) continue;
        auto path = itemPath(item.Get());
        if (path.empty()) continue;
        if (homeIndex >= 0) {
            if (path == files[0]) continue;
            homeIndex = pos;
        } else if (FAILED(folder->SelectItem(pos, SVSI_SELECT | SVSI_DESELECTOTHERS | SVSI_ENSUREVISIBLE |
                                                      SVSI_FOCUSED)))
            return false;
        files[0] = std::move(path);
        return true;
    }
    return false;
}

Paths pickFiles(HWND owner) {
    Paths files;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog))))
        return files;
    dialog->SetOptions(FOS_ALLOWMULTISELECT | FOS_FILEMUSTEXIST | FOS_FORCEFILESYSTEM | FOS_DONTADDTORECENT |
                       FOS_NOCHANGEDIR | FOS_NODEREFERENCELINKS);
    ComPtr<IShellItemArray> items;
    if (FAILED(dialog->Show(owner)) || FAILED(dialog->GetResults(&items))) return files;
    DWORD count{};
    items->GetCount(&count);
    for (DWORD i = 0; i < std::min<DWORD>(count, maxSelection); ++i) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(items->GetItemAt(i, &item))) {
            auto path = itemPath(item.Get());
            if (!path.empty()) files.push_back(std::move(path));
        }
    }
    return files;
}
} // namespace lp
