/* IDE: VS Code-style editor with controller, USB keyboard and mouse. */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/Pad.h>
#include "font8x8_basic.h"
#include "input.h"

int py_run(const char *source, char *out, size_t size); /* python.c */

#define W 1920
#define H 1080
#define FB_BYTES ((size_t)W * H * 4)
#define ALIGN 0x200000
#define RGB(r,g,b) (0x80000000u | ((r) << 16) | ((g) << 8) | (b))
#define BG RGB(30,30,30)
#define SIDE RGB(37,37,38)
#define ACT RGB(51,51,51)
#define BAR RGB(60,60,60)
#define SEL RGB(55,55,61)
#define BLUE RGB(0,122,204)
#define GREEN RGB(137,209,133)
#define FG RGB(212,212,212)
#define GREY RGB(133,133,133)
#define WHITE RGB(255,255,255)
#define MAXL 200
#define MAXC 100
#define MENU_H 32
#define ACT_W 56
#define SIDE_W 300
#define TAB_H 40
#define STATUS_Y (H - 32)
#define PANEL_Y 832
#define TEXT_Y 84
#define ROWH 28
#define LOGN 6
#define SLOW_US 25000     /* a frame this long missed a 60 Hz refresh */
#define QUIT_FRAMES 60    /* hold OPTIONS this long to quit */

static uint32_t *fb[2];
static uint32_t canvas[W * H]; /* the UI without the mouse pointer */
static char text[MAXL][MAXC + 1] = {"def main():", "    print(\"hello\")", "", "main()"};
static int lines = 4, row, col, top, pick;
static int sidebar = 1, panel = 1;
static int viewGx, viewLeft;
static char output[LOGN][80];
static int logCount;
static const char chars[] =
    "abcdefghijklmnopqrstuvwxyz()\"'.:=_,+-*/#[]{}<>!&|%\\^~$@?;`"
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
static const char *menus[] = {"File", "Edit", "Selection", "View", "Go", "Run",
                              "Terminal", "Help"};
static const char *views[] = {"Explorer", "Search", "Source Control",
                              "Run and Debug", "Extensions"};
static const char *tabs[] = {"PROBLEMS", "OUTPUT", "DEBUG CONSOLE", "TERMINAL"};

static void rect(uint32_t *p, int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) p[j * W + i] = c;
}

/* 8x8 glyphs drawn as 16x24; bit 0 is the leftmost pixel. */
static void draw(uint32_t *p, int x, int y, const char *s, uint32_t c) {
    for (; *s && x <= W - 16; s++, x += 16) {
        const char *g = font8x8_basic[*s & 127];
        for (int j = 0; j < 8; j++)
            for (int i = 0; i < 8; i++)
                if (g[j] & (1 << i)) rect(p, x + i * 2, y + j * 3, 2, 3, c);
    }
}

/* Plain arrow: X is the outline, o the fill. Clipped at the screen edges. */
static void draw_pointer(uint32_t *p, int x, int y) {
    static const char *shape[] = {
        "X", "XX", "XoX", "XooX", "XoooX", "XooooX", "XoooooX", "XooooooX",
        "XoooooooX", "XooooXXXX", "XooXoX", "XoX XoX", "XX  XoX", "X    XoX",
        "     XoX", "      XX"};
    for (int j = 0; j < 16; j++)
        for (int i = 0; shape[j][i]; i++) {
            int px = x + i * 2, py = y + j * 2;
            if (shape[j][i] != ' ' && px <= W - 2 && py <= H - 2)
                rect(p, px, py, 2, 2, shape[j][i] == 'X' ? RGB(0,0,0) : WHITE);
        }
}

static void restore(uint32_t *p, int x, int y) {
    int w = x + 24 > W ? W - x : 24;
    for (int j = y; j < y + 32 && j < H; j++)
        memcpy(p + j * W + x, canvas + j * W + x, (size_t)w * 4);
}

