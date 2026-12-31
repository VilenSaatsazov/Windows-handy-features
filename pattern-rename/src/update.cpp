#include "update.h"

#include <bcrypt.h>
#include <winhttp.h>

#include <mutex>
#include <thread>

#include "release.h"

#ifndef UPDATE_BASE
#define UPDATE_BASE L"https://github.com/VilenSaatsazov/Windows-handy-features/releases/download/"
#endif
#ifndef UPDATE_FIRST_DELAY
#define UPDATE_FIRST_DELAY (60 * 1000)
#endif

namespace {

constexpr DWORD kInterval = 24 * 60 * 60 * 1000;
constexpr DWORD kRetryInterval = 60 * 60 * 1000;
constexpr size_t kMaxDescription = 1024, kMaxInstaller = 64 * 1024 * 1024;

std::mutex g_mutex;
UpdateState g_state = UpdateState::None;
Release g_release;
HWND g_notify;
UINT g_message;

void SetState(UpdateState state) {
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_state = state;
    }
    PostMessageW(g_notify, g_message, 0, 0);
}

std::wstring Widen(const std::string& s) { return std::wstring(s.begin(), s.end()); }

struct Http {
    HINTERNET h;
    ~Http() { if (h) WinHttpCloseHandle(h); }
};

// Redirects are followed, but WinHTTP never lets them lead from https to http.
bool Download(const std::wstring& url, size_t limit, std::string& out) {
    wchar_t host[256], path[2048];
    URL_COMPONENTS parts = {};
    parts.dwStructSize = sizeof parts;
    parts.lpszHostName = host;
    parts.dwHostNameLength = 256;
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = 2048;
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return false;
    Http session{WinHttpOpen(L"PatternRename", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0)};
    if (!session.h) return false;
    Http connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
    if (!connection.h) return false;
    Http request{WinHttpOpenRequest(connection.h, L"GET", path, nullptr, nullptr, nullptr,
                                    WINHTTP_FLAG_REFRESH |
                                        (parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0))};
    if (!request.h || !WinHttpSendRequest(request.h, nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.h, nullptr))
        return false;
    DWORD status = 0, size = sizeof status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &status, &size, nullptr) ||
        status != 200)
        return false;
    out.clear();
    char buffer[16384];
    for (DWORD read = 0;;) {
        if (!WinHttpReadData(request.h, buffer, sizeof buffer, &read)) return false;
        if (!read) return true;
        if (out.size() + read > limit) return false;
        out.append(buffer, read);
    }
}

std::string Sha256(const std::string& data) {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    BYTE digest[32];
    std::string text;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0) {
        if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) >= 0) {
            if (BCryptHashData(hash, (PUCHAR)data.data(), (ULONG)data.size(), 0) >= 0 &&
                BCryptFinishHash(hash, digest, sizeof digest, 0) >= 0)
                for (BYTE b : digest) {
                    text += "0123456789abcdef"[b >> 4];
                    text += "0123456789abcdef"[b & 15];
                }
            BCryptDestroyHash(hash);
        }
        BCryptCloseAlgorithmProvider(algorithm, 0);
    }
    return text;
}

// The installer is kept next to the program and removed on the next start.
std::wstring UpdateFolder() {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (!length || length == MAX_PATH) return L"";
    const std::wstring program = path;
    return program.substr(0, program.rfind(L'\\')) + L"\\update";
}
std::wstring InstallerPath() { return UpdateFolder() + L"\\PatternRenameSetup.exe"; }

bool WriteInstaller(const std::string& data) {
    CreateDirectoryW(UpdateFolder().c_str(), nullptr);
    HANDLE file = CreateFileW(InstallerPath().c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file, data.data(), (DWORD)data.size(), &written, nullptr) &&
                    written == data.size();
    return CloseHandle(file) && ok;
}

bool Install(const Release& release) {
    const std::wstring url = UPDATE_BASE L"pattern-rename-v" + Widen(release.version) +
                             L"/PatternRenameSetup.exe";
    std::string data;
    if (!Download(url, kMaxInstaller, data) || Sha256(data) != release.sha256 || !WriteInstaller(data))
        return false;
    // The installer closes this process, replaces the program and starts it again.
    std::wstring command = L"\"" + InstallerPath() + L"\" /S /UPDATE";
    STARTUPINFOW startup = {};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process = {};
    if (!CreateProcessW(InstallerPath().c_str(), &command[0], nullptr, nullptr, FALSE, 0, nullptr,
                        nullptr, &startup, &process))
        return false;
    CloseHandle(process.hThread);
    WaitForSingleObject(process.hProcess, 60 * 1000);
    CloseHandle(process.hProcess);
    // Only a failed installation gets here.
    return false;
}

void CheckLoop() {
    Sleep(UPDATE_FIRST_DELAY);
    DeleteFileW(InstallerPath().c_str());
    RemoveDirectoryW(UpdateFolder().c_str());
    for (;;) {
        std::string text;
        Release release;
        const bool ok = Download(UPDATE_BASE L"pattern-rename-latest/latest.txt", kMaxDescription, text) &&
                        ParseRelease(text, release);
        if (ok && IsNewer(release.version, APP_VERSION)) {
            bool changed = false;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                if (g_state != UpdateState::Downloading && g_release.version != release.version) {
                    g_release = release;
                    changed = true;
                }
            }
            if (changed) SetState(UpdateState::Available);
        }
        Sleep(ok ? kInterval : kRetryInterval);
    }
}

}  // namespace

void StartUpdateChecks(HWND notify, UINT message) {
    g_notify = notify;
    g_message = message;
    std::thread(CheckLoop).detach();
}

UpdateState GetUpdateState() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_state;
}

std::wstring AvailableVersion() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return Widen(g_release.version);
}

void InstallUpdate() {
    Release release;
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (g_state != UpdateState::Available && g_state != UpdateState::Failed) return;
        g_state = UpdateState::Downloading;
        release = g_release;
    }
    PostMessageW(g_notify, g_message, 0, 0);
    std::thread([release] {
        if (!Install(release)) SetState(UpdateState::Failed);
    }).detach();
}
