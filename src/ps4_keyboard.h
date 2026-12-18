#pragma once
#include <cstdint>
#include <orbis/Keyboard.h>

struct Ps4KeyboardEvent {
    std::uint16_t usage;
    std::uint16_t modifiers;
    std::uint16_t locks;
    bool down;
};

bool ps4KeyboardOpenDevice(int userId);
void ps4KeyboardCloseDevice();
bool ps4KeyboardIsOpen();
unsigned ps4KeyboardPoll(Ps4KeyboardEvent* events, unsigned maxEvents);
char ps4KeyboardUsageToCharacter(std::uint16_t usage,
                                 std::uint16_t modifiers,
                                 std::uint16_t locks);