static int visible_rows(void) {
    return ((panel ? PANEL_Y : STATUS_Y) - TEXT_Y) / ROWH;
}

/* Simple icons, drawn inside a 56x56 activity bar slot starting at y. */
static void icon(uint32_t *p, int kind, int y, uint32_t c) {
    if (kind == 0) {        /* two sheets */
        rect(p, 22, y + 12, 20, 26, c);
        rect(p, 14, y + 20, 20, 26, c);
        rect(p, 17, y + 23, 14, 20, ACT);
    } else if (kind == 1) { /* magnifier */
        rect(p, 20, y + 12, 22, 22, c);
        rect(p, 24, y + 16, 14, 14, ACT);
        for (int i = 0; i < 12; i++) rect(p, 20 - i, y + 32 + i, 4, 4, c);
    } else if (kind == 2) { /* branches */
        rect(p, 17, y + 12, 10, 10, c);
        rect(p, 17, y + 36, 10, 10, c);
        rect(p, 33, y + 18, 10, 10, c);
        rect(p, 21, y + 22, 2, 14, c);
        rect(p, 23, y + 30, 16, 2, c);
        rect(p, 37, y + 28, 2, 2, c);
    } else if (kind == 3) { /* play */
        for (int i = 0; i < 28; i++)
            rect(p, 18, y + 14 + i, i < 14 ? i * 2 + 2 : (27 - i) * 2 + 2, 1, c);
    } else if (kind == 4) { /* blocks */
        rect(p, 14, y + 18, 13, 13, c);
        rect(p, 14, y + 33, 13, 13, c);
        rect(p, 29, y + 33, 13, 13, c);
        rect(p, 32, y + 12, 13, 13, c);
    } else {                /* gear */
        rect(p, 18, y + 18, 20, 20, c);
        rect(p, 25, y + 12, 6, 32, c);
        rect(p, 12, y + 25, 32, 6, c);
        rect(p, 24, y + 24, 8, 8, ACT);
    }
}

static void draw_ui(uint32_t *p) {
    int ex = ACT_W + (sidebar ? SIDE_W : 0);
    int gx = ex + 80;
    int cols = (W - gx) / 16 - 1;
    int left = col >= cols ? col - cols + 1 : 0;
    char num[8];
    viewGx = gx;
    viewLeft = left;

    rect(p, 0, 0, W, H, BG);

    rect(p, 0, 0, W, MENU_H, BAR);
    for (int i = 0, x = 12; i < 8; i++) {
        draw(p, x, 4, menus[i], i == 3 || i == 5 || i == 7 ? WHITE : GREY);
        x += (int)strlen(menus[i]) * 16 + 24;
    }
    draw(p, W - 700, 4, "untitled - IDE", GREY);

    /* Activity bar: grey items are not available yet. */
    rect(p, 0, MENU_H, ACT_W, STATUS_Y - MENU_H, ACT);
    if (sidebar) rect(p, 0, MENU_H + 4, 3, 48, WHITE);
    icon(p, 0, MENU_H, sidebar ? WHITE : FG);
    for (int i = 1; i < 5; i++) icon(p, i, MENU_H + i * 56, GREY);
    icon(p, 5, STATUS_Y - 56, GREY);

    if (sidebar) {
        rect(p, ACT_W, MENU_H, SIDE_W, STATUS_Y - MENU_H, SIDE);
        draw(p, ACT_W + 16, MENU_H + 12, "EXPLORER", GREY);
        draw(p, ACT_W + 16, MENU_H + 60, "OPEN EDITORS", FG);
        rect(p, ACT_W, MENU_H + 92, SIDE_W, 32, SEL);
        draw(p, ACT_W + 32, MENU_H + 96, "untitled", WHITE);
        draw(p, ACT_W + 16, MENU_H + 148, "OUTLINE", GREY);
        draw(p, ACT_W + 16, MENU_H + 188, "TIMELINE", GREY);
    }

    rect(p, ex, MENU_H, W - ex, TAB_H, SIDE);
    rect(p, ex, MENU_H, 200, TAB_H, BG);
    rect(p, ex, MENU_H, 200, 2, BLUE);
    draw(p, ex + 16, MENU_H + 10, "untitled", WHITE);
    for (int i = 0; i < 20; i++) /* Run button */
        rect(p, W - 48, MENU_H + 10 + i, i < 10 ? i * 2 + 2 : (19 - i) * 2 + 2, 1, GREEN);

    for (int i = 0; i < visible_rows() && top + i < lines; i++) {
        int y = TEXT_Y + i * ROWH;
        snprintf(num, sizeof num, "%3d", top + i + 1);
        draw(p, ex + 16, y, num, GREY);
        if ((int)strlen(text[top + i]) > left) draw(p, gx, y, text[top + i] + left, FG);
    }
    rect(p, gx + (col - left) * 16, TEXT_Y + (row - top) * ROWH + 24, 16, 3, WHITE);

    if (panel) {
        rect(p, ex, PANEL_Y, W - ex, STATUS_Y - PANEL_Y, BG);
        rect(p, ex, PANEL_Y, W - ex, 1, SEL);
        for (int i = 0, x = ex + 16; i < 4; i++) {
            int w = (int)strlen(tabs[i]) * 16;
            draw(p, x, PANEL_Y + 10, tabs[i], i == 1 ? WHITE : GREY);
            if (i == 1) rect(p, x, PANEL_Y + 36, w, 2, BLUE);
            x += w + 40;
        }
        for (int i = 0; i < LOGN && i < logCount; i++)
            draw(p, ex + 16, PANEL_Y + 46 + i * 28, output[i], FG);
    }
}

