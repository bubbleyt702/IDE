#include <Python.h>
#include <orbis/libkernel.h>
#include <orbis/UserService.h>
#include "graphics.h"
#include "keyboard.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>
#include <sys/stat.h>

std::stringstream debugLogStream;

static constexpr int W = 1920, H = 1080;
static constexpr int KEY_LEFT = 80, KEY_RIGHT = 79, KEY_UP = 82, KEY_DOWN = 81;
static constexpr int KEY_RETURN = 40, KEY_ESCAPE = 41, KEY_BACKSPACE = 42;
static constexpr int KEY_TAB = 43, KEY_DELETE = 76, KEY_HOME = 74, KEY_END = 77;
static constexpr int KEY_F5 = 62, KEY_F6 = 63;

struct RGB { uint8_t r, g, b; };
static const RGB BG{22, 25, 32}, PANEL{29, 33, 42}, PANEL2{36, 41, 52};
static const RGB TEXT{220, 225, 235}, MUTED{139, 149, 166};
static const RGB ACCENT{65, 145, 220}, GREEN{95, 190, 135};
static const RGB LINE{48, 55, 68}, WHITE{245, 247, 250};

static Color C(RGB c) { return Color{c.r, c.g, c.b}; }

static void rect(Scene2D* s, int x, int y, int w, int h, RGB color) {
    s->DrawRectangle(x, y, w, h, C(color));
}
static void txt(Scene2D* s, FT_Face font, const std::string& value, int x, int y, RGB color = TEXT) {
    std::string safe = value;
    s->DrawText(const_cast<char*>(safe.c_str()), font, x, y, C(BG), C(color));
}
static std::vector<std::string> splitLines(const std::string& value) {
    std::vector<std::string> out;
    std::stringstream stream(value);
    std::string line;
    while (std::getline(stream, line)) out.push_back(line);
    if (out.empty()) out.emplace_back();
    if (!value.empty() && value.back() == '\n') out.emplace_back();
    return out;
}
static std::string joinLines(const std::vector<std::string>& lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i) {
        if (i) out.push_back('\n');
        out += lines[i];
    }
    return out;
}
static std::string readText(const char* path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) return {};
    std::ostringstream data;
    data << file.rdbuf();
    return data.str();
}
static bool writeText(const char* path, const std::string& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(data.data(), static_cast<std::streamsize>(data.size()));
    return file.good();
}

class IDEApp {
    Scene2D* scene_ = nullptr;
    FT_Face font_{};
    UsbKeyboard keyboard_;
    bool pythonReady_ = false;
    bool dirty_ = false;
    bool terminalVisible_ = true;
    int focus_ = 0; // 0 editor, 1 explorer, 2 output
    int cursorLine_ = 0, cursorCol_ = 0, scrollLine_ = 0;
    int selectedFile_ = 0;
    int frame_ = 0;
    bool previous_[256]{};
    std::vector<std::string> lines_{""};
    std::vector<std::string> output_{"Python runtime is starting..."};
    std::string status_ = "Starting IDE";
    const char* filePath_ = "/data/IDE/main.py";

