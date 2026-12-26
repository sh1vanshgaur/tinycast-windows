#include "services.h"
#include <winhttp.h>
namespace tc {
namespace {
struct Web {
    HINTERNET h = nullptr;
    ~Web() {
        if (h) WinHttpCloseHandle(h);
    }
};
bool endpoint(const Str& url, URL_COMPONENTS& p, Str& host) {
    if (url.empty() || url.size() > 4096 || url.find_first_of(L"\r\n\t \\#") != Str::npos ||
        url.find(L'\0') != Str::npos)
        return false;
    p.dwStructSize = sizeof p;
    p.dwHostNameLength = p.dwUrlPathLength = p.dwExtraInfoLength = p.dwUserNameLength = p.dwPasswordLength =
        DWORD(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &p) || p.dwUserNameLength || p.dwPasswordLength ||
        !p.dwHostNameLength)
        return false;
    host.assign(p.lpszHostName, p.dwHostNameLength);
    return p.nScheme == INTERNET_SCHEME_HTTPS ||
           (p.nScheme == INTERNET_SCHEME_HTTP &&
            (host == L"127.0.0.1" || host == L"localhost" || host == L"::1"));
}
}
bool validEndpoint(const Str& url) {
    URL_COMPONENTS p{};
    Str host;
    return endpoint(url, p, host);
}
Response fetch(const Str& url, const Str& body, const Str& extra, size_t maxSize) {
    URL_COMPONENTS p{};
    Str host;
    if (!endpoint(url, p, host) || body.size() > 1048576) return {};
    bool https = p.nScheme == INTERNET_SCHEME_HTTPS;
    Web session{WinHttpOpen(L"Tinycast/Windows",
                            https ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY,
                            nullptr, nullptr, 0)};
    if (!session.h) return {};
    WinHttpSetTimeouts(session.h, 5000, 5000, 10000, 20000);
    Web conn{WinHttpConnect(session.h, host.c_str(), p.nPort, 0)};
    if (!conn.h) return {};
    Str path = p.dwUrlPathLength ? Str(p.lpszUrlPath, p.dwUrlPathLength) : L"/";
    if (p.dwExtraInfoLength) path.append(p.lpszExtraInfo, p.dwExtraInfoLength);
    Web request{WinHttpOpenRequest(conn.h, body.empty() ? L"GET" : L"POST", path.c_str(), nullptr, nullptr,
                                   nullptr, https ? WINHTTP_FLAG_SECURE : 0)};
    if (!request.h) return {};
    DWORD disabled = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES | WINHTTP_DISABLE_AUTHENTICATION;
    if (!WinHttpSetOption(request.h, WINHTTP_OPTION_DISABLE_FEATURE, &disabled, sizeof disabled)) return {};
    auto payload = utf8(body);
    if (!WinHttpSendRequest(request.h, extra.empty() ? nullptr : extra.c_str(), DWORD(extra.size()),
                            payload.empty() ? nullptr : payload.data(), DWORD(payload.size()),
                            DWORD(payload.size()), 0) ||
        !WinHttpReceiveResponse(request.h, nullptr))
        return {};
    Response result;
    DWORD size = sizeof result.status;
    if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr,
                             &result.status, &size, nullptr))
        return {};
    wchar_t id[513]{};
    size = sizeof id;
    if (WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CUSTOM, L"Mcp-Session-Id", id, &size, nullptr) &&
        std::all_of(id, id + wcslen(id), [](wchar_t c) { return c >= 33 && c <= 126; }))
        result.session = id;
    char buffer[16384];
    auto until = GetTickCount64() + 60000;
    while (GetTickCount64() < until) {
        DWORD n = 0;
        if (!WinHttpQueryDataAvailable(request.h, &n)) return {};
        if (!n) return result;
        if (!WinHttpReadData(request.h, buffer, std::min<DWORD>(n, sizeof buffer), &n) || !n ||
            result.body.size() + n > maxSize)
            return {};
        result.body.append(buffer, n);
        if (!body.empty() &&
            (result.body.find("\n\n") != std::string::npos ||
             result.body.find("\r\n\r\n") != std::string::npos) &&
            result.body.find("data:") != std::string::npos &&
            result.body.find("\"result\"") != std::string::npos)
            return result;
    }
    return {};
}

