#include "keyboard.h"
#include <orbis/Sysmodule.h>

bool UsbKeyboard::Init() {
    if (sceSysmoduleIsLoaded(ORBIS_SYSMODULE_KEYBOARD) != 0) {
        if (sceSysmoduleLoadModule(ORBIS_SYSMODULE_KEYBOARD) < 0) return false;
    }
    if (sceKeyboardInit() < 0) return false;
    OrbisUserServiceInitializeParams params{};
    params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    int rc = sceUserServiceInitialize(&params);
    if (rc < 0 && rc != ORBIS_USER_SERVICE_ERROR_ALREADY_INITIALIZED) return false;
    if (sceUserServiceGetInitialUser(&user_id_) < 0) return false;
    handle_ = sceKeyboardOpen(user_id_, 0, 0, nullptr);
    return handle_ >= 0;
}

void UsbKeyboard::Poll() {
    if (handle_ >= 0) sceKeyboardReadState(handle_, &data_);
}

int UsbKeyboard::KeyToChar(uint16_t key) {
    OrbisKeyboardKey2Char result{};
    if (handle_ < 0 || sceKeyboardGetKey2Char(handle_, false, data_.locks, data_.mods, key, &result) < 0 || !result.ok) return -1;
    return result.keycode;
}

bool UsbKeyboard::IsDown(uint16_t key) const {
    for (int i = 0; i < data_.nkeys && i < 32; ++i) if (data_.keycodes[i] == key) return true;
    return false;
}

bool UsbKeyboard::Ctrl() const {
    return (data_.mods & (ORBIS_KEYBOARD_MOD_LEFT_CTRL | ORBIS_KEYBOARD_MOD_RIGHT_CTRL)) != 0;
}

bool UsbKeyboard::Shift() const {
    return (data_.mods & (ORBIS_KEYBOARD_MOD_LEFT_SHIFT | ORBIS_KEYBOARD_MOD_RIGHT_SHIFT)) != 0;
}
