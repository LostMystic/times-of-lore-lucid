// The system's own "choose a folder" (or "choose a file") window, for finding the player's copy
// of the game: Windows' file dialog, macOS's through osascript, Linux's through zenity or kdialog.
// Returns the chosen path (UTF-8), or "" if none was chosen or no such window could be shown.
#include <string>
#include <cstdio>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shobjidl.h>

std::string pickNative(bool zip) {
    std::string out;
    HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
    IFileOpenDialog* d = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_IFileOpenDialog, (void**)&d))) {
        DWORD o = 0;
        d->GetOptions(&o);
        d->SetOptions(o | FOS_FORCEFILESYSTEM | (zip ? 0 : FOS_PICKFOLDERS));
        if (zip) {
            COMDLG_FILTERSPEC f[] = {{L"Zip files", L"*.zip"}, {L"All files", L"*.*"}};
            d->SetFileTypes(2, f);
            d->SetTitle(L"Choose the zip Times of Lore came in");
        } else d->SetTitle(L"Choose the Times of Lore folder (the one with LORE.EXE)");
        if (SUCCEEDED(d->Show(nullptr))) {
            IShellItem* it = nullptr;
            if (SUCCEEDED(d->GetResult(&it))) {
                PWSTR p = nullptr;
                if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &p))) {
                    int n = WideCharToMultiByte(CP_UTF8, 0, p, -1, nullptr, 0, nullptr, nullptr);
                    if (n > 1) { out.resize(n); WideCharToMultiByte(CP_UTF8, 0, p, -1, &out[0], n, nullptr, nullptr); out.resize(n - 1); }
                    CoTaskMemFree(p);
                }
                it->Release();
            }
        }
        d->Release();
    }
    if (SUCCEEDED(init)) CoUninitialize();
    return out;
}

#else
#include <unistd.h>

static std::string run(const char* cmd) {
    std::string out;
    FILE* p = popen(cmd, "r");
    if (!p) return out;
    char buf[1024];
    while (fgets(buf, sizeof buf, p)) out += buf;
    pclose(p);
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    return out;
}

std::string pickNative(bool zip) {
#ifdef __APPLE__
    return run(zip ? "osascript -e 'POSIX path of (choose file of type {\"zip\", \"public.zip-archive\"} with prompt \"Choose the zip Times of Lore came in\")' 2>/dev/null"
                   : "osascript -e 'POSIX path of (choose folder with prompt \"Choose the Times of Lore folder (the one with LORE.EXE)\")' 2>/dev/null");
#else
    auto have = [](const char* tool) { return !run((std::string("command -v ") + tool + " 2>/dev/null").c_str()).empty(); };
    if (have("zenity"))
        return run(zip ? "zenity --file-selection --title='Choose the zip Times of Lore came in' --file-filter='Zip files | *.zip *.ZIP' 2>/dev/null"
                       : "zenity --file-selection --directory --title='Choose the Times of Lore folder (the one with LORE.EXE)' 2>/dev/null");
    if (have("kdialog"))
        return run(zip ? "kdialog --title 'Choose the zip Times of Lore came in' --getopenfilename ~ '*.zip *.ZIP' 2>/dev/null"
                       : "kdialog --title 'Choose the Times of Lore folder (the one with LORE.EXE)' --getexistingdirectory ~ 2>/dev/null");
    return "";
#endif
}
#endif