bool Child::start(const fs::path& exe, Str args) {
    if (!exe.is_absolute() || lower(exe.extension().wstring()) != L".exe" || args.size() > 8192) return false;
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    Handle in, out,
        err(CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                        nullptr));
    if (err.h == INVALID_HANDLE_VALUE || !CreatePipe(&in.h, &input.h, &sa, 65536) ||
        !CreatePipe(&output.h, &out.h, &sa, 65536))
        return false;
    SetHandleInformation(input.h, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(output.h, HANDLE_FLAG_INHERIT, 0);
    job.h = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    if (!job.h || !SetInformationJobObject(job.h, JobObjectExtendedLimitInformation, &limits, sizeof limits))
        return false;
    STARTUPINFOEXW si{};
    si.StartupInfo.cb = sizeof si;
    si.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    si.StartupInfo.hStdInput = in.h;
    si.StartupInfo.hStdOutput = out.h;
    si.StartupInfo.hStdError = err.h;
    SIZE_T size = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    Bytes storage(size);
    si.lpAttributeList = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(si.lpAttributeList, 1, 0, &size)) return false;
    HANDLE allowed[]{in.h, out.h, err.h};
    PROCESS_INFORMATION pi{};
    Str line = L"\"" + exe.wstring() + L"\" " + args;
    bool launched = UpdateProcThreadAttribute(si.lpAttributeList, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST,
                                              allowed, sizeof allowed, nullptr, nullptr) &&
                    CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, TRUE,
                                   CREATE_NO_WINDOW | EXTENDED_STARTUPINFO_PRESENT | CREATE_SUSPENDED,
                                   nullptr, exe.parent_path().c_str(), &si.StartupInfo, &pi);
    DeleteProcThreadAttributeList(si.lpAttributeList);
    if (!launched) return false;
    Handle thread(pi.hThread);
    process.h = pi.hProcess;
    if (!AssignProcessToJobObject(job.h, process.h) || ResumeThread(thread.h) == DWORD(-1)) {
        TerminateProcess(process.h, 1);
        return false;
    }
    return true;
}
Child::~Child() {
    input.close();
    if (process.h && WaitForSingleObject(process.h, 180) == WAIT_TIMEOUT) job.close();
}
bool Child::send(const Str& message, bool framed) {
    auto s = utf8(message);
    if (!input.h || s.empty() || s.size() > 1048576) return false;
    if (framed) {
        DWORD n = DWORD(s.size());
        s.insert(0, reinterpret_cast<char*>(&n), 4);
    } else
        s += '\n';
    auto io = std::async(std::launch::async, [&] {
        DWORD n = 0;
        return WriteFile(input.h, s.data(), DWORD(s.size()), &n, nullptr) && n == s.size();
    });
    if (io.wait_for(std::chrono::seconds(3)) != std::future_status::ready) job.close();
    return io.get();
}
Str Child::receive(bool framed, const std::atomic<bool>& stop, unsigned timeout) {
    auto until = GetTickCount64() + timeout;
    while (!stop && GetTickCount64() < until) {
        DWORD length = 0;
        if (framed && pending.size() >= 4) {
            memcpy(&length, pending.data(), 4);
            if (!length || length > 2097152) return {};
            if (pending.size() >= length + 4) {
                auto message = wide(std::string_view(pending).substr(4, length));
                pending.erase(0, length + 4);
                return message;
            }
        } else if (!framed) {
            auto end = pending.find('\n');
            if (end != std::string::npos) {
                auto line = wide(std::string_view(pending).substr(0, end));
                pending.erase(0, end + 1);
                return trim(line);
            }
        }
        DWORD available = 0;
        if (!PeekNamedPipe(output.h, nullptr, 0, nullptr, &available, nullptr)) return {};
        if (!available) {
            if (WaitForSingleObject(process.h, 20) == WAIT_OBJECT_0) return {};
            continue;
        }
        char buffer[8192];
        DWORD n = 0;
        if (!ReadFile(output.h, buffer, std::min<DWORD>(available, sizeof buffer), &n, nullptr) || !n)
            return {};
        pending.append(buffer, n);
        if (pending.size() > 2113536) return {};
    }
    return {};
}
}
