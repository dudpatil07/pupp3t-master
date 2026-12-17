// FprintMacroPadWin: multi-finger macro pad for Windows (WBF + SendInput).
//
// Enrolls through Windows itself (Settings > Accounts > Sign-in options >
// Fingerprint recognition) - one template per finger, in a known order.
// At runtime WinBioIdentify() reports which template matched
// (WINBIO_IDENTITY::TemplateId); that id is looked up in macropad.json:
//
//   {
//     "fingers": {
//       "0": { "type": "command", "value": "dev-env.bat",   "enabled": true },
//       "1": { "type": "keys",    "value": "ctrl+alt+l",    "enabled": true },
//       "2": { "type": "click",   "value": "left",          "enabled": true }
//     }
//   }
//
// Keys are injected with SendInput(), commands run through the shell.
// Template ids are assigned by the biometric provider (usually 0, 1, 2...
// in enrollment order, but check the console log on the first match and
// adjust the ids to what it prints).
//
// Build with Visual Studio 2022 (see windows/README.md). This file was
// written on Linux and has NOT been compiled yet - first build on Windows
// may need small fixes; treat the console log line "matched template N"
// as the source of truth for your ids.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winbio.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <map>
#include <vector>

#pragma comment(lib, "Winbio.lib")

namespace {

struct Action {
    std::string type = "none"; // none | keys | text | command | click
    std::string value;
    bool enabled = false;
};

std::string readFile(const char *path)
{
    FILE *f = nullptr;
    if (fopen_s(&f, path, "rb") != 0 || f == nullptr)
        return {};
    std::string out;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof(buf), f)) > 0)
        out.append(buf, n);
    fclose(f);
    return out;
}

// Minimal extractor for our own schema (no JSON library dependency):
// finds "type"/"value"/"enabled" inside the object following "\"<finger>\"".
bool extractAction(const std::string &json, const std::string &finger, Action &out)
{
    const std::string key = "\"" + finger + "\"";
    const size_t keyPos = json.find(key);
    if (keyPos == std::string::npos)
        return false;
    const size_t objBegin = json.find('{', keyPos);
    const size_t objEnd = json.find('}', objBegin);
    if (objBegin == std::string::npos || objEnd == std::string::npos)
        return false;
    const std::string obj = json.substr(objBegin, objEnd - objBegin);

    auto stringField = [&obj](const char *name) -> std::string {
        const std::string needle = std::string("\"") + name + "\"";
        const size_t p = obj.find(needle);
        if (p == std::string::npos)
            return {};
        const size_t colon = obj.find(':', p + needle.size());
        const size_t open = obj.find('"', colon);
        const size_t close = obj.find('"', open + 1);
        if (open == std::string::npos || close == std::string::npos)
            return {};
        return obj.substr(open + 1, close - open - 1);
    };

    out.type = stringField("type");
    if (out.type.empty())
        out.type = "none";
    out.value = stringField("value");
    out.enabled = obj.find("\"enabled\"") != std::string::npos
        && obj.find("true", obj.find("\"enabled\"")) < objEnd;
    return true;
}

bool loadConfig(const char *path, std::map<std::string, Action> &actions)
{
    const std::string json = readFile(path);
    if (json.empty()) {
        std::fprintf(stderr, "cannot read config %s\n", path);
        return false;
    }
    // Probe template ids 0..31; entries that are absent simply miss.
    for (int i = 0; i < 32; ++i) {
        Action a;
        if (extractAction(json, std::to_string(i), a))
            actions[std::to_string(i)] = a;
    }
    return !actions.empty();
}

