/* IDE: VS Code-style layout, controller-driven editor, frame timing. */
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

#define W 1920
#define H 1080
#define FB_BYTES ((size_t)W * H * 4)
#define ALIGN 0x200000
#define RGB(r,g,b) (0x80000000u | ((r) << 16) | ((g) << 8) | (b))
#define BG RGB(30,30,30)
#define SIDE RGB(37,37,38)
#define ACT RGB(51,51,51)
#define SEL RGB(55,55,61)
#define BLUE RGB(0,122,204)
#define FG RGB(212,212,212)
#define GREY RGB(133,133,133)
#define WHITE RGB(255,255,255)
#define MAXL 200
#define MAXC 100
#define ACT_W 56
#define SIDE_W 300
#define TAB_H 40
#define STATUS_Y (H - 32)
#define PANEL_Y 832
#define TEXT_Y 52
#define ROWH 28
#define LOGN 6
#define SLOW_US 25000     /* a frame this long missed a 60 Hz refresh */
#define QUIT_FRAMES 60    /* hold OPTIONS this long to quit */

static uint32_t *fb[2];
static char text[MAXL][MAXC + 1] = {"def main():", "    print(\"hello\")"};
static int lines = 2, row, col, top, pick;
static int sidebar = 1, panel = 1;
static char output[LOGN][80];
static int logCount;
static const char chars[] =
    "abcdefghijklmnopqrstuvwxyz()\"'.:=_,+-*/#[]{}<>!&|%\\^~$@?;`"
    "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";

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

static int visible_rows(void) {
    return ((panel ? PANEL_Y : STATUS_Y) - TEXT_Y) / ROWH;
}

static void draw_ui(uint32_t *p) {
    int ex = ACT_W + (sidebar ? SIDE_W : 0);
    int gx = ex + 80;
    int cols = (W - gx) / 16 - 1;
    int left = col >= cols ? col - cols + 1 : 0;
    char num[8];

    rect(p, 0, 0, W, STATUS_Y, BG);

    /* Activity bar: the Explorer icon is lit while the sidebar is open. */
    rect(p, 0, 0, ACT_W, STATUS_Y, ACT);
    if (sidebar) rect(p, 0, 8, 3, 48, WHITE);
    rect(p, 22, 16, 20, 26, sidebar ? WHITE : GREY);
    rect(p, 14, 24, 20, 26, sidebar ? WHITE : GREY);
    rect(p, 17, 27, 14, 20, ACT);

    if (sidebar) {
        rect(p, ACT_W, 0, SIDE_W, STATUS_Y, SIDE);
        draw(p, ACT_W + 16, 12, "EXPLORER", GREY);
        draw(p, ACT_W + 16, 60, "OPEN EDITORS", FG);
        rect(p, ACT_W, 92, SIDE_W, 32, SEL);
        draw(p, ACT_W + 32, 96, "untitled", WHITE);
    }

    rect(p, ex, 0, W - ex, TAB_H, SIDE);
    rect(p, ex, 0, 200, TAB_H, BG);
    rect(p, ex, 0, 200, 2, BLUE);
    draw(p, ex + 16, 10, "untitled", WHITE);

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
        draw(p, ex + 16, PANEL_Y + 10, "OUTPUT", WHITE);
        rect(p, ex + 16, PANEL_Y + 36, 96, 2, BLUE);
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

static void handle(uint32_t b) {
    int count = (int)sizeof chars - 1;
    if (b & ORBIS_PAD_BUTTON_L2) sidebar = !sidebar;
    if (b & ORBIS_PAD_BUTTON_R2) panel = !panel;
    if (b & ORBIS_PAD_BUTTON_UP && row > 0) row--;
    if (b & ORBIS_PAD_BUTTON_DOWN && row < lines - 1) row++;
    if (b & ORBIS_PAD_BUTTON_LEFT && col > 0) col--;
    if (b & ORBIS_PAD_BUTTON_RIGHT) col++;
    if (col > (int)strlen(text[row])) col = (int)strlen(text[row]);
    if (b & ORBIS_PAD_BUTTON_L1) pick = (pick + count - 1) % count;
    if (b & ORBIS_PAD_BUTTON_R1) pick = (pick + 1) % count;
    if (b & ORBIS_PAD_BUTTON_CROSS) insert_char(chars[pick]);
    if (b & ORBIS_PAD_BUTTON_CIRCLE) insert_char(' ');
    if (b & ORBIS_PAD_BUTTON_SQUARE) backspace();
    if (b & ORBIS_PAD_BUTTON_TRIANGLE) new_line();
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

/* Returns a pad handle, or -1 so the app still renders without input. */
static int open_pad(void) {
    int user;
    sceUserServiceInitialize(NULL);
    if (sceUserServiceGetInitialUser(&user) < 0 || scePadInit() < 0) return -1;
    return scePadOpen(user, 0, 0, NULL);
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

    int pad = open_pad();
    note(pad < 0 ? "error: controller open" : "controller ready");
    note("L2: sidebar  R2: output  hold OPTIONS: quit");
    uint32_t held[32] = {0};
    const uint32_t repeats = ORBIS_PAD_BUTTON_UP | ORBIS_PAD_BUTTON_DOWN |
        ORBIS_PAD_BUTTON_LEFT | ORBIS_PAD_BUTTON_RIGHT | ORBIS_PAD_BUTTON_L1 |
        ORBIS_PAD_BUTTON_R1 | ORBIS_PAD_BUTTON_SQUARE;

    uint64_t start = sceKernelGetProcessTime(), last = start, worst = 0;
    unsigned frames = 0, fps = 0, worstMs = 0, slow = 0, optionsHeld = 0;
    unsigned freeMb = free_mb();
    int back = 0, dirty = 2;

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
        if (fire) { handle(fire); dirty = 2; }

        /* The window is redrawn only after input, once per buffer. */
        if (dirty) { draw_ui(fb[back]); dirty--; }

        char status[128];
        snprintf(status, sizeof status,
                 "Ln %d, Col %d  Spaces: 4  pick: %c  FPS %u  worst %u ms  slow %u  free %u MB",
                 row + 1, col + 1, chars[pick], fps, worstMs, slow, freeMb);
        rect(fb[back], 0, STATUS_Y, W, 32, BLUE);
        draw(fb[back], 16, STATUS_Y + 4, status, WHITE);

        sceVideoOutSubmitFlip(video, back, ORBIS_VIDEO_OUT_FLIP_VSYNC, id);
        for (;;) {
            OrbisVideoOutFlipStatus flip;
            OrbisKernelEvent ev;
            int count;
            sceVideoOutGetFlipStatus(video, &flip);
            if (flip.flipArg >= id) break;
            if (sceKernelWaitEqueue(queue, &ev, 1, &count, 0) != 0) break;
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
