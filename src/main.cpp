#include <Python.h>
#include <SDL2/SDL.h>
#include <proto-include.h>
#include <orbis/Sysmodule.h>
#include <orbis/UserService.h>
#include <orbis/Keyboard.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>

#include "ps4_keyboard.h"

static constexpr int SCREEN_W = 1920;
static constexpr int SCREEN_H = 1080;
static constexpr int SIDEBAR_W = 280;
static constexpr int HEADER_H = 58;
static constexpr int TAB_H = 42;
static constexpr int OUTPUT_H = 250;
static constexpr int STATUS_H = 34;
static constexpr int EDITOR_TOP = HEADER_H + TAB_H;
static constexpr int OUTPUT_TOP = SCREEN_H - STATUS_H - OUTPUT_H;

static void StartupLog(const char* message) {
    FILE* file = std::fopen("/data/IDE/startup.log", "ab");
    if (!file) file = std::fopen("/data/startup.log", "ab");
    if (file) {
        std::fprintf(file, "%s\n", message ? message : "(null)");
        std::fflush(file);
        std::fclose(file);
    }
    std::printf("[IDE startup] %s\n", message ? message : "(null)");
}

struct Color { Uint8 r, g, b, a; };
static const Color BG{22, 25, 32, 255};
static const Color PANEL{29, 33, 42, 255};
static const Color PANEL2{36, 41, 52, 255};
static const Color TEXT{220, 225, 235, 255};
static const Color MUTED{139, 149, 166, 255};
static const Color ACCENT{65, 145, 220, 255};
static const Color GREEN{95, 190, 135, 255};
static const Color LINE{48, 55, 68, 255};
static const Color WHITE{245, 247, 250, 255};

struct Glyph {
    SDL_Texture* texture = nullptr;
    int width = 0;
    int height = 0;
    int bearingX = 0;
    int bearingY = 0;
    int advance = 0;
};

class FontRenderer {
    FT_Library library_{};
    FT_Face face_{};
    SDL_Renderer* renderer_ = nullptr;
    std::map<unsigned char, Glyph> glyphs_;
    bool ready_ = false;
public:
    bool Init(SDL_Renderer* renderer, const char* path, int size) {
        renderer_ = renderer;
        if (FT_Init_FreeType(&library_) != 0) return false;
        if (FT_New_Face(library_, path, 0, &face_) != 0) return false;
        if (FT_Set_Pixel_Sizes(face_, 0, size) != 0) return false;
        ready_ = true;
        return true;
    }
    Glyph& Get(unsigned char ch) {
        auto found = glyphs_.find(ch);
        if (found != glyphs_.end()) return found->second;
        Glyph g{};
        if (FT_Load_Glyph(face_, FT_Get_Char_Index(face_, ch), FT_LOAD_DEFAULT) == 0 &&
            FT_Render_Glyph(face_->glyph, FT_RENDER_MODE_NORMAL) == 0) {
            FT_GlyphSlot slot = face_->glyph;
            g.width = static_cast<int>(slot->bitmap.width);
            g.height = static_cast<int>(slot->bitmap.rows);
            g.bearingX = slot->bitmap_left;
            g.bearingY = slot->bitmap_top;
            g.advance = static_cast<int>(slot->advance.x >> 6);
            if (g.width > 0 && g.height > 0) {
                SDL_Surface* surface = SDL_CreateRGBSurface(
                    0, g.width, g.height, 32,
                    0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000);
                if (surface) {
                    SDL_LockSurface(surface);
                    auto* pixels = static_cast<Uint32*>(surface->pixels);
                    const int pitch = slot->bitmap.pitch;
                    for (int y = 0; y < g.height; ++y) {
                        const unsigned char* src = pitch >= 0
                            ? slot->bitmap.buffer + y * pitch
                            : slot->bitmap.buffer + (g.height - 1 - y) * (-pitch);
                        for (int x = 0; x < g.width; ++x) {
                            Uint8 alpha = src[x];
                            pixels[y * (surface->pitch / 4) + x] =
                                SDL_MapRGBA(surface->format, 255, 255, 255, alpha);
                        }
                    }
                    SDL_UnlockSurface(surface);
                    g.texture = SDL_CreateTextureFromSurface(renderer_, surface);
                    if (g.texture) SDL_SetTextureBlendMode(g.texture, SDL_BLENDMODE_BLEND);
                    SDL_FreeSurface(surface);
                }
            }
        } else {
            g.advance = 8;
        }
        return glyphs_.emplace(ch, g).first->second;
    }
    void Draw(const std::string& value, int x, int baseline, Color color) {
        if (!ready_) return;
        int pen = x;
        for (unsigned char ch : value) {
            if (ch == '\n' || ch == '\r') continue;
            if (ch < 32 || ch > 126) ch = '?';
            Glyph& g = Get(ch);
            if (g.texture) {
                SDL_Rect dst{pen + g.bearingX, baseline - g.bearingY, g.width, g.height};
                SDL_SetTextureColorMod(g.texture, color.r, color.g, color.b);
                SDL_SetTextureAlphaMod(g.texture, color.a);
                SDL_RenderCopy(renderer_, g.texture, nullptr, &dst);
            }
            pen += g.advance;
        }
    }
    void Shutdown() {
        for (auto& entry : glyphs_) if (entry.second.texture) SDL_DestroyTexture(entry.second.texture);
        glyphs_.clear();
        if (face_) { FT_Done_Face(face_); face_ = nullptr; }
        if (library_) { FT_Done_FreeType(library_); library_ = nullptr; }
        ready_ = false;
    }
    ~FontRenderer() { Shutdown(); }
};