static void insert_char(char c) {
    int n = (int)strlen(text[row]);
    if (n >= MAXC || col >= MAXC) return;
    memmove(text[row] + col + 1, text[row] + col, n - col + 1);
    text[row][col++] = c;
}

/* Splits the line at the cursor and indents, one level deeper after ':'. */
static void new_line(void) {
    int indent = 0, tail = (int)strlen(text[row] + col);
    if (lines >= MAXL) return;
    while (indent < col && text[row][indent] == ' ') indent++;
    if (col > 0 && text[row][col - 1] == ':') indent += 4;
    if (indent + tail > MAXC) return;
    memmove(text[row + 2], text[row + 1], (size_t)(lines - row - 1) * sizeof text[0]);
    memset(text[row + 1], ' ', indent);
    memcpy(text[row + 1] + indent, text[row] + col, tail + 1);
    text[row][col] = 0;
    lines++; row++; col = indent;
}

static void backspace(void) {
    int n = (int)strlen(text[row]);
    if (col > 0) {
        memmove(text[row] + col - 1, text[row] + col, n - col + 1);
        col--;
    } else if (row > 0) {
        int prev = (int)strlen(text[row - 1]);
        if (prev + n > MAXC) return;
        memcpy(text[row - 1] + prev, text[row], n + 1);
        memmove(text[row], text[row + 1], (size_t)(lines - row - 1) * sizeof text[0]);
        lines--; row--; col = prev;
    }
}

static void delete_forward(void) {
    int oldRow = row, oldCol = col;
    if (col < (int)strlen(text[row])) {
        col++;
        backspace();
    } else if (row < lines - 1) {
        row++;
        col = 0;
        backspace();
        if (row != oldRow) { row = oldRow; col = oldCol; }
    }
}

/* Keeps the cursor inside the text and on screen. */
static void clamp_view(void) {
    if (row < 0) row = 0;
    if (row > lines - 1) row = lines - 1;
    if (col > (int)strlen(text[row])) col = (int)strlen(text[row]);
    if (col < 0) col = 0;
    if (row < top) top = row;
    if (row >= top + visible_rows()) top = row - visible_rows() + 1;
}