// Key names (same vocabulary as the Linux builds) -> VK codes.
int vkFor(const std::string &rawName)
{
    std::string name = rawName;
    for (char &c : name)
        c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    // Trim spaces.
    const size_t b = name.find_first_not_of(" \t");
    const size_t e = name.find_last_not_of(" \t");
    if (b == std::string::npos)
        return 0;
    name = name.substr(b, e - b + 1);

    if (name.size() == 1) {
        const char c = name[0];
        if (c >= 'a' && c <= 'z')
            return toupper(static_cast<unsigned char>(c));
        if (c >= '0' && c <= '9')
            return c;
        if (c == ' ')
            return VK_SPACE;
    }
    static const std::map<std::string, int> names = {
        {"ctrl", VK_CONTROL}, {"control", VK_CONTROL},
        {"shift", VK_SHIFT}, {"alt", VK_MENU},
        {"super", VK_LWIN}, {"meta", VK_LWIN}, {"win", VK_LWIN},
        {"esc", VK_ESCAPE}, {"escape", VK_ESCAPE},
        {"tab", VK_TAB}, {"space", VK_SPACE}, {"enter", VK_RETURN},
        {"return", VK_RETURN}, {"backspace", VK_BACK},
        {"left", VK_LEFT}, {"right", VK_RIGHT}, {"up", VK_UP}, {"down", VK_DOWN},
        {"home", VK_HOME}, {"end", VK_END},
        {"pageup", VK_PRIOR}, {"pagedown", VK_NEXT},
        {"insert", VK_INSERT}, {"delete", VK_DELETE},
        {"f1", VK_F1}, {"f2", VK_F2}, {"f3", VK_F3}, {"f4", VK_F4},
        {"f5", VK_F5}, {"f6", VK_F6}, {"f7", VK_F7}, {"f8", VK_F8},
        {"f9", VK_F9}, {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12},
    };
    const auto it = names.find(name);
    return it == names.end() ? 0 : it->second;
}

void sendKeyChord(const std::string &chord)
{
    std::vector<int> vks;
    std::string current;
    for (size_t i = 0; i <= chord.size(); ++i) {
        if (i == chord.size() || chord[i] == '+') {
            const int vk = vkFor(current);
            if (vk != 0)
                vks.push_back(vk);
            else if (!current.empty())
                std::fprintf(stderr, "unknown key '%s' in chord '%s'\n",
                             current.c_str(), chord.c_str());
            current.clear();
        } else {
            current += chord[i];
        }
    }
    if (vks.empty())
        return;
    INPUT inputs[64] = {};
    UINT count = 0;
    for (int vk : vks) {
        if (count >= 64)
            break;
        INPUT &in = inputs[count++];
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = static_cast<WORD>(vk);
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vk), MAPVK_VK_TO_VSC));
        in.ki.dwFlags = 0; // key down
    }
    for (size_t i = vks.size(); i-- > 0 && count < 64;) {
        INPUT &in = inputs[count++];
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = static_cast<WORD>(vks[i]);
        in.ki.wScan = static_cast<WORD>(MapVirtualKeyW(static_cast<UINT>(vks[i]), MAPVK_VK_TO_VSC));
        in.ki.dwFlags = KEYEVENTF_KEYUP;
    }
    SendInput(count, inputs, sizeof(INPUT));
}

void sendText(const std::string &text)
{
    for (char ch : text) {
        INPUT in = {};
        in.type = INPUT_KEYBOARD;
        in.ki.wVk = 0;
        in.ki.wScan = static_cast<WORD>(static_cast<unsigned char>(ch));
        in.ki.dwFlags = KEYEVENTF_UNICODE;
        SendInput(1, &in, sizeof(INPUT));
        in.ki.dwFlags = KEYEVENTF_UNICODE | KEYEVENTF_KEYUP;
        SendInput(1, &in, sizeof(INPUT));
    }
}

void sendClick(const std::string &value)
{
    DWORD downFlag = MOUSEEVENTF_LEFTDOWN;
    DWORD upFlag = MOUSEEVENTF_LEFTUP;
    if (value == "right") {
        downFlag = MOUSEEVENTF_RIGHTDOWN;
        upFlag = MOUSEEVENTF_RIGHTUP;
    } else if (value == "middle") {
        downFlag = MOUSEEVENTF_MIDDLEDOWN;
        upFlag = MOUSEEVENTF_MIDDLEUP;
    }
    INPUT inputs[4] = {};
    UINT count = 0;
    auto press = [&inputs, &count, downFlag, upFlag](DWORD flag) {
        INPUT &in = inputs[count++];
        in.type = INPUT_MOUSE;
        in.mi.dwFlags = flag;
    };
    press(downFlag);
    press(upFlag);
    if (value == "double") {
        Sleep(140);
        press(downFlag);
        press(upFlag);
    }
    SendInput(count, inputs, sizeof(INPUT));
}

