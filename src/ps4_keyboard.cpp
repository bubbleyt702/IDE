#include "ps4_keyboard.h"
#include <orbis/Sysmodule.h>
#include <cstdio>
#include <cstring>

extern "C" int sceSysmoduleLoadModule(int moduleId);
static constexpr int PS4_SYSMODULE_KEYBOARD = 0x0106;

namespace {
constexpr unsigned USAGE_COUNT = 256;
bool moduleLoaded = false;
bool libraryInitialized = false;
int handle = -1;
bool pressed[USAGE_COUNT]{};

struct ModifierUsage { std::uint16_t bit; std::uint16_t usage; };
constexpr ModifierUsage modifierUsages[] = {
    {ORBIS_KEYBOARD_MOD_LEFT_CTRL, 0xE0},
    {ORBIS_KEYBOARD_MOD_LEFT_SHIFT, 0xE1},
    {ORBIS_KEYBOARD_MOD_LEFT_ALT, 0xE2},
    {ORBIS_KEYBOARD_MOD_LEFT_META, 0xE3},
    {ORBIS_KEYBOARD_MOD_RIGHT_CTRL, 0xE4},
    {ORBIS_KEYBOARD_MOD_RIGHT_SHIFT, 0xE5},
    {ORBIS_KEYBOARD_MOD_RIGHT_ALT, 0xE6},
    {ORBIS_KEYBOARD_MOD_RIGHT_META, 0xE7}
};

void resetKeys() { std::memset(pressed, 0, sizeof(pressed)); }

bool ensureKeyboard() {
    if (!moduleLoaded) {
        int rc = sceSysmoduleLoadModule(PS4_SYSMODULE_KEYBOARD);
        std::printf("[IDE] keyboard sysmodule: 0x%x\n", rc);
        moduleLoaded = true;
    }
    if (!libraryInitialized) {
        int rc = sceKeyboardInit();
        std::printf("[IDE] sceKeyboardInit: 0x%x\n", rc);
        libraryInitialized = (rc == 0);
    }
    return libraryInitialized;
}

char asciiFallback(std::uint16_t usage, bool shift, bool caps) {
    if (usage >= 0x04 && usage <= 0x1D) {
        bool upper = shift != caps;
        return static_cast<char>((upper ? 'A' : 'a') + (usage - 0x04));
    }
    if (usage >= 0x1E && usage <= 0x26) {
        static const char shifted[] = "!@#$%^&*(";
        return shift ? shifted[usage - 0x1E] : static_cast<char>('1' + usage - 0x1E);
    }
    switch (usage) {
        case 0x27: return shift ? ')' : '0';
        case 0x28: return '\n';
        case 0x2A: return '\b';
        case 0x2B: return '\t';
        case 0x2C: return ' ';
        case 0x2D: return shift ? '_' : '-';
        case 0x2E: return shift ? '+' : '=';
        case 0x2F: return shift ? '{' : '[';
        case 0x30: return shift ? '}' : ']';
        case 0x31: return shift ? '|' : '\\';
        case 0x33: return shift ? ':' : ';';
        case 0x34: return shift ? '"' : '\'';
        case 0x35: return shift ? '~' : '`';
        case 0x36: return shift ? '<' : ',';
        case 0x37: return shift ? '>' : '.';
        case 0x38: return shift ? '?' : '/';
        case 0x54: return '/';
        case 0x55: return '*';
        case 0x56: return '-';
        case 0x57: return '+';
        case 0x58: return '\n';
        case 0x63: return '.';
        default: return 0;
    }
}
}

bool ps4KeyboardOpenDevice(int userId) {
    if (handle >= 0) return true;
    if (userId < 0 || !ensureKeyboard()) return false;
    int rc = sceKeyboardOpen(userId, 0, 0, nullptr);
    std::printf("[IDE] sceKeyboardOpen user=%d result=0x%x\n", userId, rc);
    if (rc < 0) return false;
    handle = rc;
    resetKeys();
    return true;
}

void ps4KeyboardCloseDevice() {
    if (handle >= 0) sceKeyboardClose(handle);
    handle = -1;
    resetKeys();
}

bool ps4KeyboardIsOpen() { return handle >= 0; }

unsigned ps4KeyboardPoll(Ps4KeyboardEvent* events, unsigned maxEvents) {
    if (!events || maxEvents == 0 || handle < 0) return 0;
    OrbisKeyboardData data{};
    int rc = sceKeyboardReadState(handle, &data);
    if (rc < 0) {
        ps4KeyboardCloseDevice();
        return 0;
    }
    bool current[USAGE_COUNT]{};
    int count = data.nkeys;
    if (count < 0) count = 0;
    int maxKeys = static_cast<int>(sizeof(data.keycodes) / sizeof(data.keycodes[0]));
    if (count > maxKeys) count = maxKeys;
    for (int i = 0; i < count; ++i) {
        std::uint16_t usage = data.keycodes[i];
        if (usage > 0 && usage < USAGE_COUNT) current[usage] = true;
    }
    for (const auto& item : modifierUsages)
        if ((data.mods & item.bit) != 0) current[item.usage] = true;

    unsigned produced = 0;
    for (unsigned usage = 0; usage < USAGE_COUNT; ++usage) {
        if (current[usage] == pressed[usage]) continue;
        if (produced >= maxEvents) break;
        events[produced++] = Ps4KeyboardEvent{
            static_cast<std::uint16_t>(usage),
            static_cast<std::uint16_t>(data.mods),
            static_cast<std::uint16_t>(data.locks),
            current[usage]
        };
        pressed[usage] = current[usage];
    }
    return produced;
}

char ps4KeyboardUsageToCharacter(std::uint16_t usage,
                                 std::uint16_t modifiers,
                                 std::uint16_t locks) {
    if (handle >= 0) {
        OrbisKeyboardKey2Char translated{};
        int rc = sceKeyboardGetKey2Char(handle, false, locks, modifiers, usage, &translated);
        if (rc >= 0 && translated.ok && translated.keycode > 0 && translated.keycode < 0x80)
            return static_cast<char>(translated.keycode);
    }
    bool shift = (modifiers & (ORBIS_KEYBOARD_MOD_LEFT_SHIFT | ORBIS_KEYBOARD_MOD_RIGHT_SHIFT)) != 0;
    bool caps = (locks & ORBIS_KEYBOARD_CAPS_LOCK) != 0;
    return asciiFallback(usage, shift, caps);
}