/* Shows a message in the Output panel and appends it to a log file. */
static void note(const char *msg) {
    if (logCount == LOGN) {
        memmove(output[0], output[1], (LOGN - 1) * sizeof output[0]);
        logCount--;
    }
    snprintf(output[logCount++], sizeof output[0], "%s", msg);
    FILE *f = fopen("/data/ide.log", "a");
    if (!f) return;
    fprintf(f, "%s\n", msg);
    fclose(f);
}

/* Runs the editor text. The screen does not update until Python returns. */
static void run_code(void) {
    static char source[MAXL * (MAXC + 1) + 1];
    static char result[4096];
    size_t n = 0;
    for (int i = 0; i < lines; i++) {
        size_t len = strlen(text[i]);
        memcpy(source + n, text[i], len);
        n += len;
        source[n++] = '\n';
    }
    source[n] = 0;
    panel = 1;
    note("> Run untitled.py");
    py_run(source, result, sizeof result);
    if (!result[0]) note("(finished, no output)");
    for (char *s = result; *s;) {
        char *end = strchr(s, '\n');
        if (end) *end = 0;
        note(s);
        if (!end) break;
        s = end + 1;
    }
}

static void handle(uint32_t b) {
    int count = (int)sizeof chars - 1;
    if (b & ORBIS_PAD_BUTTON_L2) sidebar = !sidebar;
    if (b & ORBIS_PAD_BUTTON_R2) panel = !panel;
    if (b & ORBIS_PAD_BUTTON_UP) row--;
    if (b & ORBIS_PAD_BUTTON_DOWN) row++;
    if (b & ORBIS_PAD_BUTTON_LEFT) col--;
    if (b & ORBIS_PAD_BUTTON_RIGHT) col++;
    if (b & ORBIS_PAD_BUTTON_L1) pick = (pick + count - 1) % count;
    if (b & ORBIS_PAD_BUTTON_R1) pick = (pick + 1) % count;
    clamp_view();
    if (b & ORBIS_PAD_BUTTON_CROSS) insert_char(chars[pick]);
    if (b & ORBIS_PAD_BUTTON_CIRCLE) insert_char(' ');
    if (b & ORBIS_PAD_BUTTON_SQUARE) backspace();
    if (b & ORBIS_PAD_BUTTON_TRIANGLE) new_line();
    clamp_view();
}

static void handle_key(int key, uint32_t mod) {
    static int caps;
    if (key == 0x3E) { /* F5 */
        run_code();
    } else if (mod & 0x11) { /* Ctrl shortcuts, as in VS Code */
        if (key == 0x05) sidebar = !sidebar; /* Ctrl+B */
        if (key == 0x0D) panel = !panel;     /* Ctrl+J */
    } else {
        char c = key_char(key, (mod & 0x22) != 0, caps);
        if (c) insert_char(c);
        if (key == 0x39) caps = !caps;
        if (key == 0x28) new_line();
        if (key == 0x2A) backspace();
        if (key == 0x2B) for (int i = 0; i < 4; i++) insert_char(' ');
        if (key == 0x4C) delete_forward();
        if (key == 0x4A) col = 0;
        if (key == 0x4D) col = MAXC;
        if (key == 0x4F) col++;
        if (key == 0x50) col--;
        if (key == 0x51) row++;
        if (key == 0x52) row--;
    }
    clamp_view();
}

static void unavailable(const char *name) {
    char msg[80];
    snprintf(msg, sizeof msg, "%s: not available yet", name);
    panel = 1;
    note(msg);
}