void runAction(const Action &action)
{
    if (!action.enabled || action.type == "none" || action.value.empty())
        return;
    if (action.type == "keys") {
        sendKeyChord(action.value);
    } else if (action.type == "text") {
        sendText(action.value);
    } else if (action.type == "click") {
        sendClick(action.value);
    } else if (action.type == "command") {
        // Detached shell command (e.g. a .bat/.ps1 that launches your
        // dev environment, locks + mutes, or wipes temp files).
        std::string cmd = "cmd.exe /c start \"\" " + action.value;
        STARTUPINFOA si = {};
        si.cb = sizeof(si);
        PROCESS_INFORMATION pi = {};
        if (!CreateProcessA(nullptr, const_cast<char *>(cmd.c_str()), nullptr, nullptr,
                            FALSE, 0, nullptr, nullptr, &si, &pi)) {
            // Fallback for commands that need no `start` semantics.
            std::system(action.value.c_str());
        } else {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
}

BOOL WINAPI consoleHandler(DWORD type)
{
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT) {
        std::printf("\nstopping...\n");
        ExitProcess(0);
    }
    return FALSE;
}

} // namespace

int main(int argc, char *argv[])
{
    const char *configPath = "macropad.json";
    const char *simulate = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--config") == 0 && i + 1 < argc) {
            configPath = argv[++i];
        } else if (std::strcmp(argv[i], "--simulate") == 0 && i + 1 < argc) {
            simulate = argv[++i];
        } else if (std::strcmp(argv[i], "--help") == 0 || std::strcmp(argv[i], "-h") == 0) {
            std::printf("Usage: FprintMacroPadWin [--config macropad.json] [--simulate <template-id>]\n");
            return 0;
        } else {
            std::fprintf(stderr, "unknown argument '%s'\n", argv[i]);
            return 2;
        }
    }

    std::map<std::string, Action> actions;
    if (!loadConfig(configPath, actions)) {
        std::fprintf(stderr, "no usable config in %s (see windows/macropad.example.json)\n", configPath);
        return 1;
    }

    if (simulate != nullptr) {
        const auto it = actions.find(simulate);
        if (it == actions.end()) {
            std::printf("no action configured for template id %s\n", simulate);
            return 0;
        }
        std::printf("simulating template id %s -> %s '%s'\n",
                    simulate, it->second.type.c_str(), it->second.value.c_str());
        runAction(it->second);
        return 0;
    }

    SetConsoleCtrlHandler(consoleHandler, TRUE);

    WINBIO_SESSION session = nullptr;
    HRESULT hr = WinBioOpenSession(WINBIO_TYPE_FINGERPRINT, WINBIO_POOL_SYSTEM, 0, nullptr, 0, &session);
    if (FAILED(hr) || session == nullptr) {
        std::fprintf(stderr, "WinBioOpenSession failed: 0x%08lx\n"
                             "hint: enroll a finger first (Settings > Accounts > Sign-in options)\n",
                     static_cast<long>(hr));
        return 1;
    }

    std::printf("listening. place a finger on the sensor (Ctrl-C stops)...\n");
    for (;;) {
        WINBIO_UNIT_ID unitId = 0;
        WINBIO_IDENTITY identity = {};
        WINBIO_BIOMETRIC_SUBFACTOR subFactor = 0;
        WINBIO_OPERATION_STATUS operationStatus = {};

        hr = WinBioIdentify(session, &unitId, &identity, &subFactor, &operationStatus);
        if (FAILED(hr)) {
            std::fprintf(stderr, "WinBioIdentify failed: 0x%08lx (status 0x%08lx)\n",
                         static_cast<long>(hr), static_cast<long>(operationStatus));
            if (operationStatus == WINBIO_I_NO_MATCH)
                continue; // a finger was presented but matched nothing
            Sleep(500);
            continue;
        }

        if (identity.Type == WINBIO_IDENTITY_TYPE_TEMPLATE) {
            const std::string id = std::to_string(identity.TemplateId);
            std::printf("matched template id %s (unit %lu, subFactor %lu)\n",
                        id.c_str(), static_cast<unsigned long>(unitId),
                        static_cast<unsigned long>(subFactor));
            const auto it = actions.find(id);
            if (it != actions.end()) {
                std::printf("  -> %s '%s'%s\n", it->second.type.c_str(),
                            it->second.value.c_str(), it->second.enabled ? "" : " (disabled)");
                runAction(it->second);
            } else {
                std::printf("  -> no action configured for this id; add it to %s\n", configPath);
            }
        }
    }
}
