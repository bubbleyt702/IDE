#pragma once
#include <cstdint>
#include <orbis/Keyboard.h>
#include <orbis/UserService.h>

class UsbKeyboard {
    int handle_ = -1;
    int user_id_ = -1;
    OrbisKeyboardData data_{};
public:
    bool Init();
    void Poll();
    const OrbisKeyboardData& Data() const { return data_; }
    int KeyToChar(uint16_t key);
    bool IsDown(uint16_t key) const;
    bool Ctrl() const;
    bool Shift() const;
};
