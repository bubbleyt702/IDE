/* IDE milestone 1: stable 1080p output, frame timing and controller input. */
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/SystemService.h>
#include <orbis/UserService.h>
#include <orbis/Pad.h>

#define W 1920
#define H 1080
#define FB_BYTES ((size_t)W * H * 4)
#define ALIGN 0x200000
#define RGB(r,g,b) (0x80000000u | ((r) << 16) | ((g) << 8) | (b))
#define BG RGB(30,30,30)
#define CUR 32
#define STEP 8

static uint32_t *fb[2];

static void rect(uint32_t *p, int x, int y, int w, int h, uint32_t c) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) p[j * W + i] = c;
}

/* 3x5 digits, 15 bits each, top row in the high bits */
static void number(uint32_t *p, int x, int y, unsigned v) {
    static const uint16_t d[10] = {0x7B6F,0x2C97,0x73E7,0x73CF,0x5BC9,
                                   0x79CF,0x79EF,0x7249,0x7BEF,0x7BCF};
    if (v > 999) v = 999;
    for (int n = 2; n >= 0; n--, v /= 10)
        for (int b = 0; b < 15; b++)
            if (d[v % 10] & (1 << (14 - b)))
                rect(p, x + n * 24 + (b % 3) * 6, y + (b / 3) * 6, 6, 6, RGB(255,255,255));
}

static void halt(void) { for (;;) usleep(100000); }

/* Returns a pad handle, or -1 so the app still renders without input. */
static int open_pad(void) {
    int user;
    sceUserServiceInitialize(NULL);
    if (sceUserServiceGetInitialUser(&user) < 0 || scePadInit() < 0) return -1;
    return scePadOpen(user, 0, 0, NULL);
}

int main(void) {
    int video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (video < 0) halt();

    OrbisKernelEqueue queue;
    if (sceKernelCreateEqueue(&queue, "flip") < 0) halt();
    sceVideoOutAddFlipEvent(queue, video, 0);

    size_t stride = (FB_BYTES + ALIGN - 1) / ALIGN * ALIGN;
    off_t phys;
    void *mem = NULL;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(),
                                      stride * 2, ALIGN, 3, &phys) < 0) halt();
    if (sceKernelMapDirectMemory(&mem, stride * 2, 0x33, 0, phys, ALIGN) < 0) halt();
    fb[0] = (uint32_t *)mem;
    fb[1] = (uint32_t *)((char *)mem + stride);

    OrbisVideoOutBufferAttribute attr;
    sceVideoOutSetBufferAttribute(&attr, 0x80000000, 1, 0, W, H, W);
    if (sceVideoOutRegisterBuffers(video, 0, (void **)fb, 2, &attr) != 0) halt();
    sceVideoOutSetFlipRate(video, 0);

    /* Static content is drawn once per buffer. */
    for (int i = 0; i < 2; i++) {
        rect(fb[i], 0, 0, W, H - 32, BG);
        rect(fb[i], 0, H - 32, W, 32, RGB(0,122,204));
    }

    int pad = open_pad();
    int x = W / 2, y = H / 2;
    int oldX[2] = {x, x}, oldY[2] = {y, y};

    uint64_t last = sceKernelGetProcessTime(), start = last, worst = 0;
    unsigned frames = 0, fps = 0, worstMs = 0;
    int back = 0;

    for (int64_t id = 1;; id++) {
        OrbisPadData data = {0};
        if (pad >= 0 && scePadReadState(pad, &data) == 0) {
            if ((data.buttons & ORBIS_PAD_BUTTON_LEFT) && x >= STEP) x -= STEP;
            if ((data.buttons & ORBIS_PAD_BUTTON_RIGHT) && x <= W - CUR - STEP) x += STEP;
            if ((data.buttons & ORBIS_PAD_BUTTON_UP) && y >= 160 + STEP) y -= STEP;
            if ((data.buttons & ORBIS_PAD_BUTTON_DOWN) && y <= H - 32 - CUR - STEP) y += STEP;
        }

        rect(fb[back], oldX[back], oldY[back], CUR, CUR, BG);
        rect(fb[back], x, y, CUR, CUR, RGB(0,122,204));
        oldX[back] = x;
        oldY[back] = y;

        rect(fb[back], 40, 40, 72, 100, BG);
        number(fb[back], 40, 40, fps);       /* top: FPS */
        number(fb[back], 40, 100, worstMs);  /* bottom: worst frame, ms */

        sceVideoOutSubmitFlip(video, back, ORBIS_VIDEO_OUT_FLIP_VSYNC, id);
        for (;;) {
            OrbisVideoOutFlipStatus status;
            OrbisKernelEvent ev;
            int count;
            sceVideoOutGetFlipStatus(video, &status);
            if (status.flipArg >= id) break;
            if (sceKernelWaitEqueue(queue, &ev, 1, &count, 0) != 0) break;
        }
        if (id == 1) sceSystemServiceHideSplashScreen();
        back ^= 1;

        uint64_t now = sceKernelGetProcessTime();   /* microseconds */
        if (now - last > worst) worst = now - last;
        last = now;
        frames++;
        if (now - start >= 1000000) {
            fps = (unsigned)((frames * 1000000ull + (now - start) / 2) / (now - start));
            worstMs = (unsigned)((worst + 500) / 1000);
            frames = 0; worst = 0; start = now;
        }
    }
}