static void Fill(SDL_Renderer* r, int x, int y, int w, int h, Color c) {
    SDL_Rect rect{x, y, w, h};
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderFillRect(r, &rect);
}
static void Stroke(SDL_Renderer* r, int x, int y, int w, int h, Color c) {
    SDL_Rect rect{x, y, w, h};
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_RenderDrawRect(r, &rect);
}
static std::vector<std::string> SplitLines(const std::string& value) {
    std::vector<std::string> out;
    std::stringstream stream(value);
    std::string line;
    while (std::getline(stream, line)) out.push_back(line);
    if (out.empty()) out.emplace_back();
    if (!value.empty() && value.back() == '\n') out.emplace_back();
    return out;
}
static std::string JoinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out.push_back('\n');
        out += lines[i];
    }
    return out;
}
static std::string ReadText(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::ostringstream data;
    data << file.rdbuf();
    return data.str();
}
static bool WriteText(const char* path, const std::string& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return file.good();
}

class IDEApp {
    SDL_Window* window_ = nullptr;
    SDL_Surface* windowSurface_ = nullptr;
    SDL_Renderer* renderer_ = nullptr;
    FontRenderer font_;
    int userId_ = -1;
    bool keyboardOpen_ = false;
    Uint32 keyboardRetryAt_ = 0;
    bool running_ = true;
    bool pythonReady_ = false;
    bool dirty_ = false;
    int focus_ = 0; // 0 editor, 1 explorer, 2 output
    int cursorLine_ = 0;
    int cursorCol_ = 0;
    int scrollLine_ = 0;
    int outputScroll_ = 0;
    int selectedFile_ = 0;
    int mouseX_ = 0, mouseY_ = 0;
    std::vector<std::string> lines_{"# Welcome to IDE", "print('Hello from PS4 IDE')"};
    std::vector<std::string> output_{"Starting CPython 3.15.3..."};
    std::string status_ = "Starting IDE";
    const char* filePath_ = "/data/IDE/main.py";

