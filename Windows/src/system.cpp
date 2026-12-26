#include "core.h"
#include <powrprof.h>
#include <reason.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>

namespace tc {
PowerStates powerStates() {
    SYSTEM_POWER_CAPABILITIES caps{};
    if (!GetPwrCapabilities(&caps)) return {};
    // Modern Standby machines may expose only S0 low power idle.
    return {true, bool(caps.AoAc || caps.SystemS1 || caps.SystemS2 || caps.SystemS3),
            bool(caps.SystemS4 && caps.HiberFilePresent && IsPwrHibernateAllowed())};
}
std::optional<SystemRequest> systemRequest(const Str& id) {
    static const std::map<Str, SystemRequest> commands{{L"sleep", {Control::Suspend, 0}},
                                                       {L"hibernate", {Control::Suspend, 1}},
                                                       {L"sleep-displays", {Control::Monitor}},
                                                       {L"show-screen-saver", {Control::ScreenSaver}},
                                                       {L"lock", {Control::Lock}},
                                                       {L"log-out", {Control::Session, EWX_LOGOFF}},
                                                       {L"shutdown", {Control::Session, EWX_POWEROFF}},
                                                       {L"restart", {Control::Session, EWX_REBOOT}},
                                                       {L"mute", {Control::Mute}},
                                                       {L"mic", {Control::Mute, 1}},
                                                       {L"up", {Control::VolumeStep, 1}},
                                                       {L"down", {Control::VolumeStep, -1}},
                                                       {L"play", {Control::Media, VK_MEDIA_PLAY_PAUSE}},
                                                       {L"next", {Control::Media, VK_MEDIA_NEXT_TRACK}},
                                                       {L"prev", {Control::Media, VK_MEDIA_PREV_TRACK}},
                                                       {L"desktop", {Control::Desktop}},
                                                       {L"shot", {Control::Screenshot}}};
    auto found = commands.find(id);
    if (found != commands.end()) return found->second;
    if (id.rfind(L"volume-", 0) == 0) {
        int level = integer(id.substr(7), -1);
        if (level >= 0 && level <= 100) return SystemRequest{Control::Volume, level};
    }
    return {};
}
namespace {
Str powerRequest(SystemRequest request) {
    bool suspend = request.control == Control::Suspend;
    bool hibernate = suspend && request.value != 0;
    if (suspend) {
        auto states = powerStates();
        if (states.known && (hibernate ? !states.hibernate : !states.sleep))
            return hibernate ? L"Hibernate is unavailable. Check Windows power settings."
                             : L"Sleep is unavailable on this PC.";
    }
    if (!suspend && request.value == EWX_LOGOFF)
        return ExitWindowsEx(EWX_LOGOFF, 0) ? L"" : L"Windows could not sign you out.";

    // Enable only the shutdown right already assigned to this process. Always
    // restore the previous state, including when Windows denies the request.
    TOKEN_PRIVILEGES requested{}, previous{};
    requested.PrivilegeCount = 1;
    requested.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    HANDLE token = nullptr;
    if (!LookupPrivilegeValueW(nullptr, SE_SHUTDOWN_NAME, &requested.Privileges[0].Luid) ||
        !OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token))
        return L"Windows denied this power action.";
    DWORD bytes = 0;
    bool enabled = AdjustTokenPrivileges(token, FALSE, &requested, sizeof previous, &previous, &bytes) &&
                   GetLastError() == ERROR_SUCCESS;
    bool accepted = false;
    if (enabled) {
        if (suspend)
            accepted = SetSuspendState(hibernate ? TRUE : FALSE, FALSE, FALSE) != FALSE;
        else
            accepted = ExitWindowsEx(UINT(request.value),
                                     SHTDN_REASON_MAJOR_OTHER | SHTDN_REASON_FLAG_PLANNED) != FALSE;
        if (previous.PrivilegeCount) AdjustTokenPrivileges(token, FALSE, &previous, 0, nullptr, nullptr);
    }
    CloseHandle(token);
    if (!enabled) return L"Windows denied this power action.";
    return accepted ? L"" : L"Windows could not complete the power request.";
}
bool audioRequest(SystemRequest request) {
    ComPtr<IMMDeviceEnumerator> enumerator;
    ComPtr<IMMDevice> device;
    ComPtr<IAudioEndpointVolume> audio;
    bool mic = request.control == Control::Mute && request.value;
    if (FAILED(
            CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&enumerator))) ||
        FAILED(enumerator->GetDefaultAudioEndpoint(mic ? eCapture : eRender, eConsole, &device)) ||
        FAILED(device->Activate(__uuidof(IAudioEndpointVolume), CLSCTX_ALL, nullptr, &audio)))
        return false;
    if (request.control == Control::Mute) {
        BOOL muted = FALSE;
        return SUCCEEDED(audio->GetMute(&muted)) && SUCCEEDED(audio->SetMute(!muted, nullptr));
    }
    if (request.control == Control::VolumeStep) {
        if (request.value > 0)
            return SUCCEEDED(audio->VolumeStepUp(nullptr)) && SUCCEEDED(audio->SetMute(FALSE, nullptr));
        return SUCCEEDED(audio->VolumeStepDown(nullptr));
    }
    return SUCCEEDED(audio->SetMasterVolumeLevelScalar(float(request.value) / 100.f, nullptr)) &&
           (request.value == 0 || SUCCEEDED(audio->SetMute(FALSE, nullptr)));
}
}
Str applySystem(HWND window, SystemRequest request) {
    switch (request.control) {
    case Control::Suspend:
    case Control::Session:
        return powerRequest(request);
    case Control::Monitor:
        DefWindowProcW(window, WM_SYSCOMMAND, SC_MONITORPOWER, 2);
        return {};
    case Control::ScreenSaver:
        DefWindowProcW(window, WM_SYSCOMMAND, SC_SCREENSAVE, 0);
        return {};
    case Control::Lock:
        return LockWorkStation() ? L"" : L"Windows could not lock this PC.";
    case Control::Mute:
    case Control::VolumeStep:
    case Control::Volume:
        return audioRequest(request) ? L"" : L"Audio device unavailable";
    case Control::Media:
        if (keys({WORD(request.value)})) return {};
        break;
    case Control::Desktop:
        if (keys({VK_LWIN, 'D'})) return {};
        break;
    case Control::Screenshot:
        if (keys({VK_LWIN, VK_SHIFT, 'S'})) return {};
        break;
    }
    return L"Windows did not accept this shortcut.";
}
void AppCore::systemAction(SystemRequest request) {
    if (testing || desktopTest) {
        testSystem = request;
        hide();
        return;
    }
    hide(request.control != Control::Suspend && request.control != Control::Session);
    auto error = applySystem(hwnd, request);
    if (!error.empty()) {
        show();
        if (collapsed()) {
            forceExpanded = true;
            resize();
        }
        report(tr(error));
    }
}
}