static void click(int x, int y) {
    int ex = ACT_W + (sidebar ? SIDE_W : 0);
    if (y < MENU_H) {
        for (int i = 0, mx = 12; i < 8; i++) {
            int w = (int)strlen(menus[i]) * 16 + 24;
            if (x >= mx - 12 && x < mx - 12 + w) {
                if (i == 3) sidebar = !sidebar; /* View */
                else if (i == 5) run_code();
                else if (i == 7) note("F5: run  Ctrl+B: sidebar  Ctrl+J: panel  hold OPTIONS: quit");
                else unavailable(menus[i]);
            }
            mx += w;
        }
    } else if (x < ACT_W) {
        int i = (y - MENU_H) / 56;
        if (y >= STATUS_Y - 56 && y < STATUS_Y) unavailable("Settings");
        else if (i == 0) sidebar = !sidebar;
        else if (i < 5) unavailable(views[i]);
    } else if (y < MENU_H + TAB_H) {
        if (x >= W - 64) run_code();
    } else if (sidebar && x < ex) {
        if (y >= MENU_H + 148 && y < MENU_H + 172) unavailable("Outline");
        if (y >= MENU_H + 188 && y < MENU_H + 212) unavailable("Timeline");
    } else if (panel && y >= PANEL_Y && y < STATUS_Y) {
        for (int i = 0, tx = ex + 16; i < 4 && y < PANEL_Y + 40; i++) {
            int w = (int)strlen(tabs[i]) * 16;
            if (i != 1 && x >= tx && x < tx + w) unavailable(tabs[i]);
            tx += w + 40;
        }
    } else if (x >= viewGx - 8 && y >= TEXT_Y && y < TEXT_Y + visible_rows() * ROWH) {
        row = top + (y - TEXT_Y) / ROWH;
        col = viewLeft + (x - viewGx + 8) / 16;
    }
    clamp_view();
}

static void quit(const char *why) {
    note(why);
    sceSystemServiceLoadExec("exit", NULL);
    for (;;) usleep(100000);
}

/* Free flexible memory in MB, or 0 if the query fails. */
static unsigned free_mb(void) {
    size_t bytes = 0;
    /* The v0.5.4 header types this size_t; the function takes a pointer. */
    if (sceKernelAvailableFlexibleMemorySize((size_t)&bytes) != 0) return 0;
    return (unsigned)(bytes >> 20);
}