    void OpenKeyboard() {
        if (userId_ >= 0 && ps4KeyboardOpenDevice(userId_)) {
            keyboardOpen_ = true;
            status_ = "USB keyboard connected";
        } else {
            keyboardOpen_ = false;
            status_ = "Connect a USB keyboard";
        }
        keyboardRetryAt_ = SDL_GetTicks() + 2000;
    }
    SDL_Keymod Modifiers(std::uint16_t mods) {
        SDL_Keymod result = KMOD_NONE;
        if (mods & ORBIS_KEYBOARD_MOD_LEFT_CTRL) result = static_cast<SDL_Keymod>(result | KMOD_LCTRL);
        if (mods & ORBIS_KEYBOARD_MOD_RIGHT_CTRL) result = static_cast<SDL_Keymod>(result | KMOD_RCTRL);
        if (mods & ORBIS_KEYBOARD_MOD_LEFT_SHIFT) result = static_cast<SDL_Keymod>(result | KMOD_LSHIFT);
        if (mods & ORBIS_KEYBOARD_MOD_RIGHT_SHIFT) result = static_cast<SDL_Keymod>(result | KMOD_RSHIFT);
        if (mods & ORBIS_KEYBOARD_MOD_LEFT_ALT) result = static_cast<SDL_Keymod>(result | KMOD_LALT);
        if (mods & ORBIS_KEYBOARD_MOD_RIGHT_ALT) result = static_cast<SDL_Keymod>(result | KMOD_RALT);
        if (mods & ORBIS_KEYBOARD_MOD_LEFT_META) result = static_cast<SDL_Keymod>(result | KMOD_LGUI);
        if (mods & ORBIS_KEYBOARD_MOD_RIGHT_META) result = static_cast<SDL_Keymod>(result | KMOD_RGUI);
        return result;
    }
    void PushKeyboardEvents() {
        if (!ps4KeyboardIsOpen()) {
            keyboardOpen_ = false;
            if (SDL_TICKS_PASSED(SDL_GetTicks(), keyboardRetryAt_)) OpenKeyboard();
            return;
        }
        Ps4KeyboardEvent events[64]{};
        unsigned count = ps4KeyboardPoll(events, 64);
        if (!ps4KeyboardIsOpen()) {
            keyboardOpen_ = false;
            keyboardRetryAt_ = SDL_GetTicks() + 2000;
        }
        for (unsigned i = 0; i < count; ++i) {
            const auto& key = events[i];
            if (key.usage == 0 || key.usage > 255) continue;
            SDL_Scancode scan = static_cast<SDL_Scancode>(key.usage);
            SDL_Event ev{};
            ev.type = key.down ? SDL_KEYDOWN : SDL_KEYUP;
            ev.key.type = ev.type;
            ev.key.state = key.down ? SDL_PRESSED : SDL_RELEASED;
            ev.key.repeat = 0;
            ev.key.windowID = window_ ? SDL_GetWindowID(window_) : 0;
            ev.key.keysym.scancode = scan;
            ev.key.keysym.sym = SDL_GetKeyFromScancode(scan);
            SDL_Keymod keyMods = Modifiers(key.modifiers);
            ev.key.keysym.mod = static_cast<Uint16>(keyMods);
            SDL_SetModState(keyMods);
            SDL_PushEvent(&ev);

            if (key.down) {
                char ch = ps4KeyboardUsageToCharacter(key.usage, key.modifiers, key.locks);
                if (ch >= 32 && ch <= 126) {
                    SDL_Event text{};
                    text.type = SDL_TEXTINPUT;
                    text.text.type = SDL_TEXTINPUT;
                    text.text.timestamp = SDL_GetTicks();
                    text.text.windowID = window_ ? SDL_GetWindowID(window_) : 0;
                    text.text.text[0] = ch;
                    text.text.text[1] = '\0';
                    SDL_PushEvent(&text);
                }
            }
        }
    }
    void Save() {
        if (WriteText(filePath_, JoinLines(lines_))) {
            dirty_ = false;
            status_ = "Saved /data/IDE/main.py";
        } else status_ = "Save failed: /data/IDE/main.py";
    }
    void RunPython() {
        if (!pythonReady_) { status_ = "CPython did not initialize"; return; }
        Save();
        const char* runner =
            "import io, contextlib, traceback\n"
            "_ide_out = io.StringIO()\n"
            "try:\n"
            "    with contextlib.redirect_stdout(_ide_out), contextlib.redirect_stderr(_ide_out):\n"
            "        _ide_src = open('/data/IDE/main.py', encoding='utf-8').read()\n"
            "        exec(compile(_ide_src, '/data/IDE/main.py', 'exec'), {'__name__': '__main__'})\n"
            "except BaseException:\n"
            "    traceback.print_exc(file=_ide_out)\n"
            "open('/data/IDE/output.txt', 'w', encoding='utf-8').write(_ide_out.getvalue())\n";
        int rc = PyRun_SimpleString(runner);
        std::string result = ReadText("/data/IDE/output.txt");
        output_ = SplitLines(result.empty() ? (rc == 0 ? "Program finished with no output." : "Python execution failed.") : result);
        outputScroll_ = 0;
        status_ = (rc != 0 || result.find("Traceback") != std::string::npos)
            ? "Run finished with Python errors" : "Run completed";
        focus_ = 2;
    }
    void InsertText(const char* text) {
        if (!text || focus_ != 0) return;
        for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; ++p) {
            if (*p < 32 || *p > 126) continue;
            lines_[cursorLine_].insert(lines_[cursorLine_].begin() + cursorCol_, static_cast<char>(*p));
            ++cursorCol_;
            dirty_ = true;
        }
    }
    void EditorKey(SDL_Keycode key) {
        if (key == SDLK_LEFT) {
            if (cursorCol_ > 0) --cursorCol_;
            else if (cursorLine_ > 0) { --cursorLine_; cursorCol_ = static_cast<int>(lines_[cursorLine_].size()); }
        } else if (key == SDLK_RIGHT) {
            if (cursorCol_ < static_cast<int>(lines_[cursorLine_].size())) ++cursorCol_;
            else if (cursorLine_ + 1 < static_cast<int>(lines_.size())) { ++cursorLine_; cursorCol_ = 0; }
        } else if (key == SDLK_UP) {
            if (cursorLine_ > 0) { --cursorLine_; cursorCol_ = std::min(cursorCol_, static_cast<int>(lines_[cursorLine_].size())); }
        } else if (key == SDLK_DOWN) {
            if (cursorLine_ + 1 < static_cast<int>(lines_.size())) { ++cursorLine_; cursorCol_ = std::min(cursorCol_, static_cast<int>(lines_[cursorLine_].size())); }
        } else if (key == SDLK_HOME) cursorCol_ = 0;
        else if (key == SDLK_END) cursorCol_ = static_cast<int>(lines_[cursorLine_].size());
        else if (key == SDLK_RETURN || key == SDLK_KP_ENTER) {
            std::string tail = lines_[cursorLine_].substr(cursorCol_);
            lines_[cursorLine_].erase(cursorCol_);
            lines_.insert(lines_.begin() + cursorLine_ + 1, tail);
            ++cursorLine_; cursorCol_ = 0; dirty_ = true;
        } else if (key == SDLK_BACKSPACE) {
            if (cursorCol_ > 0) { lines_[cursorLine_].erase(cursorCol_ - 1, 1); --cursorCol_; dirty_ = true; }
            else if (cursorLine_ > 0) {
                cursorCol_ = static_cast<int>(lines_[cursorLine_ - 1].size());
                lines_[cursorLine_ - 1] += lines_[cursorLine_];
                lines_.erase(lines_.begin() + cursorLine_);
                --cursorLine_; dirty_ = true;
            }
        } else if (key == SDLK_DELETE) {
            if (cursorCol_ < static_cast<int>(lines_[cursorLine_].size())) { lines_[cursorLine_].erase(cursorCol_, 1); dirty_ = true; }
            else if (cursorLine_ + 1 < static_cast<int>(lines_.size())) {
                lines_[cursorLine_] += lines_[cursorLine_ + 1];
                lines_.erase(lines_.begin() + cursorLine_ + 1); dirty_ = true;
            }
        } else if (key == SDLK_TAB) {
            lines_[cursorLine_].insert(cursorCol_, "    ");
            cursorCol_ += 4; dirty_ = true;
        }
    }
    void MouseClick(int x, int y) {
        if (x < SIDEBAR_W) {
            focus_ = 1;
            if (y >= 145 && y < 200) { selectedFile_ = 0; focus_ = 0; status_ = "Opened main.py"; }
            else if (y >= 200 && y < 240) focus_ = 1;
        } else if (y >= OUTPUT_TOP) {
            focus_ = 2;
        } else if (y >= EDITOR_TOP && y < OUTPUT_TOP) {
            focus_ = 0;
            int row = std::max(0, (y - 135) / 26);
            cursorLine_ = std::min(scrollLine_ + row, static_cast<int>(lines_.size()) - 1);
            int col = std::max(0, (x - 345) / 13);
            cursorCol_ = std::min(col, static_cast<int>(lines_[cursorLine_].size()));
        }
    }
    void HandleEvent(const SDL_Event& ev) {
        if (ev.type == SDL_QUIT) { running_ = false; return; }
        if (ev.type == SDL_MOUSEMOTION) { mouseX_ = ev.motion.x; mouseY_ = ev.motion.y; return; }
        if (ev.type == SDL_MOUSEBUTTONDOWN) {
            mouseX_ = ev.button.x; mouseY_ = ev.button.y;
            if (ev.button.button == SDL_BUTTON_LEFT) MouseClick(mouseX_, mouseY_);
            return;
        }
        if (ev.type == SDL_MOUSEWHEEL) {
            if (mouseY_ >= OUTPUT_TOP) outputScroll_ = std::max(0, outputScroll_ - ev.wheel.y);
            else if (mouseX_ >= SIDEBAR_W) scrollLine_ = std::max(0, scrollLine_ - ev.wheel.y);
            return;
        }
        if (ev.type == SDL_TEXTINPUT) { InsertText(ev.text.text); return; }
        if (ev.type != SDL_KEYDOWN || ev.key.repeat) return;

        SDL_Keycode key = ev.key.keysym.sym;
        SDL_Keymod mods = static_cast<SDL_Keymod>(ev.key.keysym.mod | SDL_GetModState());
        bool ctrl = (mods & KMOD_CTRL) != 0;
        if (ctrl && key == SDLK_s) { Save(); return; }
        if (ctrl && (key == SDLK_r || key == SDLK_RETURN)) { RunPython(); return; }
        if (ctrl && key == SDLK_n) {
            lines_.assign(1, ""); cursorLine_ = cursorCol_ = 0; dirty_ = true;
            status_ = "New file buffer"; focus_ = 0; return;
        }
        if (key == SDLK_F5) { RunPython(); return; }
        if (key == SDLK_F6) { focus_ = (focus_ + 1) % 3; return; }
        if (key == SDLK_ESCAPE) { focus_ = 0; return; }
        if (focus_ == 0) EditorKey(key);
        else if (focus_ == 1) {
            if (key == SDLK_UP || key == SDLK_DOWN) selectedFile_ = 0;
            if (key == SDLK_RETURN) { focus_ = 0; status_ = "Opened main.py"; }
        } else if (focus_ == 2) {
            if (key == SDLK_UP) outputScroll_ = std::max(0, outputScroll_ - 1);
            if (key == SDLK_DOWN) outputScroll_ = std::min(std::max(0, static_cast<int>(output_.size()) - 1), outputScroll_ + 1);
        }
    }
    void DrawText(const std::string& value, int x, int baseline, Color color = TEXT) {
        font_.Draw(value, x, baseline, color);
    }
    void Draw() {
        SDL_SetRenderDrawColor(renderer_, BG.r, BG.g, BG.b, BG.a);
        SDL_RenderClear(renderer_);

        Fill(renderer_, 0, 0, SCREEN_W, HEADER_H, PANEL);
        Fill(renderer_, 0, HEADER_H, SIDEBAR_W, SCREEN_H - HEADER_H - STATUS_H, PANEL);
        Fill(renderer_, SIDEBAR_W, HEADER_H, SCREEN_W - SIDEBAR_W, TAB_H, PANEL2);
        Fill(renderer_, 0, OUTPUT_TOP, SCREEN_W, OUTPUT_H, PANEL);
        Fill(renderer_, 0, SCREEN_H - STATUS_H, SCREEN_W, STATUS_H, PANEL);
        Fill(renderer_, SIDEBAR_W - 1, HEADER_H, 1, SCREEN_H - HEADER_H - STATUS_H, LINE);
        Fill(renderer_, SIDEBAR_W, HEADER_H + TAB_H - 1, SCREEN_W - SIDEBAR_W, 1, LINE);
        Fill(renderer_, 0, OUTPUT_TOP, SCREEN_W, 2, LINE);

        DrawText("IDE", 24, 39, WHITE);
        DrawText("File   Edit   View   Run   Terminal   Help", 120, 38, MUTED);
        DrawText(keyboardOpen_ ? "USB KEYBOARD" : "NO KEYBOARD", 1640, 38, keyboardOpen_ ? GREEN : MUTED);

        DrawText("EXPLORER", 20, 91, MUTED);
        DrawText("OPEN EDITORS", 20, 137, MUTED);
        if (focus_ == 1) Fill(renderer_, 10, 150, 250, 38, PANEL2);
        DrawText(dirty_ ? "  main.py  *" : "  main.py", 24, 176, focus_ == 1 ? WHITE : TEXT);
        DrawText("IDE PROJECT", 20, 224, MUTED);
        DrawText("  > main.py", 24, 264, GREEN);
        DrawText("  > output.txt", 24, 302, MUTED);
        DrawText("  > python/", 24, 340, MUTED);
        DrawText("  > projects/", 24, 378, MUTED);
        DrawText("KEYBOARD SHORTCUTS", 20, 900, MUTED);
        DrawText("F6  Switch panel", 20, 934, MUTED);
        DrawText("Ctrl+S  Save", 20, 968, MUTED);
        DrawText("F5  Run Python", 20, 1002, MUTED);

        DrawText(dirty_ ? "main.py  *" : "main.py", SIDEBAR_W + 18, 87, WHITE);
        DrawText("Python", SIDEBAR_W + 155, 87, MUTED);
        if (focus_ == 0) Fill(renderer_, SIDEBAR_W, HEADER_H + TAB_H - 2, 110, 2, ACCENT);

        int visibleRows = (OUTPUT_TOP - 140) / 26;
        if (cursorLine_ < scrollLine_) scrollLine_ = cursorLine_;
        if (cursorLine_ >= scrollLine_ + visibleRows) scrollLine_ = cursorLine_ - visibleRows + 1;
        SDL_Rect editorClip{SIDEBAR_W, EDITOR_TOP, SCREEN_W - SIDEBAR_W, OUTPUT_TOP - EDITOR_TOP};
        SDL_RenderSetClipRect(renderer_, &editorClip);
        for (int row = 0; row < visibleRows && scrollLine_ + row < static_cast<int>(lines_.size()); ++row) {
            int lineNo = scrollLine_ + row;
            int y = 135 + row * 26;
            if (lineNo == cursorLine_) Fill(renderer_, SIDEBAR_W + 12, y - 19, SCREEN_W - SIDEBAR_W - 25, 25, PANEL);
            DrawText(std::to_string(lineNo + 1), SIDEBAR_W + 20, y, MUTED);
            DrawText(lines_[lineNo], SIDEBAR_W + 75, y, TEXT);
            if (lineNo == cursorLine_ && focus_ == 0) {
                int caretX = std::min(SCREEN_W - 3, SIDEBAR_W + 75 + cursorCol_ * 13);
                Fill(renderer_, caretX, y - 18, 2, 23, ACCENT);
            }
        }
        SDL_RenderSetClipRect(renderer_, nullptr);

        DrawText("OUTPUT", 20, OUTPUT_TOP + 35, focus_ == 2 ? WHITE : MUTED);
        DrawText("PYTHON OUTPUT", 150, OUTPUT_TOP + 35, MUTED);
        SDL_Rect outputClip{10, OUTPUT_TOP + 48, SCREEN_W - 20, OUTPUT_H - 58};
        SDL_RenderSetClipRect(renderer_, &outputClip);
        const int outputRows = (OUTPUT_H - 62) / 26;
        for (int i = 0; i < outputRows && outputScroll_ + i < static_cast<int>(output_.size()); ++i) {
            std::string line = output_[outputScroll_ + i];
            if (line.size() > 180) line.resize(180);
            DrawText(line, 24, OUTPUT_TOP + 78 + i * 26, i == 0 ? GREEN : TEXT);
        }
        SDL_RenderSetClipRect(renderer_, nullptr);

        DrawText(status_, 20, SCREEN_H - 10, WHITE);
        DrawText("Ln " + std::to_string(cursorLine_ + 1) + ", Col " + std::to_string(cursorCol_ + 1),
                 1660, SCREEN_H - 10, MUTED);

        // The OpenOrbis PS4 SDL2 sample presents the software-rendered window
        // through SDL_UpdateWindowSurface. Do not call SDL_RenderPresent here.
        SDL_UpdateWindowSurface(window_);
    }