    bool keyPressed(int key) {
        bool down = keyboard_.IsDown(static_cast<uint16_t>(key));
        bool edge = down && key >= 0 && key < 256 && !previous_[key];
        return edge;
    }
    void updateKeyHistory() {
        bool now[256]{};
        const auto& data = keyboard_.Data();
        for (int i = 0; i < data.nkeys && i < 32; ++i)
            if (data.keycodes[i] < 256) now[data.keycodes[i]] = true;
        std::memcpy(previous_, now, sizeof(previous_));
    }
    void save() {
        if (writeText(filePath_, joinLines(lines_))) {
            dirty_ = false;
            status_ = "Saved /data/IDE/main.py";
        } else status_ = "Save failed: /data/IDE/main.py";
    }
    void runPython() {
        if (!pythonReady_) { status_ = "CPython did not initialize"; return; }
        save();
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
        std::string result = readText("/data/IDE/output.txt");
        output_ = splitLines(result.empty() ? (rc == 0 ? "Program finished with no output." : "Python execution failed.") : result);
        status_ = (rc != 0 || result.find("Traceback") != std::string::npos) ? "Run finished with Python errors" : "Run completed";
        focus_ = 2;
    }
    void insertChar(char ch) {
        if (cursorLine_ < 0 || cursorLine_ >= static_cast<int>(lines_.size())) return;
        lines_[cursorLine_].insert(lines_[cursorLine_].begin() + cursorCol_, ch);
        ++cursorCol_;
        dirty_ = true;
    }
    void handleEditorKey(int key) {
        if (key == KEY_LEFT) {
            if (cursorCol_ > 0) --cursorCol_;
            else if (cursorLine_ > 0) { --cursorLine_; cursorCol_ = static_cast<int>(lines_[cursorLine_].size()); }
        } else if (key == KEY_RIGHT) {
            if (cursorCol_ < static_cast<int>(lines_[cursorLine_].size())) ++cursorCol_;
            else if (cursorLine_ + 1 < static_cast<int>(lines_.size())) { ++cursorLine_; cursorCol_ = 0; }
        } else if (key == KEY_UP) {
            if (cursorLine_ > 0) { --cursorLine_; cursorCol_ = std::min(cursorCol_, static_cast<int>(lines_[cursorLine_].size())); }
        } else if (key == KEY_DOWN) {
            if (cursorLine_ + 1 < static_cast<int>(lines_.size())) { ++cursorLine_; cursorCol_ = std::min(cursorCol_, static_cast<int>(lines_[cursorLine_].size())); }
        } else if (key == KEY_HOME) cursorCol_ = 0;
        else if (key == KEY_END) cursorCol_ = static_cast<int>(lines_[cursorLine_].size());
        else if (key == KEY_RETURN) {
            std::string tail = lines_[cursorLine_].substr(cursorCol_);
            lines_[cursorLine_].erase(cursorCol_);
            lines_.insert(lines_.begin() + cursorLine_ + 1, tail);
            ++cursorLine_; cursorCol_ = 0; dirty_ = true;
        } else if (key == KEY_BACKSPACE) {
            if (cursorCol_ > 0) { lines_[cursorLine_].erase(cursorCol_ - 1, 1); --cursorCol_; dirty_ = true; }
            else if (cursorLine_ > 0) {
                cursorCol_ = static_cast<int>(lines_[cursorLine_ - 1].size());
                lines_[cursorLine_ - 1] += lines_[cursorLine_];
                lines_.erase(lines_.begin() + cursorLine_);
                --cursorLine_; dirty_ = true;
            }
        } else if (key == KEY_DELETE) {
            if (cursorCol_ < static_cast<int>(lines_[cursorLine_].size())) { lines_[cursorLine_].erase(cursorCol_, 1); dirty_ = true; }
            else if (cursorLine_ + 1 < static_cast<int>(lines_.size())) {
                lines_[cursorLine_] += lines_[cursorLine_ + 1];
                lines_.erase(lines_.begin() + cursorLine_ + 1); dirty_ = true;
            }
        } else if (key == KEY_TAB) {
            for (int i = 0; i < 4; ++i) insertChar(' ');
        } else {
            int ch = keyboard_.KeyToChar(static_cast<uint16_t>(key));
            if (ch >= 32 && ch <= 126) insertChar(static_cast<char>(ch));
        }
    }
    void handleInput() {
        keyboard_.Poll();
        const auto& data = keyboard_.Data();
        bool ctrl = keyboard_.Ctrl();
        if (ctrl && keyPressed(22)) { save(); updateKeyHistory(); return; } // Ctrl+S
        if (ctrl && keyPressed(21)) { runPython(); updateKeyHistory(); return; } // Ctrl+R
        if (ctrl && keyPressed(17)) {
            lines_.assign(1, ""); cursorLine_ = cursorCol_ = 0; dirty_ = true;
            status_ = "New file buffer";
            updateKeyHistory(); return;
        }
        if (keyPressed(KEY_F5)) { runPython(); updateKeyHistory(); return; }
        if (keyPressed(KEY_F6)) { focus_ = (focus_ + 1) % 3; updateKeyHistory(); return; }
        if (keyPressed(KEY_ESCAPE)) { focus_ = 0; updateKeyHistory(); return; }

        if (focus_ == 0) {
            for (int i = 0; i < data.nkeys && i < 32; ++i) {
                int key = data.keycodes[i];
                if (key >= 0 && key < 256 && !previous_[key]) handleEditorKey(key);
            }
        } else if (focus_ == 1) {
            if (keyPressed(KEY_UP)) selectedFile_ = 0;
            if (keyPressed(KEY_DOWN)) selectedFile_ = 0;
            if (keyPressed(KEY_RETURN)) { focus_ = 0; status_ = "Opened main.py"; }
        }
        updateKeyHistory();
    }
    void draw() {
        rect(scene_, 0, 0, W, H, BG);
        rect(scene_, 0, 0, W, 58, PANEL);
        rect(scene_, 0, 58, 270, 970, PANEL);
        rect(scene_, 270, 58, 1650, 42, PANEL2);
        rect(scene_, 270, 100, 1650, 680, BG);
        rect(scene_, 0, 1028, W, 52, PANEL);
        rect(scene_, 0, 780, W, 248, PANEL);
        rect(scene_, 0, 780, W, 2, LINE);
        rect(scene_, 270, 58, 2, 970, LINE);
        rect(scene_, 270, 100, 1650, 1, LINE);
        rect(scene_, 0, 1028, W, 1, LINE);

        txt(scene_, font_, "IDE", 24, 38, WHITE);
        txt(scene_, font_, "File   Edit   View   Run   Terminal   Help", 120, 38, MUTED);
        txt(scene_, font_, "USB KEYBOARD", 1650, 38, GREEN);

        txt(scene_, font_, "EXPLORER", 22, 91, MUTED);
        txt(scene_, font_, "OPEN EDITORS", 22, 137, MUTED);
        rect(scene_, 12, 151, 246, 38, focus_ == 1 ? PANEL2 : PANEL);
        txt(scene_, font_, dirty_ ? "  main.py  *" : "  main.py", 26, 177, focus_ == 1 ? WHITE : TEXT);
        txt(scene_, font_, "IDE PROJECT", 22, 225, MUTED);
        txt(scene_, font_, "  > main.py", 26, 265, GREEN);
        txt(scene_, font_, "  > output.txt", 26, 303, MUTED);
        txt(scene_, font_, "  > python/", 26, 341, MUTED);
        txt(scene_, font_, "  > projects/", 26, 379, MUTED);
        txt(scene_, font_, "USB keyboard controls", 18, 900, MUTED);
        txt(scene_, font_, "F6  Change panel", 18, 934, MUTED);
        txt(scene_, font_, "Ctrl+S  Save file", 18, 968, MUTED);
        txt(scene_, font_, "F5  Run Python", 18, 1002, MUTED);

        txt(scene_, font_, dirty_ ? "main.py  *" : "main.py", 292, 87, WHITE);
        txt(scene_, font_, "Python", 430, 87, MUTED);
        if (focus_ == 0) rect(scene_, 270, 98, 100, 2, ACCENT);

        int visible = 24;
        if (cursorLine_ < scrollLine_) scrollLine_ = cursorLine_;
        if (cursorLine_ >= scrollLine_ + visible) scrollLine_ = cursorLine_ - visible + 1;
        for (int row = 0; row < visible && scrollLine_ + row < static_cast<int>(lines_.size()); ++row) {
            int lineNo = scrollLine_ + row;
            int y = 135 + row * 26;
            if (lineNo == cursorLine_) rect(scene_, 286, y - 19, 1615, 25, PANEL);
            txt(scene_, font_, std::to_string(lineNo + 1), 290, y, MUTED);
            txt(scene_, font_, lines_[lineNo], 345, y, TEXT);
            if (lineNo == cursorLine_) {
                int caretX = std::min(W - 2, std::max(0, 345 + cursorCol_ * 13));
                rect(scene_, caretX, y - 18, 2, 23, ACCENT);
            }
        }

        txt(scene_, font_, "OUTPUT", 22, 815, focus_ == 2 ? WHITE : MUTED);
        txt(scene_, font_, "TERMINAL / PYTHON OUTPUT", 150, 815, MUTED);
        for (int i = 0; i < 7 && i < static_cast<int>(output_.size()); ++i) {
            std::string line = output_[i];
            if (line.size() > 170) line.resize(170);
            txt(scene_, font_, line, 24, 852 + i * 27, i == 0 ? GREEN : TEXT);
        }
        txt(scene_, font_, status_, 22, 1062, WHITE);
        txt(scene_, font_, "Ln " + std::to_string(cursorLine_ + 1) + ", Col " + std::to_string(cursorCol_ + 1), 1650, 1062, MUTED);

        scene_->SubmitFlip(frame_);
        scene_->FrameWait(frame_);
        scene_->FrameBufferSwap();
        ++frame_;
    }
public:
    bool Init() {
        mkdir("/data/IDE", 0777);
        mkdir("/data/IDE/projects", 0777);
        scene_ = new Scene2D(W, H, 4);
        if (!scene_->Init(0x02000000, 2)) { status_ = "Display initialization failed"; return false; }
        if (!scene_->InitFont(&font_, "/app0/assets/fonts/font.ttf", 22)) { status_ = "Font initialization failed"; return false; }
        if (!keyboard_.Init()) { status_ = "USB keyboard not detected - connect it and restart IDE"; output_ = {status_}; }
        std::string existing = readText(filePath_);
        if (!existing.empty()) lines_ = splitLines(existing);
        PyConfig config;
        PyConfig_InitPythonConfig(&config);
        config.parse_argv = 0;
        config.install_signal_handlers = 0;
        config.write_bytecode = 0;
        config.user_site_directory = 0;
        config.module_search_paths_set = 1;
        PyStatus pyStatus = PyConfig_SetString(&config, &config.program_name, L"/app0/IDE");
        if (!PyStatus_Exception(pyStatus)) pyStatus = PyConfig_SetString(&config, &config.home, L"/app0/python");
        if (!PyStatus_Exception(pyStatus)) pyStatus = PyWideStringList_Append(&config.module_search_paths, L"/app0/python/lib/python3.15");
        if (!PyStatus_Exception(pyStatus)) pyStatus = Py_InitializeFromConfig(&config);
        if (!PyStatus_Exception(pyStatus)) {
            pythonReady_ = true;
            PyRun_SimpleString("import sys; sys.dont_write_bytecode=True");
            status_ = "CPython 3.15.3 ready";
            output_ = {"CPython 3.15.3 initialized.", "Ctrl+S saves main.py. F5 runs it."};
        } else {
            status_ = pyStatus.err_msg ? pyStatus.err_msg : "CPython initialization failed";
            output_ = {status_};
        }
        PyConfig_Clear(&config);
        return true;
    }
    void Loop() {
        for (;;) {
            handleInput();
            draw();
            sceKernelUsleep(16000);
        }
    }
};

int main() {
    setvbuf(stdout, nullptr, _IONBF, 0);
    IDEApp app;
    if (!app.Init()) {
        for (;;) sceKernelUsleep(1000000);
    }
    app.Loop();
    return 0;
}