int main(void) {
    note("IDE started");
    int video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (video < 0) quit("error: video open");

    OrbisKernelEqueue queue;
    if (sceKernelCreateEqueue(&queue, "flip") < 0) quit("error: event queue");
    sceVideoOutAddFlipEvent(queue, video, 0);

    size_t stride = (FB_BYTES + ALIGN - 1) / ALIGN * ALIGN;
    off_t phys;
    void *mem = NULL;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                                      stride * 2, ALIGN, 3, &phys) < 0)
        quit("error: allocate video memory");
    if (sceKernelMapDirectMemory(&mem, stride * 2, 0x33, 0, phys, ALIGN) < 0)
        quit("error: map video memory");
    fb[0] = (uint32_t *)mem;
    fb[1] = (uint32_t *)((char *)mem + stride);

    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, W, H, W);
    if (sceVideoOutRegisterBuffers(video, 0, (void **)fb, 2, &attr) != 0)
        quit("error: register buffers");
    sceVideoOutSetFlipRate(video, 0);
    note("video ready: 1920x1080");

    int user = 0, pad = -1;
    sceUserServiceInitialize(NULL);
    if (sceUserServiceGetInitialUser(&user) >= 0) {
        if (scePadInit() >= 0) pad = scePadOpen(user, 0, 0, NULL);
        keyboard_open(user);
        mouse_open(user);
    }
    note(pad < 0 ? "error: controller open" : "controller ready");
    note(kbHandle < 0 ? "keyboard unavailable" : "keyboard driver ready");
    note(mouseHandle < 0 ? "mouse unavailable" : "mouse driver ready");
    note("F5: run  Ctrl+B: sidebar  Ctrl+J: panel  hold OPTIONS: quit");

    uint32_t held[32] = {0};
    const uint32_t repeats = ORBIS_PAD_BUTTON_UP | ORBIS_PAD_BUTTON_DOWN |
        ORBIS_PAD_BUTTON_LEFT | ORBIS_PAD_BUTTON_RIGHT | ORBIS_PAD_BUTTON_L1 |
        ORBIS_PAD_BUTTON_R1 | ORBIS_PAD_BUTTON_SQUARE;

    uint64_t start = sceKernelGetProcessTime(), last = start, worst = 0;
    unsigned frames = 0, fps = 0, worstMs = 0, slow = 0, optionsHeld = 0;
    unsigned freeMb = free_mb();
    int back = 0, dirty = 2;
    int mx = W / 2, my = H / 2, pointer = 0;
    int oldX[2] = {W / 2, W / 2}, oldY[2] = {H / 2, H / 2};
    draw_ui(canvas);

    for (int64_t id = 1;; id++) {
        OrbisPadData data = {0};
        uint32_t fire = 0;
        if (pad >= 0 && scePadReadState(pad, &data) != 0) data.buttons = 0;
        for (int i = 0; i < 32; i++) {
            uint32_t bit = 1u << i;
            held[i] = (data.buttons & bit) ? held[i] + 1 : 0;
            if (held[i] == 1 || ((repeats & bit) && held[i] > 20 && held[i] % 4 == 0))
                fire |= bit;
        }
        optionsHeld = (data.buttons & ORBIS_PAD_BUTTON_OPTIONS) ? optionsHeld + 1 : 0;
        if (optionsHeld >= QUIT_FRAMES) quit("quit");

        int changed = 0, keys[16], dx, dy, wheel;
        uint32_t mod, clicked;
        if (fire) { handle(fire); changed = 1; }
        int count = keyboard_poll(keys, &mod);
        for (int i = 0; i < count; i++) { handle_key(keys[i], mod); changed = 1; }
        if (mouse_poll(&dx, &dy, &wheel, &clicked)) {
            pointer = 1;
            mx += dx;
            my += dy;
            if (mx < 0) mx = 0;
            if (mx > W - 1) mx = W - 1;
            if (my < 0) my = 0;
            if (my > H - 1) my = H - 1;
            if (wheel) { row -= wheel > 0 ? 3 : -3; clamp_view(); changed = 1; }
            if (clicked & 1) { click(mx, my); changed = 1; }
        }

        /* The UI is rebuilt only after input, then copied to each buffer. */
        if (changed) { draw_ui(canvas); dirty = 2; }
        if (dirty) {
            memcpy(fb[back], canvas, FB_BYTES);
            dirty--;
        } else {
            restore(fb[back], oldX[back], oldY[back]);
        }

        char status[128];
        snprintf(status, sizeof status,
                 "Ln %d, Col %d  Spaces: 4  UTF-8  Python  pick: %c  FPS %u  worst %u ms  slow %u  free %u MB",
                 row + 1, col + 1, chars[pick], fps, worstMs, slow, freeMb);
        rect(fb[back], 0, STATUS_Y, W, 32, BLUE);
        draw(fb[back], 16, STATUS_Y + 4, status, WHITE);
        if (pointer) draw_pointer(fb[back], mx, my);
        oldX[back] = mx;
        oldY[back] = my;

        sceVideoOutSubmitFlip(video, back, ORBIS_VIDEO_OUT_FLIP_VSYNC, id);
        for (;;) {
            OrbisVideoOutFlipStatus flip;
            OrbisKernelEvent ev;
            int events;
            sceVideoOutGetFlipStatus(video, &flip);
            if (flip.flipArg >= id) break;
            if (sceKernelWaitEqueue(queue, &ev, 1, &events, 0) != 0) break;
        }
        if (id == 1) sceSystemServiceHideSplashScreen();
        back ^= 1;

        uint64_t now = sceKernelGetProcessTime();   /* microseconds */
        if (now - last > worst) worst = now - last;
        if (id > 60 && now - last > SLOW_US) slow++;  /* ignore startup */
        last = now;
        frames++;
        if (now - start >= 1000000) {
            fps = (unsigned)((frames * 1000000ull + (now - start) / 2) / (now - start));
            worstMs = (unsigned)((worst + 500) / 1000);
            freeMb = free_mb();
            frames = 0; worst = 0; start = now;
        }
    }
}