public:
    bool Init() {
        StartupLog("INIT: entered IDEApp::Init");
        int dirResult = mkdir("/data/IDE", 0777);
        StartupLog(dirResult == 0 ? "DIR: /data/IDE created" : "DIR: /data/IDE already exists or mkdir failed");
        int projectDirResult = mkdir("/data/IDE/projects", 0777);
        StartupLog(projectDirResult == 0 ? "DIR: projects created" : "DIR: projects already exists or mkdir failed");

        StartupLog("USER: initializing user service");
        OrbisUserServiceInitializeParams params{};
        params.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
        sceUserServiceInitialize(&params);
        if (sceUserServiceGetInitialUser(&userId_) < 0) userId_ = -1;
        if (userId_ >= 0) {
            if (!ps4KeyboardOpenDevice(userId_)) {
                status_ = "USB keyboard not detected; retrying";
                keyboardRetryAt_ = 0;
            } else {
                keyboardOpen_ = true;
            }
        }

        StartupLog("SDL: calling SDL_Init");
        if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS) != 0) {
            status_ = std::string("SDL init failed: ") + SDL_GetError();
            StartupLog(status_.c_str());
            return false;
        }
        StartupLog("SDL: SDL_Init succeeded");
        SDL_ShowCursor(SDL_ENABLE);
        StartupLog("WINDOW: creating 1920x1080 window");
        window_ = SDL_CreateWindow("IDE - PlayStation 4", SDL_WINDOWPOS_UNDEFINED,
                                   SDL_WINDOWPOS_UNDEFINED, SCREEN_W, SCREEN_H, 0);
        if (!window_) {
            status_ = std::string("SDL window failed: ") + SDL_GetError();
            StartupLog(status_.c_str());
            return false;
        }
        StartupLog("WINDOW: created; getting window surface");
        windowSurface_ = SDL_GetWindowSurface(window_);
        if (!windowSurface_) {
            status_ = std::string("SDL surface failed: ") + SDL_GetError();
            StartupLog(status_.c_str());
            return false;
        }
        StartupLog("RENDERER: creating software renderer");
        renderer_ = SDL_CreateSoftwareRenderer(windowSurface_);
        if (!renderer_) {
            status_ = std::string("SDL renderer failed: ") + SDL_GetError();
            StartupLog(status_.c_str());
            return false;
        }
        SDL_SetRenderDrawBlendMode(renderer_, SDL_BLENDMODE_BLEND);
        StartupLog("RENDERER: software renderer ready");

        StartupLog("FREETYPE: loading Orbis FreeType module");
        int ftModule = sceSysmoduleLoadModule(ORBIS_SYSMODULE_FREETYPE_OL);
        if (ftModule < 0) {
            status_ = "FreeType module failed to load";
            StartupLog(status_.c_str());
            return false;
        }
        StartupLog("FREETYPE: module loaded; initializing bundled font");
        if (!font_.Init(renderer_, "/app0/assets/fonts/font.ttf", 22)) {
            status_ = "Font initialization failed";
            StartupLog(status_.c_str());
            return false;
        }
        StartupLog("FONT: initialized successfully");

        std::string existing = ReadText(filePath_);
        if (!existing.empty()) lines_ = SplitLines(existing);

        StartupLog("PYTHON: configuring CPython 3.15.3");
        PyConfig config;
        PyConfig_InitPythonConfig(&config);
        config.parse_argv = 0;
        config.install_signal_handlers = 0;
        config.write_bytecode = 0;
        config.user_site_directory = 0;
        config.module_search_paths_set = 1;
        PyStatus pyStatus = PyConfig_SetString(&config, &config.program_name, L"/app0/IDE");
        if (!PyStatus_Exception(pyStatus))
            pyStatus = PyConfig_SetString(&config, &config.home, L"/app0/python");
        if (!PyStatus_Exception(pyStatus))
            pyStatus = PyWideStringList_Append(&config.module_search_paths, L"/app0/python/lib/python3.15");
        if (!PyStatus_Exception(pyStatus))
            pyStatus = Py_InitializeFromConfig(&config);

        if (!PyStatus_Exception(pyStatus)) {
            StartupLog("PYTHON: initialized successfully");
            pythonReady_ = true;
            PyRun_SimpleString("import sys; sys.dont_write_bytecode=True");
            status_ = keyboardOpen_ ? "SDL2 ready | CPython 3.15.3 ready" : "SDL2 ready | USB keyboard pending";
            output_ = {"SDL2 workspace initialized.", "CPython 3.15.3 initialized.", "Ctrl+S saves. F5 runs main.py."};
        } else {
            status_ = pyStatus.err_msg ? pyStatus.err_msg : "CPython initialization failed";
            StartupLog(status_.c_str());
            output_ = {status_};
        }
        PyConfig_Clear(&config);
        StartupLog("INIT: completed; entering application loop");
        return true;
    }
    void Loop() {
        SDL_StartTextInput();
        while (running_) {
            PushKeyboardEvents();
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) HandleEvent(ev);
            Draw();
            SDL_Delay(16);
        }
        SDL_StopTextInput();
        if (pythonReady_) Py_FinalizeEx();
        ps4KeyboardCloseDevice();
        SDL_DestroyRenderer(renderer_);
        SDL_DestroyWindow(window_);
        SDL_Quit();
    }
};

int main(int argc, char** argv) {
    (void)argc; (void)argv;
    setvbuf(stdout, nullptr, _IONBF, 0);
    mkdir("/data/IDE", 0777);
    FILE* initialLog = std::fopen("/data/IDE/startup.log", "wb");
    if (!initialLog) initialLog = std::fopen("/data/startup.log", "wb");
    if (initialLog) {
        std::fputs("IDE startup diagnostic log\n", initialLog);
        std::fflush(initialLog);
        std::fclose(initialLog);
    }
    StartupLog("MAIN: application entry point reached");
    IDEApp app;
    if (!app.Init()) {
        StartupLog("MAIN: Init returned false; application will exit");
        return 1;
    }
    app.Loop();
    StartupLog("MAIN: application loop exited normally");
    return 0;
}
