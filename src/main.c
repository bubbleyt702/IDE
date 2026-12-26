/* IDE: controller-driven text editor with frame timing. */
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
#define BLUE RGB(0,122,204)
#define FG RGB(212,212,212)
#define GREY RGB(133,133,133)
#define WHITE RGB(255,255,255)
#define MAXL 200
#define MAXC 100
#define ROWS 36
#define ROWH 28
#define SLOW_US 25000     /* a frame this long missed a 60 Hz refresh */
#define QUIT_FRAMES 60    /* hold OPTIONS this long to quit */

static uint32_t *fb[2];
static char text[MAXL][MAXC + 1] = {"def main():", "    print(\"hello\")"};
static int lines = 2, row, col, top, pick;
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

static void draw_editor(uint32_t *p) {
    char num[8];
    rect(p, 0, 0, W, H - 32, BG);
    draw(p, 16, 12, "untitled (not saved)", WHITE);
    for (int i = 0; i < ROWS && top + i < lines; i++) {
        int y = 52 + i * ROWH;
        snprintf(num, sizeof num, "%3d", top + i + 1);
        draw(p, 16, y, num, GREY);
        draw(p, 96, y, text[top + i], FG);
    }
    rect(p, 96 + col * 16, 52 + (row - top) * ROWH + 24, 16, 3, WHITE);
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
    if (row >= top + ROWS) top = row - ROWS + 1;
}

/* Appends to a log that can be read over FTP. */
static void note(const char *msg) {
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
    note("start");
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

    int pad = open_pad();
    if (pad < 0) note("error: controller open");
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

        /* The text area is redrawn only after input, once per buffer. */
        if (dirty) { draw_editor(fb[back]); dirty--; }

        char status[128];
        snprintf(status, sizeof status,
                 "Ln %d, Col %d  pick: %c  FPS %u  worst %u ms  slow %u  free %u MB  Hold OPTIONS: quit",
                 row + 1, col + 1, chars[pick], fps, worstMs, slow, freeMb);
        rect(fb[back], 0, H - 32, W, 32, BLUE);
        draw(fb[back], 16, H - 28, status, WHITE);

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
