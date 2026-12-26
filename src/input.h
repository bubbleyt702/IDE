/* USB keyboard, mouse and analog stick.
 * Keyboard loading and mouse usage adapted from sealedace/retroarch-ps4,
 * input/drivers/ps4_input.c (GPL-3.0), a RetroArch port.
 * System calls are bound by symbol name, so toolchain header differences
 * cannot break the build. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <orbis/Pad.h>

int k_load(const char *, size_t, const void *, uint32_t, void *, void *)
    __asm__("sceKernelLoadStartModule");
int k_dlsym(int, const char *, void **) __asm__("sceKernelDlsym");
const char *k_word(void) __asm__("sceKernelGetFsSandboxRandomWord");

typedef struct {
    uint64_t timestamp;
    uint32_t intercepted, reserved0;
    int32_t connected, length;
    uint32_t led, modifiers;
    uint16_t keys[16];
    uint8_t reserved1[32];
} KbData;

typedef struct {
    uint64_t timestamp;
    uint8_t connected;
    uint32_t buttons;
    int32_t x, y, wheel, tilt;
    uint8_t reserve[8];
} MouseData;

static int (*kbRead)(int, KbData *);
static int (*mouseRead)(int, MouseData *, int);
static int kbHandle = -1, mouseHandle = -1;

static int load_module(const char *name) {
    char path[256];
    const char *word = k_word();
    snprintf(path, sizeof path, "/%s/common/lib/%s", word ? word : "system", name);
    return k_load(path, 0, NULL, 0, NULL, NULL);
}

static void *sym(int module, const char *name) {
    void *p = NULL;
    return k_dlsym(module, name, &p) == 0 ? p : NULL;
}

static void keyboard_open(int user) {
    int module = load_module("libSceKeyboard.sprx");
    if (module < 0) return;
    void *init = sym(module, "sceDbgKeyboardInit");
    void *open = sym(module, "sceDbgKeyboardOpen");
    void *read = sym(module, "sceDbgKeyboardReadState");
    if (!init) init = sym(module, "sceKeyboardInit");
    if (!open) open = sym(module, "sceKeyboardOpen");
    if (!read) read = sym(module, "sceKeyboardReadState");
    if (!init || !open || !read) return;
    ((int (*)(void))init)();
    void *priv = sym(module, "sceKeyboardSetProcessPrivilege");
    if (priv) ((int (*)(uint8_t))priv)(1);
    kbHandle = ((int (*)(int, int, int, const void *))open)(user, 0, 0, NULL);
    void *get = sym(module, "sceKeyboardGetHandle");
    if (kbHandle < 0 && get) kbHandle = ((int (*)(int, int, int))get)(user, 0, 0);
    kbRead = (int (*)(int, KbData *))read;
}

static void mouse_open(int user) {
    uint8_t param[8] = {1}; /* merge all connected mice */
    int module = load_module("libSceMouse.sprx");
    if (module < 0) return;
    void *init = sym(module, "sceMouseInit");
    void *open = sym(module, "sceMouseOpen");
    void *read = sym(module, "sceMouseRead");
    if (!init || !open || !read) return;
    ((int (*)(void))init)();
    mouseHandle = ((int (*)(int, int, int, const void *))open)(user, 0, 0, param);
    mouseRead = (int (*)(int, MouseData *, int))read;
}

/* US layout: HID usage to character, or 0. */
static char key_char(int key, int shift, int caps) {
    static const char plain[] = "-=[]\\\\;'`,./";
    static const char shifted[] = "_+{}||:\"~<>?";
    if (key >= 0x04 && key <= 0x1D) return (char)((shift != caps ? 'A' : 'a') + key - 0x04);
    if (key >= 0x1E && key <= 0x27) return (shift ? "!@#$%^&*()" : "1234567890")[key - 0x1E];
    if (key == 0x2C) return ' ';
    if (key >= 0x2D && key <= 0x38) return (shift ? shifted : plain)[key - 0x2D];
    /* numeric keypad: / * - + then 1-9, 0 and . */
    if (key >= 0x54 && key <= 0x57) return "/*-+"[key - 0x54];
    if (key >= 0x59 && key <= 0x63) return "1234567890."[key - 0x59];
    return 0;
}

/* Fills out[16] with keys pressed or repeating this frame. */
static int keyboard_poll(int *out, uint32_t *modifiers) {
    static unsigned held[256];
    static uint8_t down[256];
    KbData d;
    int n = 0;
    memset(&d, 0, sizeof d);
    if (kbHandle >= 0 && kbRead) kbRead(kbHandle, &d);
    memset(down, 0, sizeof down);
    *modifiers = 0;
    if (d.connected) {
        *modifiers = d.modifiers;
        for (int i = 0; i < 16; i++)
            if (d.keys[i] >= 4 && d.keys[i] < 0xE0) down[d.keys[i]] = 1;
    }
    for (int k = 4; k < 0xE0; k++) {
        held[k] = down[k] ? held[k] + 1 : 0;
        if (!(held[k] == 1 || (held[k] > 30 && held[k] % 3 == 0))) continue;
        if (k == 0x4B || k == 0x4E) { /* Page Up/Down: ten arrow presses */
            for (int i = 0; i < 10 && n < 16; i++) out[n++] = k == 0x4B ? 0x52 : 0x51;
        } else if (n < 16) {
            out[n++] = k == 0x58 ? 0x28 : k; /* keypad Enter */
        }
    }
    return n;
}

/* Sums movement since the last frame. Returns 1 if a mouse reported. */
static int mouse_poll(int *dx, int *dy, int *wheel, uint32_t *clicked) {
    static uint32_t prev;
    MouseData d[16];
    *dx = *dy = *wheel = 0;
    *clicked = 0;
    if (mouseHandle < 0 || !mouseRead) return 0;
    memset(d, 0, sizeof d);
    int n = mouseRead(mouseHandle, d, 16);
    for (int i = 0; i < n && i < 16; i++) {
        if (!d[i].connected || (d[i].buttons & 0x80000000u)) continue;
        *dx += d[i].x;
        *dy += d[i].y;
        *wheel += d[i].wheel;
        *clicked |= d[i].buttons & ~prev;
        prev = d[i].buttons;
    }
    return n > 0;
}

/* The left stick acts as the D-pad, so it gets the same key repeat. */
static int pad_read_with_stick(int handle, OrbisPadData *data) {
    int result = scePadReadState(handle, data);
    if (result != 0) return result;
    if (data->leftStick.x < 48) data->buttons |= ORBIS_PAD_BUTTON_LEFT;
    if (data->leftStick.x > 208) data->buttons |= ORBIS_PAD_BUTTON_RIGHT;
    if (data->leftStick.y < 48) data->buttons |= ORBIS_PAD_BUTTON_UP;
    if (data->leftStick.y > 208) data->buttons |= ORBIS_PAD_BUTTON_DOWN;
    return 0;
}
#define scePadReadState pad_read_with_stick
