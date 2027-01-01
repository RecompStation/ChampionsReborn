#include "ps2/rta_aspect.hpp"
#include "ps2/rta_campaign.hpp"
#include "ps2/rta_comfort.hpp"
#include "ps2/rta_checkpoint.hpp"
#include "ps2/rta_seats.hpp"
#include "ps2/rta_room.hpp"
#include "ps2/rta_visual.hpp"
#include "ps2/rta_keys.hpp"
#include <fstream>
#include "window.hpp"
#include "big_stack_thread.hpp"
#include "stick_map.hpp"

#include "ps2/system.hpp"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
#include <shellapi.h>
#endif
#include <SDL.h>
#include "focus_audio.hpp"
#include <ctime>
#include <future>
#include <filesystem>
#include "menu_pointer.hpp"
#include <SDL_syswm.h>
#ifdef __APPLE__
#include <SDL_metal.h>
#include <mach/mach.h>
#endif
#ifndef _WIN32
#include <sys/resource.h>
#include <unistd.h>
#endif
#ifdef __linux__
#include <csignal>
#include <cerrno>
#include <cstring>
#include <sys/prctl.h>
#include <sys/syscall.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <functional>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <thread>
#include <vector>

#include "keymap.hpp"
#include "quickmenu.hpp"
#include "ps2/crash.hpp"
#include "ps2/hitch.hpp"
#include "ps2/os.hpp"
#include "ps2/fps.hpp"
#include "ps2/video.hpp"
#include "champions/platform.hpp"
#include "champions/room_simulation.hpp"
#include "ps2/rta_visual.hpp"
#include "stretch.hpp"
#ifdef PS2_GPU
#include "../runtime/src/gs/gpu/overlay.hpp"  // the quick menu's panel in the WebGPU present pass
#endif

namespace {

enum Button : std::uint16_t {
    kSelect = 1u << 0, kL3 = 1u << 1, kR3 = 1u << 2, kStart = 1u << 3,
    kUp = 1u << 4, kRight = 1u << 5, kDown = 1u << 6, kLeft = 1u << 7,
    kL2 = 1u << 8, kR2 = 1u << 9, kL1 = 1u << 10, kR1 = 1u << 11,
    kTriangle = 1u << 12, kCircle = 1u << 13, kCross = 1u << 14, kSquare = 1u << 15,
};

struct PadBinding {
    SDL_GameControllerButton button;
    std::uint16_t mask;
};

PadBinding kPadButtons[] = {
    {SDL_CONTROLLER_BUTTON_A, kCross},          {SDL_CONTROLLER_BUTTON_B, kCircle},
    {SDL_CONTROLLER_BUTTON_X, kSquare},         {SDL_CONTROLLER_BUTTON_Y, kTriangle},
    {SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kL1},  {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kR1},
    {SDL_CONTROLLER_BUTTON_LEFTSTICK, kL3},     {SDL_CONTROLLER_BUTTON_RIGHTSTICK, kR3},
    {SDL_CONTROLLER_BUTTON_BACK, kSelect},      {SDL_CONTROLLER_BUTTON_START, kStart},
    {SDL_CONTROLLER_BUTTON_DPAD_UP, kUp},       {SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown},
    {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft},   {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight},
};

SDL_Window *g_window = nullptr;
#ifdef __APPLE__
SDL_MetalView g_metal_view = nullptr;
#endif
SDL_Renderer *g_renderer = nullptr;
SDL_Texture *g_texture = nullptr;
SDL_AudioDeviceID g_audio = 0;
ps2sound::SoundPipe *g_pipe = nullptr;  // the game's sound: pushed by the emulation thread, played (and stretched) by the device thread, host/stretch.hpp
// the keyboard drives the first controller port along with the first game controller, a second one is player 2
SDL_GameController *g_pads[4] = {};
// SDL owns the physical devices. The game sees a compact list of logical seats.
constexpr int keyboardDevice = 4;
int seatDevice[4] = {0,1,2,3};
bool separateKeyboard = false;
SDL_GameController *seatPad(int port) {
    return seatDevice[port] == keyboardDevice ? nullptr : g_pads[seatDevice[port]];
}


// PS2_PAD_LOG=1 prints every change of what the two controller ports send to the game, and every rumble request
bool g_pad_log = false;
std::uint32_t g_tex_w = 0, g_tex_h = 0;
std::uint64_t g_last = 0;
std::vector<std::uint32_t> g_pixels;
bool g_gpu_present = false;

// Where the window thread is in its own loop ("asking the system for events", "drawing") and since when. Always on: two stores per
// step. The Linux watchdog prints it when no frame comes, so a window thread that is stuck in one call names the call (docs/linux.md,
// "The window freeze").
std::atomic<const char *> g_window_stage{nullptr};
std::atomic<std::int64_t> g_window_stage_since_ns{0};
void window_stage(const char *name) {
    g_window_stage_since_ns.store(ps2::hitch::now_ns(), std::memory_order_relaxed);
    g_window_stage.store(name, std::memory_order_release);
}

// --- keyboard and mouse (host/keymap.cpp, docs/keys.md) ---
//
// Which key works which button comes from keys.ini (written with the defaults on the first start, read again when the window
// gets the focus back after the file changed). The arrow keys are the D-pad only: they used to push the left stick as well, and
// a menu that reads both moved two entries for one press.
keymap::Config g_keys = keymap::defaults();
std::string g_keys_path;
std::filesystem::file_time_type g_keys_time{};
int g_mouse_sum_x = 0, g_mouse_sum_y = 0;  // mouse counts since the last sample (only while the mouse pushes a stick)
Uint32 g_mouse_sample = 0;
double g_mouse_vx = 0.0, g_mouse_vy = 0.0;  // counts per millisecond, smoothed
Uint32 g_wheel_up_until = 0, g_wheel_down_until = 0;
int g_last_dx = 0, g_last_dy = -1;  // the last direction the walk keys gave, for a roll without one

// The picture look (F2): how the picture is enlarged and smoothed for the window (display only, the game and the saved pictures do not
// change). The choice sits in keys.ini ('look = ...'); PS2_LOOK=0..5 or a look word overrides it for a run and is not written.
int g_look = keymap::kDefaultLook;
bool g_look_forced = false;
constexpr int kOverscanCount = 5;  // 0=off, 1=3%, 2=5%, 3=7%, 4=10%
int g_overscan = 0;

void apply_video_options() {
    ps2::set_video_options(static_cast<std::uint32_t>(g_look) | (static_cast<std::uint32_t>(g_overscan) << 8));
}

// The title shows the speed; for a few seconds after F9 a message is put in front of it.
std::string g_speed_title = "ps2-native-recomp";
std::string g_game_title;  // optional PS2_WINDOW_TITLE, supplied by the launcher
std::string g_notice_text;
const char *const kStartNotice = "F1 = menu";  // the title for the first 30 s
Uint32 g_notice_until = 0;
// A short tone mixed into the game's sound says that a key worked, which the title cannot do in full screen. 0 none, else the kind of
// the message (1 saved, 2 loaded, 3 report written, 4 trouble). PS2_NO_BEEP=1 turns it off.
std::atomic<int> g_beep_request{0};
bool g_beep_on = true;

// The quick menu (F1, the extra menu key of keys.ini (none by default), hold Select then press Start or the Guide button on a controller;
// host/quickmenu.cpp). While it is open the
// emulation thread waits at the end of its frame (on_vblank), so the game stands still and makes no sound, and the window thread keeps
// drawing the last picture with the panel over it. The game's controller ports get nothing while it is open, and after it a port gets
// nothing until its buttons are all let go (the Enter or Cross that chose "Resume" must not reach the game).
quickmenu::Menu g_menu;
host::MenuPointer menuPointer;
std::atomic<bool> g_menu_hold{false};
std::string g_key_note;  // the keys page's message line: what the last change did
bool g_menu_redraw = false;  // show the picture again: the panel changed while the game sends none
quickmenu::Picture g_menu_picture;
SDL_Texture *g_menu_texture = nullptr;  // the panel for the SDL renderer (PS2_SDL_RENDERER=1)
int g_menu_texture_w = 0, g_menu_texture_h = 0;
Uint32 g_menu_opened_ticks = 0;
bool g_block_input[4] = {};
int g_stick_step[4] = {};  // the left stick moving the highlight: -1 up, 1 down, 0 near the middle
// The inner resolution (PS2_SCALE): the one of this run, and the one keys.ini holds for the next start (the menu changes that one).
int g_scale_now = 1, g_scale_next = 1;
bool g_scale_locked = false;  // PS2_SCALE was set before the start: keys.ini does not count
// The filter of upscaled 2D art (PS2_SHARP_2D: 0 soft, 1 sharp, 2 sharpest), the same way: this run's and keys.ini's for the next start.
int g_sharp_now = 1, g_sharp_next = 1;
bool g_sharp_locked = false;
std::string g_note_text;  // not empty while the note is up
Uint32 g_note_until = 0;
std::string g_title_version;
const char* g_visual_hint=nullptr;
bool g_waiting_save = false;
bool g_waiting_rewards = false;
bool g_overlay_on = false;  // g_menu_picture is laid over the game's picture (the menu, or the note)
std::uint64_t g_script_extra = 0;  // the pad script's clock goes on while the menu is open (the game's frames stand still)

void refresh_title() {
#ifdef PS2_CHAMPIONS_WINDOW
    return;  // Keep the caption fixed, including during notices and network sessions.
#endif
    std::string title = g_speed_title;
    const auto events=ps2::room::nativeEvents.load();
    if(events){
        std::string mode="[Phase 3";
        if(events&1024)mode+=" Host events";
        if(events&2048)mode+=" Received";
        if(events&512)mode+=" Character mismatch";
        if(events&32)mode+=" Pads";
        if(events&64)mode+=" Inventory";
        if(events&128)mode+=" Shop";
        if(events&256)mode+=" Player";
        if(events&2)mode+=" NPC";
        if(events&4)mode+=" Dialogue";
        if(events&8)mode+=" Travel";
        if(events&16)mode+=" Fallback";
        title=mode+"] "+title;
    }
    using ps2::room::NativeStatus;
    switch(ps2::room::nativeStatus.load()){
        case NativeStatus::fallback: title = "[Custom saves] " + title; break;
        case NativeStatus::ready: title = "[Native save exit] " + title; break;
        case NativeStatus::applied: title = "[Native save exit applied] " + title; break;
        case NativeStatus::skipped: title = "[Save exit fallback] " + title; break;
        default: break;
    }
    if (!g_notice_text.empty()) title = g_notice_text + "   |   " + title;
    if (!g_game_title.empty()) title = g_game_title + "   |   " + title;
    auto& travel=ps2::campaign::kelethin;
    if(travel.selected && !travel.trips.empty()){
        auto here=travel.destination();
        title=(here?"[Visiting "+here->name:"[PgUp/PgDn to choose - "+travel.trips[travel.choice.load()].name)+"] "+title;
    }
    SDL_SetWindowTitle(g_window, title.c_str());
}

bool create_renderer() {
    g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_ACCELERATED);
    if (!g_renderer) g_renderer = SDL_CreateRenderer(g_window, -1, SDL_RENDERER_SOFTWARE);
    if (!g_renderer) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    return true;
}

#ifdef __APPLE__
void destroy_metal_view() {
    if (!g_metal_view) return;
    SDL_Metal_DestroyView(g_metal_view);
    g_metal_view = nullptr;
}
#endif

bool attach_gpu() {
    if (std::getenv("PS2_SDL_RENDERER")) return false;
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(g_window, &info)) return false;
    ps2::WindowTarget target;
    int w = 0, h = 0;
    SDL_GetWindowSizeInPixels(g_window, &w, &h);
    target.width = static_cast<std::uint32_t>(w);
    target.height = static_cast<std::uint32_t>(h);
    switch (info.subsystem) {
#if defined(__APPLE__) && defined(SDL_VIDEO_DRIVER_COCOA)
    case SDL_SYSWM_COCOA:
        g_metal_view = SDL_Metal_CreateView(g_window);
        if (!g_metal_view) return false;
        target.kind = ps2::WindowTarget::Metal;
        target.surface = SDL_Metal_GetLayer(g_metal_view);
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_X11)
    case SDL_SYSWM_X11:
        target.kind = ps2::WindowTarget::X11;
        target.display = info.info.x11.display;
        target.window = static_cast<std::uint64_t>(info.info.x11.window);
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_WAYLAND)
    case SDL_SYSWM_WAYLAND:
        target.kind = ps2::WindowTarget::Wayland;
        target.display = info.info.wl.display;
        target.surface = info.info.wl.surface;
        break;
#endif
#if defined(SDL_VIDEO_DRIVER_WINDOWS)
    case SDL_SYSWM_WINDOWS:
        target.kind = ps2::WindowTarget::Win32;
        target.display = info.info.win.hinstance;
        target.surface = info.info.win.window;
        break;
#endif
    default: return false;
    }
    const bool attached = ps2::attach_window(target);
#ifdef __APPLE__
    if (!attached) destroy_metal_view();
#endif
    return attached;
}

// A controller's stick, stretched from the pad's round gate to the console's square one (host/stick_map.hpp). An axis the keyboard
// or the mouse already pushed (not 0x80) is left alone; the keyboard's own diagonal is shorter on purpose (push_stick).
void stick(SDL_GameController *pad, SDL_GameControllerAxis ax, SDL_GameControllerAxis ay, std::uint8_t &x, std::uint8_t &y) {
    std::uint8_t px, py;
    stick_map::to_bytes(SDL_GameControllerGetAxis(pad, ax), SDL_GameControllerGetAxis(pad, ay), px, py);
    if (x == 0x80) x = px;
    if (y == 0x80) y = py;
}

void rumble(int port) {
    static double last_strong[4] = {};
    static bool last_weak[4] = {};
    static int last_strength[4] = {};
    static Uint32 sent[4] = {};
    SDL_GameController *pad = seatPad(port);
    if (!pad) return;
    // A latched PS2 command must not renew the SDL pulse indefinitely.
    // Require sustained silence after a fault, including across respawn.
    static Uint32 started[4]{},lastActive[4]{};
    static bool running[4]{},blocked[4]{};
    const Uint32 now = SDL_GetTicks();
    auto motors = ps2::pad_rumble(port);
    if(ps2::room::deadPads.load(std::memory_order_relaxed)&(1u<<port)){
        blocked[port]=true;
        lastActive[port]=now;
        motors=0;
    }else if(motors & 0xf001u){
        if(!running[port])started[port]=now;
        running[port]=true;
        lastActive[port]=now;
        if(now-started[port]>=2000)blocked[port]=true;
        if(blocked[port])motors=0;
    }else if(now-lastActive[port]>=250){
        running[port]=blocked[port]=false;
    }
    const double strong = (motors >> 8) < 16 ? 0.0 : std::sqrt((motors >> 8) / 255.0);
    const bool weak = motors & 1u;
    const int strength = ps2::comfort::vibration.load();
    if (strength == last_strength[port] && std::fabs(strong - last_strong[port]) <= 0.08 && weak == last_weak[port] &&
        (!strength || !(strong > 0.0 || weak) || now - sent[port] < 100)) return;
    if (g_pad_log && (strong != last_strong[port] || weak != last_weak[port]))
        std::fprintf(stderr, "[pad] frame %llu port %d rumble: large motor %u, small motor %s\n", static_cast<unsigned long long>(ps2::frames_run()), port + 1,
                     motors >> 8, weak ? "on" : "off");
    last_strong[port] = strong;
    last_weak[port] = weak;
    last_strength[port] = strength;
    sent[port] = now;
    const double amplitude = 65535.0 * strength / 100.0;
    SDL_GameControllerRumble(pad, static_cast<Uint16>(strong * amplitude), weak ? static_cast<Uint16>(amplitude) : 0,
                             strength && (strong > 0.0 || weak) ? 200 : 0);
}

// Track the physical controller independently of local seat assignments.
SDL_GameController *promptPad = nullptr;
SDL_GameController *activeSoloPad = nullptr;
bool cursorHiddenByPad = false;
void select_prompt_pad(SDL_GameController *pad) {
    promptPad = pad;
    bool xbox = false;
    if (pad) {
        auto type = SDL_GameControllerGetType(pad);
        const char *name = SDL_GameControllerName(pad);
        xbox = type == SDL_CONTROLLER_TYPE_XBOX360 || type == SDL_CONTROLLER_TYPE_XBOXONE ||
               ps2::prompts::steamDeckPad(SDL_GameControllerGetVendor(pad), SDL_GameControllerGetProduct(pad), name ? name : "");
    }
    ps2::prompts::xboxIcons = xbox;
}

const char *pad_kind(SDL_GameController *pad) {
    switch (SDL_GameControllerGetType(pad)) {
    case SDL_CONTROLLER_TYPE_XBOX360: return "Xbox 360";
    case SDL_CONTROLLER_TYPE_XBOXONE: return "Xbox One/Series";
    case SDL_CONTROLLER_TYPE_PS3: return "DualShock 3";
    case SDL_CONTROLLER_TYPE_PS4: return "DualShock 4";
    case SDL_CONTROLLER_TYPE_PS5: return "DualSense";
    case SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO: return "Switch Pro";
    case SDL_CONTROLLER_TYPE_VIRTUAL: return "virtual";
    default: return "generic";
    }
}

const char *or_unknown(const char *name) { return name ? name : "a controller"; }

// a new controller takes the first free port, the second one plugs in player 2
void open_pad(int device) {
    const SDL_JoystickID id = SDL_JoystickGetDeviceInstanceID(device);
    for (SDL_GameController *pad : g_pads)
        if (pad && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == id) return;
    for (int port = 0; port < 4; ++port)
        if (!g_pads[port]) {
            g_pads[port] = SDL_GameControllerOpen(device);
            if (g_pads[port]) std::fprintf(stderr, "[pad] %s (%s) in port %d\n", or_unknown(SDL_GameControllerName(g_pads[port])), pad_kind(g_pads[port]), port + 1);
            else std::fprintf(stderr, "[pad] cannot open controller %d: %s\n", device, SDL_GetError());
            if (!promptPad && g_pads[port]) select_prompt_pad(g_pads[port]);
            if (g_pad_log && g_pads[port]) {
                auto *pad = g_pads[port];
                char *mapping = SDL_GameControllerMapping(pad);
                std::fprintf(stderr, "[pad] port %d id %d vendor %04x product %04x mapping %s\n", port + 1,
                             int(id), SDL_GameControllerGetVendor(pad), SDL_GameControllerGetProduct(pad),
                             mapping ? mapping : "unavailable");
                SDL_free(mapping);
            }
            return;
        }
    std::fprintf(stderr, "[pad] %s is not used: all four controller slots are occupied\n", or_unknown(SDL_GameControllerNameForIndex(device)));
}

void close_pad(SDL_JoystickID id) {
    for (int port = 0; port < 4; ++port) {
        SDL_GameController *&pad = g_pads[port];
        if (!pad || SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) != id) continue;
        std::fprintf(stderr, "[pad] %s unplugged from port %d\n", or_unknown(SDL_GameControllerName(pad)), port + 1);
        ++ps2::comfort::resetInput;
        if (activeSoloPad == pad) {
            // Never touch emulated memory here. The game thread checks that this
            // is live, offline solo play at the native Start-button decision.
            if (seatPad(0) == pad && promptPad == pad && !ps2::prompts::keyboard && !g_menu.is_open() &&
                !ps2::pointer::snapshot().live(ps2::frames_run()))
                ps2::room::disconnectFrame = ps2::frames_run() + 1;
            activeSoloPad = nullptr;
        }
        if (promptPad == pad) {
            SDL_GameController *next = nullptr;
            for (auto *other : g_pads)
                if (other && other != pad) { next = other; break; }
            select_prompt_pad(next);
        }
        SDL_GameControllerClose(pad);
        pad = nullptr;
    }
}

// --- PS2_PAD_SCRIPT: virtual controllers, to test without hardware ---
//
// PS2_PAD_SCRIPT=<file> plugs in virtual game controllers (SDL's virtual joysticks, which go through the same game controller
// code as a real pad) and plays a sequence on them, one step per line, at a video frame of the game:
//   <frame> plug <n>                          plugs in virtual controller n (0 to 3)
//   <frame> unplug <n>                        pulls it out again
//   <frame> button <n> <name> <frames>        holds a button: a b x y back guide start leftstick rightstick leftshoulder
//                                             rightshoulder dpup dpdown dpleft dpright
//   <frame> axis <n> <name> <value> <frames>  holds a stick or a trigger: leftx lefty rightx righty from -32768 to 32767 (0 is
//                                             the middle, negative is left or up), lefttrigger righttrigger from 0 to 32767
// Lines starting with # are comments. Controller input then counts while the window is in the background too, so a test
// does not depend on which window has the focus.
struct Step {
    enum Kind { kPlug, kUnplug, kButton, kAxis };
    std::uint64_t frame = 0, frames = 0;
    Kind kind = kPlug;
    int pad = 0, control = 0, value = 0;
};

struct Hold {
    std::uint64_t until = 0;
    int pad = 0, control = 0;
    bool axis = false;
};

struct VirtualPad {
    SDL_Joystick *joystick = nullptr;
    Uint16 low = 0, high = 0;
};

std::vector<Step> g_script;
std::size_t g_next_step = 0;
std::vector<Hold> g_holds;
VirtualPad g_virtual[4];

int SDLCALL virtual_rumble(void *user, Uint16 low, Uint16 high) {
    const int n = static_cast<int>(reinterpret_cast<std::intptr_t>(user));
    VirtualPad &v = g_virtual[n];
    if (low != v.low || high != v.high)
        std::fprintf(stderr, "[pad] frame %llu virtual controller %d rumbles: low %u high %u\n", static_cast<unsigned long long>(ps2::frames_run()), n, low, high);
    v.low = low;
    v.high = high;
    return 0;
}

Sint16 raw_axis(int control, int value) {
    // the game controller layer maps a trigger's whole joystick range onto 0..32767, so a trigger at rest is the joystick minimum
    if (control == SDL_CONTROLLER_AXIS_TRIGGERLEFT || control == SDL_CONTROLLER_AXIS_TRIGGERRIGHT)
        return static_cast<Sint16>(std::clamp(value * 2 - 32768, -32768, 32767));
    return static_cast<Sint16>(std::clamp(value, -32768, 32767));
}

void load_pad_script(const std::string &path) {
    std::FILE *f = ps2::os::open(path, "r");
    if (!f) {
        std::fprintf(stderr, "[pad] cannot read %s\n", path.c_str());
        return;
    }
    char line[256];
    int number = 0;
    while (std::fgets(line, sizeof line, f)) {
        ++number;
        char what[32] = {}, name[32] = {};
        unsigned long long frame = 0, frames = 0;
        int pad = 0, value = 0;
        if (line[0] == '#') continue;
        const int fields = std::sscanf(line, "%llu %31s %d %31s", &frame, what, &pad, name);
        if (fields <= 0) continue;
        Step step;
        step.frame = frame;
        step.pad = pad;
        const std::string w = what;
        bool ok = fields >= 3 && pad >= 0 && pad < 4;
        if (ok && (w == "plug" || w == "unplug")) step.kind = w == "plug" ? Step::kPlug : Step::kUnplug;
        else if (ok && w == "button" && std::sscanf(line, "%*u %*s %*d %*s %llu", &frames) == 1) {
            step.kind = Step::kButton;
            step.control = SDL_GameControllerGetButtonFromString(name);
            ok = step.control != SDL_CONTROLLER_BUTTON_INVALID;
        } else if (ok && w == "axis" && std::sscanf(line, "%*u %*s %*d %*s %d %llu", &value, &frames) == 2) {
            step.kind = Step::kAxis;
            step.control = SDL_GameControllerGetAxisFromString(name);
            step.value = value;
            ok = step.control != SDL_CONTROLLER_AXIS_INVALID;
        } else ok = false;
        if (!ok) {
            std::fprintf(stderr, "[pad] %s line %d is not a step: %s", path.c_str(), number, line);
            continue;
        }
        step.frames = frames;
        g_script.push_back(step);
    }
    std::fclose(f);
    std::stable_sort(g_script.begin(), g_script.end(), [](const Step &a, const Step &b) { return a.frame < b.frame; });
    std::fprintf(stderr, "[pad] playing %zu steps from %s on virtual controllers\n", g_script.size(), path.c_str());
}

void plug_virtual(int n, bool on) {
    VirtualPad &v = g_virtual[n];
    if (on == (v.joystick != nullptr)) return;
    if (!on) {
        const SDL_JoystickID id = SDL_JoystickInstanceID(v.joystick);
        SDL_JoystickClose(v.joystick);
        v.joystick = nullptr;
        for (int i = 0; i < SDL_NumJoysticks(); ++i)
            if (SDL_JoystickGetDeviceInstanceID(i) == id) {
                SDL_JoystickDetachVirtual(i);
                break;
            }
        return;
    }
    static const char *const kNames[4] = {"ps2run virtual controller 0", "ps2run virtual controller 1", "ps2run virtual controller 2",
                                          "ps2run virtual controller 3"};
    SDL_VirtualJoystickDesc desc;
    SDL_zero(desc);
    desc.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    desc.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    desc.naxes = SDL_CONTROLLER_AXIS_MAX;
    desc.nbuttons = SDL_CONTROLLER_BUTTON_DPAD_RIGHT + 1;
    desc.name = kNames[n];
    desc.userdata = reinterpret_cast<void *>(static_cast<std::intptr_t>(n));
    desc.Rumble = virtual_rumble;
    const int device = SDL_JoystickAttachVirtualEx(&desc);
    v.joystick = device >= 0 ? SDL_JoystickOpen(device) : nullptr;
    if (!v.joystick) {
        std::fprintf(stderr, "[pad] cannot attach virtual controller %d: %s\n", n, SDL_GetError());
        return;
    }
    SDL_JoystickSetVirtualAxis(v.joystick, SDL_CONTROLLER_AXIS_TRIGGERLEFT, SDL_JOYSTICK_AXIS_MIN);
    SDL_JoystickSetVirtualAxis(v.joystick, SDL_CONTROLLER_AXIS_TRIGGERRIGHT, SDL_JOYSTICK_AXIS_MIN);
}

// runs before SDL reads its events, which apply the values set here (and bring the plug and unplug events)
void play_pad_script() {
    static Uint32 last_ticks = SDL_GetTicks(), menu_ms = 0;
    const Uint32 ticks = SDL_GetTicks();
    if (g_menu.is_open()) {
        menu_ms += ticks - last_ticks;
        g_script_extra += menu_ms / 17;  // about one frame of the script per 1/60 s while the game waits
        menu_ms %= 17;
    }
    last_ticks = ticks;
    const std::uint64_t now = ps2::frames_run() + g_script_extra;
    for (auto h = g_holds.begin(); h != g_holds.end();) {
        if (now < h->until) {
            ++h;
            continue;
        }
        if (SDL_Joystick *j = g_virtual[h->pad].joystick) {
            if (h->axis) SDL_JoystickSetVirtualAxis(j, h->control, raw_axis(h->control, 0));
            else SDL_JoystickSetVirtualButton(j, h->control, SDL_RELEASED);
        }
        h = g_holds.erase(h);
    }
    for (; g_next_step < g_script.size() && g_script[g_next_step].frame <= now; ++g_next_step) {
        const Step &s = g_script[g_next_step];
        if (s.kind == Step::kPlug || s.kind == Step::kUnplug) {
            plug_virtual(s.pad, s.kind == Step::kPlug);
            continue;
        }
        SDL_Joystick *j = g_virtual[s.pad].joystick;
        if (!j) {
            std::fprintf(stderr, "[pad] frame %llu: virtual controller %d is not plugged in\n", static_cast<unsigned long long>(now), s.pad);
            continue;
        }
        if (s.kind == Step::kAxis) SDL_JoystickSetVirtualAxis(j, s.control, raw_axis(s.control, s.value));
        else SDL_JoystickSetVirtualButton(j, s.control, SDL_PRESSED);
        g_holds.push_back(Hold{now + s.frames, s.pad, s.control, s.kind == Step::kAxis});
    }
}

// --- the key file and the key card ---

void apply_mouse_mode() {
    // a mouse that pushes a stick needs the pointer locked in the window, else it runs into the window's edge
    const bool want = g_window && g_keys.mouse_stick != 0 && !menuPointer.active && !g_menu.is_open() && (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
    if ((SDL_GetRelativeMouseMode() == SDL_TRUE) != want) SDL_SetRelativeMouseMode(want ? SDL_TRUE : SDL_FALSE);
    g_mouse_sum_x = g_mouse_sum_y = 0;
    g_mouse_vx = g_mouse_vy = 0.0;
}

void remember_keys_time() {
    std::error_code error;
    const auto t = std::filesystem::last_write_time(ps2::os::path(g_keys_path), error);
    if (!error) g_keys_time = t;
}

// Reads keys.ini; writes it with the defaults when it is missing. A line that cannot be read is logged and ignored.
std::string prompt_key(int input) {
    switch(input){
    case keymap::kMouseLeft:return "LMB";
    case keymap::kMouseRight:return "RMB";
    case keymap::kMouseMiddle:return "MMB";
    case keymap::kMouseX1:return "M4";
    case keymap::kMouseX2:return "M5";
    case keymap::kWheelUp:return "WU";
    case keymap::kWheelDown:return "WD";
    case SDL_SCANCODE_SPACE:return "SPC";
    case SDL_SCANCODE_RETURN:return "ENT";
    case SDL_SCANCODE_LSHIFT:return "LSH";
    case SDL_SCANCODE_RSHIFT:return "RSH";
    case SDL_SCANCODE_LCTRL:return "LCT";
    case SDL_SCANCODE_RCTRL:return "RCT";
    case SDL_SCANCODE_LALT:return "LAT";
    case SDL_SCANCODE_RALT:return "RAT";
    case SDL_SCANCODE_LEFT:return "LFT";
    case SDL_SCANCODE_RIGHT:return "RGT";
    case SDL_SCANCODE_DOWN:return "DN";
    case SDL_SCANCODE_BACKSPACE:return "BSP";
    case SDL_SCANCODE_PAGEUP:return "PGU";
    case SDL_SCANCODE_PAGEDOWN:return "PGD";
    case SDL_SCANCODE_KP_ENTER:return "NEN";
    case SDL_SCANCODE_KP_PERIOD:return "N.";
    case SDL_SCANCODE_KP_COMMA:return "N,";
    case SDL_SCANCODE_NUMLOCKCLEAR:return "NUM";
    case SDL_SCANCODE_PRINTSCREEN:return "PRT";
    case SDL_SCANCODE_LGUI:return "LWN";
    case SDL_SCANCODE_RGUI:return "RWN";
    case SDL_SCANCODE_NONUSBACKSLASH:return "ISO";
    case SDL_SCANCODE_NONUSHASH:return "#";
    case SDL_SCANCODE_CAPSLOCK:return "CAP";
    case SDL_SCANCODE_SCROLLLOCK:return "SCR";
    case SDL_SCANCODE_PAUSE:return "PAU";
    case SDL_SCANCODE_INSERT:return "INS";
    case SDL_SCANCODE_DELETE:return "DEL";
    case SDL_SCANCODE_HOME:return "HOM";
    case SDL_SCANCODE_APPLICATION:return "APP";
    default:{
        auto name=keymap::input_name(input);
        if(name.starts_with("Keypad ") && name.size()<=9)return "N"+name.substr(7);
        // Distinguish unnamed keys and extended keypad keys in three characters.
        if(name.starts_with("key ") || name.starts_with("Keypad "))return std::to_string(input);
        return name;
    }
    }
}

void publish_prompt_keys(){
    // Match the disc font order in rta_glyphs.py, independent of pad remaps.
    constexpr int actions[]={keymap::Circle,keymap::Triangle,keymap::Square,keymap::Cross,
        keymap::L1,keymap::L2,keymap::R1,keymap::R2,keymap::R3,keymap::L3};
    bool changed=false;
    for(unsigned i=0;i<10;++i){
        const auto &keys=g_keys.inputs[actions[i]];
        unsigned label=ps2::prompts::pack(keys.empty()?"-":prompt_key(keys.front()));
        changed|=ps2::prompts::labels[i].exchange(label)!=label;
    }
    if(changed)++ps2::prompts::revision;
}

bool read_key_file(const std::string& path, std::string& text) {
    if (std::FILE *f = ps2::os::open(path, "rb")) {
        char buffer[4096];
        std::size_t n;
        while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) text.append(buffer, n);
        std::fclose(f);
        return true;
    }
    return false;
}

void load_keys() {
    std::string text;
    const bool have = read_key_file(g_keys_path, text);
    if (!have) {
        if (std::FILE *out = ps2::os::open(g_keys_path, "w")) {
            const std::string defaults = keymap::default_file_text();
            std::fwrite(defaults.data(), 1, defaults.size(), out);
            std::fclose(out);
            std::fprintf(stderr, "[keys] wrote %s with the default keys\n", g_keys_path.c_str());
        } else {
            std::fprintf(stderr, "[keys] cannot write %s: the default keys are used and cannot be changed\n", g_keys_path.c_str());
        }
    }
    keymap::Config config = keymap::defaults();
    std::vector<std::string> problems;
    if (have) keymap::parse(text, config, problems);
    for (const std::string &p : problems) std::fprintf(stderr, "[keys] %s, %s\n", g_keys_path.c_str(), p.c_str());
    g_keys = config;
    publish_prompt_keys();
    if (!g_look_forced && config.look >= 0) g_look = config.look;
    g_keys.look = g_look;
    apply_video_options();
    remember_keys_time();
    std::fprintf(stderr, "[keys] %s: %s%zu problem%s; mouse stick %s\n", g_keys_path.c_str(), have ? "read, " : "defaults, ", problems.size(),
                 problems.size() == 1 ? "" : "s", g_keys.mouse_stick == 0 ? "off" : g_keys.mouse_stick == 1 ? "left" : "right");
    apply_mouse_mode();
}

// when the window gets the focus back, and when the key card opens: pick up changes the player made to keys.ini
void reload_keys_if_changed() {
    if (g_keys_path.empty()) return;
    std::error_code error;
    const auto t = std::filesystem::last_write_time(ps2::os::path(g_keys_path), error);
    if (error || t != g_keys_time) load_keys();  // missing: written again with the defaults
}

#ifdef _WIN32
void edit_keys_file() {
    const std::wstring path = ps2::os::path(g_keys_path).wstring();
    if (reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32)
        ShellExecuteW(nullptr, L"open", L"notepad.exe", (L"\"" + path + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
}
#endif

// F1 (or the help key, H by default): the key card. A message box of the system.
//
// Windows and macOS: the box blocks the window thread while it is open (Windows keeps answering the window's messages inside the box;
// the game holds: the picture stands, the sound goes quiet, and it goes on where it was when the box closes).
//
// Everywhere else (Linux, the BSDs): the box runs on a thread of its own and the game keeps running behind it. SDL's box there is a
// separate program (zenity) or a window of the compositor, and the window thread must never wait for it: a box that is hidden by the
// compositor, opened on another workspace, or simply not noticed stopped the whole game for as long as it stood (the window thread
// answers the compositor, draws the pictures and takes the emulation's frames; GTA III froze 14 s that way on 2026-10-29,
// docs/linux.md "The window freeze"). The answer is taken in poll(), on the window thread.
#if !defined(_WIN32) && !defined(__APPLE__)
#define PS2_KEY_CARD_ON_A_THREAD 1
#endif

enum KeyCardChoice { kCardClose, kCardEdit };

struct KeyCard {
    std::string text;
    std::atomic<int> state{0};  // 0 no box, 1 the box is open (its thread is in SDL_ShowMessageBox), 2 closed, the answer waits in poll()
    std::atomic<int> chosen{kCardClose};
    std::atomic<bool> failed{false};
    ps2::hitch::Clock::time_point opened{};
};
// never destroyed: a box that is still open when the program ends must not meet a destroyed object
KeyCard &g_card = *new KeyCard;
Uint32 g_focus_gained_ticks = 0;  // when the window last got the keyboard focus, for the log line when the card opens


// what happens after the box: the cursor back, the mouse mode again, the button that was chosen
void key_card_answer(int chosen) {
    SDL_ShowCursor(g_menu.is_open() && !cursorHiddenByPad ? SDL_ENABLE : SDL_DISABLE);
    apply_mouse_mode();
#ifdef _WIN32
    if (chosen == kCardEdit) edit_keys_file();
#endif
}

// the window thread, once per pass of poll(): the box on its thread has closed
void take_key_card_answer() {
#ifdef PS2_KEY_CARD_ON_A_THREAD
    if (g_card.state.load(std::memory_order_acquire) != 2) return;
    const double seconds = ps2::hitch::ms_since(g_card.opened) / 1000.0;
    if (!g_card.failed.load()) std::fprintf(stderr, "[keys] the key card was closed after %.1f s (the game ran on behind it)\n", seconds);
    const int chosen = g_card.chosen.load();
    g_card.state.store(0, std::memory_order_release);
    key_card_answer(chosen);
#endif
}

// why: the name of the key that opened it, for the log (how a card opens that nobody meant to open is the question this answers)
void show_key_card(const char *why) {
#ifdef PS2_KEY_CARD_ON_A_THREAD
    if (g_card.state.load(std::memory_order_acquire) != 0) return;  // one box at a time
#endif
    reload_keys_if_changed();
    g_card.text = keymap::card_text(g_keys);
    if (!g_keys_path.empty())
        g_card.text += "\nTo change keys, edit this file (the game reads it again when you come back):\n" + g_keys_path + "\n";
    if (g_notice_text == kStartNotice) {
        g_notice_text.clear();
        refresh_title();
    }
    const Uint32 since_focus = SDL_GetTicks() - g_focus_gained_ticks;
    std::fprintf(stderr, "[keys] the key card opens (%s; the window got the keyboard focus %s)\n", why,
                 g_focus_gained_ticks && since_focus < 3000 ? (std::to_string(since_focus) + " ms before").c_str() : "more than 3 s before or never");
    SDL_SetRelativeMouseMode(SDL_FALSE);  // the box needs the pointer
    SDL_ShowCursor(SDL_ENABLE);
    g_card.opened = ps2::hitch::Clock::now();
#ifdef PS2_KEY_CARD_ON_A_THREAD
    g_card.failed.store(false);
    g_card.chosen.store(kCardClose);
    g_card.state.store(1, std::memory_order_release);
    std::thread([] {
        SDL_MessageBoxButtonData buttons[] = {
            {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, kCardClose, "Close"},
        };
        SDL_MessageBoxData box{};
        box.flags = SDL_MESSAGEBOX_INFORMATION;
        box.window = nullptr;  // the box is not tied to the game window, whose thread is not the one that waits for it
        box.title = "Controls";
        box.message = g_card.text.c_str();
        box.numbuttons = static_cast<int>(std::size(buttons));
        box.buttons = buttons;
        int chosen = kCardClose;
        if (SDL_ShowMessageBox(&box, &chosen) != 0) {
            std::fprintf(stderr, "[keys] cannot show the key card: %s\n", SDL_GetError());
            g_card.failed.store(true);
            chosen = kCardClose;
        }
        g_card.chosen.store(chosen);
        g_card.state.store(2, std::memory_order_release);
    }).detach();
#else
    SDL_MessageBoxButtonData buttons[] = {
        {SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT | SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, kCardClose, "Close"},
#ifdef _WIN32
        {0, kCardEdit, "Edit keys.ini"},
#endif
    };
    SDL_MessageBoxData box{};
    box.flags = SDL_MESSAGEBOX_INFORMATION;
    box.window = g_window;
    box.title = "Controls";
    box.message = g_card.text.c_str();
    box.numbuttons = static_cast<int>(std::size(buttons));
    box.buttons = buttons;
    int chosen = kCardClose;
    if (SDL_ShowMessageBox(&box, &chosen) != 0) {
        std::fprintf(stderr, "[keys] cannot show the key card: %s\n", SDL_GetError());
        chosen = kCardClose;
    }
    key_card_answer(chosen);
#endif
}

// A stick pushed by keys: all the way in a direction; two keys make a diagonal that is as far from the middle as a straight push
// (not 1.4 times as far, which the game would take as a push past the stick's circle).
void push_stick(int dx, int dy, std::uint8_t &x, std::uint8_t &y) {
    const bool diagonal = dx != 0 && dy != 0;
    if (dx) x = diagonal ? static_cast<std::uint8_t>(0x80 + dx * 90) : (dx < 0 ? 0x00 : 0xFF);
    if (dy) y = diagonal ? static_cast<std::uint8_t>(0x80 + dy * 90) : (dy < 0 ? 0x00 : 0xFF);
}

// the mouse as a stick: how fast it moves, sampled every 16 ms (the window thread runs more often than the game's frames)
void mouse_stick_value(std::uint8_t &x, std::uint8_t &y) {
    const Uint32 now = SDL_GetTicks();
    const Uint32 dt = now - g_mouse_sample;
    if (dt >= 16) {
        g_mouse_vx = g_mouse_vx * 0.5 + 0.5 * g_mouse_sum_x / dt;
        g_mouse_vy = g_mouse_vy * 0.5 + 0.5 * g_mouse_sum_y / dt;
        g_mouse_sum_x = g_mouse_sum_y = 0;
        g_mouse_sample = now;
    }
    const auto level = [&](double v) {
        double d = v * 60.0 * g_keys.mouse_speed;
        // past the game's own dead zone at once, so slow mouse moves still turn the camera
        if (std::abs(d) > 2.0) d += std::copysign(g_keys.mouse_deadzone * 127.0, d);
        return static_cast<std::uint8_t>(std::clamp(128.0 + d, 0.0, 255.0));
    };
    x = level(g_keys.mouse_invert & 1 ? -g_mouse_vx : g_mouse_vx);
    y = level(g_keys.mouse_invert & 2 ? -g_mouse_vy : g_mouse_vy);
}

// A key held when the editor closes must not become a gameplay button.
void set_notice(const std::string &text);
static bool textHeld[SDL_NUM_SCANCODES]{};
static bool chatting=false;
static std::string chatDraft;
static quickmenu::ChatWindow chatWindow;
static std::vector<std::string> sentChat;
static std::string savedDraft;
static size_t recallIndex=0;
static unsigned draftSession=0;
int mouse_input(Uint8 button);
static SDL_Scancode openingKey=SDL_SCANCODE_UNKNOWN;
static void begin_chat(){
    recallIndex=sentChat.size();
    savedDraft.clear();
    chatWindow.offset=0;
    draftSession=ps2::room::onlineChat.session.load();
    ++ps2::comfort::resetInput;
    chatting=true;
    openingKey=SDL_SCANCODE_UNKNOWN;
    const auto *keys=SDL_GetKeyboardState(nullptr);
    for(int i=0;i<SDL_NUM_SCANCODES;++i)if(keys[i])textHeld[i]=true;
    SDL_StartTextInput();
}
static void cancel_chat(){
    chatting=false;
    chatWindow.offset=0;
    chatDraft.clear();
}
static bool can_chat(){
    using namespace ps2::room;
    return onlineChat.available && !enteringAddress && !enteringCode && naming<0 && !waitingForSave;
}
static bool text_event(const SDL_Event &e){
    using namespace ps2::room;
    if(e.type==SDL_KEYUP)textHeld[e.key.keysym.scancode]=false;
    if(e.type==SDL_WINDOWEVENT && e.window.event==SDL_WINDOWEVENT_FOCUS_LOST && e.window.windowID==SDL_GetWindowID(g_window)){
        cancel_chat();
        std::memset(textHeld,0,sizeof(textHeld));
    }
    if(editingProfile){
        if(e.type==SDL_TEXTINPUT){
            for(unsigned char ch:std::string(e.text.text))if(profileChar(ch))profileKeys.push(ch);
            return true;
        }
        if(e.type==SDL_KEYDOWN){
            auto key=e.key.keysym.scancode;
            textHeld[key]=true;
            if(key==SDL_SCANCODE_BACKSPACE)profileKeys.push(8);
            else if(!e.key.repeat && key==SDL_SCANCODE_ESCAPE)profileKeys.push(27);
            else if(!e.key.repeat && (key==SDL_SCANCODE_RETURN || key==SDL_SCANCODE_KP_ENTER))profileKeys.push(13);
            return true;
        }
    }
    if(!chatting && can_chat()){
        int input=0;
        if(e.type==SDL_KEYDOWN && !e.key.repeat)input=e.key.keysym.scancode;
        else if(e.type==SDL_MOUSEBUTTONDOWN)input=mouse_input(e.button.button);
        else if(e.type==SDL_MOUSEWHEEL)input=e.wheel.y>0?keymap::kWheelUp:e.wheel.y<0?keymap::kWheelDown:0;
        const auto &bindings=g_keys.inputs[keymap::Chat];
        if(input && std::find(bindings.begin(),bindings.end(),input)!=bindings.end()){
            begin_chat();
            if(e.type==SDL_KEYDOWN){
                textHeld[input]=true;
                openingKey=e.key.keysym.scancode;
            }
            return true;
        }
    }
    if(chatting){
        if(e.type==SDL_MOUSEWHEEL){
            chatWindow.scroll(e.wheel.direction==SDL_MOUSEWHEEL_FLIPPED?-e.wheel.y:e.wheel.y);
            return true;
        }
        if(e.type==SDL_CONTROLLERBUTTONDOWN &&
           (e.cbutton.button==SDL_CONTROLLER_BUTTON_DPAD_UP || e.cbutton.button==SDL_CONTROLLER_BUTTON_DPAD_DOWN)){
            chatWindow.scroll(e.cbutton.button==SDL_CONTROLLER_BUTTON_DPAD_UP?1:-1);
            return true;
        }
        // A printable shortcut generates a text event as well as a key press.
        if(openingKey!=SDL_SCANCODE_UNKNOWN){
            if(e.type==SDL_TEXTINPUT)return true;
            if((e.type==SDL_KEYUP && e.key.keysym.scancode==openingKey) ||
               (e.type==SDL_KEYDOWN && e.key.keysym.scancode!=openingKey))openingKey=SDL_SCANCODE_UNKNOWN;
        }
        if(e.type==SDL_TEXTINPUT){
            for(unsigned char c:std::string(e.text.text))
                if(OnlineChat::allowed(c) && chatDraft.size()<OnlineChat::limit)chatDraft+=char(c);
            return true;
        }
        if(e.type==SDL_KEYDOWN){
            auto sc=e.key.keysym.scancode;
            textHeld[sc]=true;
            if(sc==SDL_SCANCODE_PAGEUP || sc==SDL_SCANCODE_PAGEDOWN)
                chatWindow.scroll(sc==SDL_SCANCODE_PAGEUP?4:-4);
            if(sc==SDL_SCANCODE_HOME)chatWindow.scroll(quickmenu::ChatWindow::capacity);
            if(sc==SDL_SCANCODE_END)chatWindow.offset=0;
            if(sc==SDL_SCANCODE_UP && recallIndex){
                if(recallIndex==sentChat.size())savedDraft=chatDraft;
                chatDraft=sentChat[--recallIndex];
            }
            if(sc==SDL_SCANCODE_DOWN && recallIndex<sentChat.size()){
                ++recallIndex;
                chatDraft=recallIndex==sentChat.size()?savedDraft:sentChat[recallIndex];
            }
            if(sc==SDL_SCANCODE_BACKSPACE && !chatDraft.empty())chatDraft.pop_back();
            if(!e.key.repeat && sc==SDL_SCANCODE_ESCAPE)cancel_chat();
            if(!e.key.repeat && (sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER)){
                if(can_chat() && onlineChat.submit(chatDraft,draftSession)){
                    if(sentChat.size()>=quickmenu::ChatWindow::capacity)sentChat.erase(sentChat.begin());
                    sentChat.push_back(chatDraft);
                    cancel_chat();
                }
            }
            return true;
        }
        if(e.type==SDL_KEYUP || e.type==SDL_TEXTEDITING)return true;
    }
    if(e.type==SDL_KEYDOWN && e.key.repeat && textHeld[e.key.keysym.scancode])return true;
    const bool code=enteringCode;
    if(!code && naming<0)return false;
    auto &queue=code?codeKeys:nameKeys;
    if(e.type==SDL_TEXTINPUT){
        for(unsigned char c:std::string(e.text.text))
            if(code?(c>='0' && c<='9'):nameChar(c))queue.push(c);
        return true;
    }
    if(e.type!=SDL_KEYDOWN)return false;
    auto sc=e.key.keysym.scancode;
    if(sc==SDL_SCANCODE_BACKSPACE)queue.push(8);
    else if(sc==SDL_SCANCODE_RETURN || sc==SDL_SCANCODE_KP_ENTER){
        if(!e.key.repeat)queue.push(13);
    }else if(code && sc==SDL_SCANCODE_V && (e.key.keysym.mod & KMOD_CTRL)){
        if(!e.key.repeat){
            char *text=SDL_GetClipboardText();
            unsigned value=0;char extra;
            if(text && std::sscanf(text,"%8u %c",&value,&extra)==1 && validCode(value))
                queue.push(value);
            else set_notice("Copy a four-digit room code first");
            SDL_free(text);
        }
    }else if(!((e.key.keysym.sym>=32 && e.key.keysym.sym<=126) ||
                (sc>=SDL_SCANCODE_KP_1 && sc<=SDL_SCANCODE_KP_PERIOD) ||
                sc==SDL_SCANCODE_LSHIFT || sc==SDL_SCANCODE_RSHIFT))return false;
    textHeld[sc]=true;
    return true;
}

// the keyboard and the mouse as the first controller
unsigned read_keyboard(std::uint16_t &pressed, std::uint8_t &lx, std::uint8_t &ly, std::uint8_t &rx, std::uint8_t &ry) {
    static const std::uint16_t kDpad[] = {kUp, kDown, kLeft, kRight};
    const Uint8 *keys = SDL_GetKeyboardState(nullptr);
    // mouse buttons only count while the window is the one in front (a click on another window is not for the game)
    const bool focus = !g_window || (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
    const Uint32 mouse = menuPointer.mask(focus ? SDL_GetMouseState(nullptr, nullptr) : 0);
    const Uint32 now = SDL_GetTicks();
    const auto down = [&](int input) {
        // Shift modifies wheel input in lists, and normally maps to L1.
        if(menuPointer.active && (input==SDL_SCANCODE_LSHIFT || input==SDL_SCANCODE_RSHIFT))return false;
        switch (input) {
        case keymap::kMouseLeft: return (mouse & SDL_BUTTON_LMASK) != 0;
        case keymap::kMouseMiddle: return (mouse & SDL_BUTTON_MMASK) != 0;
        case keymap::kMouseRight: return (mouse & SDL_BUTTON_RMASK) != 0;
        case keymap::kMouseX1: return (mouse & SDL_BUTTON_X1MASK) != 0;
        case keymap::kMouseX2: return (mouse & SDL_BUTTON_X2MASK) != 0;
        case keymap::kWheelUp: return static_cast<Sint32>(g_wheel_up_until - now) > 0;
        case keymap::kWheelDown: return static_cast<Sint32>(g_wheel_down_until - now) > 0;
        default: return input > 0 && input < SDL_NUM_SCANCODES && !textHeld[input] && keys[input] != 0;
        }
    };
    unsigned actions=0;
    const auto any = [&](int action) {
        for (int input : g_keys.inputs[action])
            if (down(input)) {actions|=1u<<action;return true;}
        return false;
    };
    for (int i = 0; i < 4; ++i)
        if (any(keymap::DpadUp + i)) pressed |= kDpad[i];
    static const struct {
        int action;
        std::uint16_t mask;
    } kButtons[] = {
        {keymap::Cross, kCross}, {keymap::Circle, kCircle}, {keymap::Square, kSquare}, {keymap::Triangle, kTriangle},
        {keymap::L1, kL1},       {keymap::R1, kR1},         {keymap::L2, kL2},         {keymap::R2, kR2},
        {keymap::L3, kL3},       {keymap::R3, kR3},         {keymap::Start, kStart},   {keymap::Select, kSelect},
    };
    for (const auto &b : kButtons)
        if (any(b.action)) pressed |= b.mask;
    if (any(keymap::Rage)) pressed |= kL3 | kR3;
    // two opposite keys together cancel each other
    const int ldx = (any(keymap::LeftRight) ? 1 : 0) - (any(keymap::LeftLeft) ? 1 : 0);
    const int ldy = (any(keymap::LeftDown) ? 1 : 0) - (any(keymap::LeftUp) ? 1 : 0);
    const int rdx = (any(keymap::RightRight) ? 1 : 0) - (any(keymap::RightLeft) ? 1 : 0);
    const int rdy = (any(keymap::RightDown) ? 1 : 0) - (any(keymap::RightUp) ? 1 : 0);
    push_stick(ldx, ldy, lx, ly);
    push_stick(rdx, rdy, rx, ry);
    if (ldx || ldy) {
        g_last_dx = ldx;
        g_last_dy = ldy;
    }
    // The roll: God of War's evade is a push of the right stick. While the roll key is held the walk keys push it too (the left
    // stick keeps its push, so Kratos faces the way he rolls); held with no walk key, it rolls the way he was last walking.
    if (any(keymap::Roll)) {
        const bool walking = ldx || ldy;
        push_stick(walking ? ldx : g_last_dx, walking ? ldy : g_last_dy, rx, ry);
    }
    if (g_keys.mouse_stick && !menuPointer.active) {
        std::uint8_t mx = 0x80, my = 0x80;
        mouse_stick_value(mx, my);
        std::uint8_t &sx = g_keys.mouse_stick == 1 ? lx : rx, &sy = g_keys.mouse_stick == 1 ? ly : ry;
        if (sx == 0x80) sx = mx;
        if (sy == 0x80) sy = my;
    }
    return actions;
}

void pollAssignment() {
    using namespace ps2;
    static int chosen[4];
    static unsigned used = 0;
    static bool ready = false;
    unsigned state = rtaAssignment.load();
    if (!state || state == assignmentDone || state == assignmentCancelled) {
        used = 0;
        ready = false;
        return;
    }
    const unsigned total = state & 7;
    const auto now = ps2::frames_run();
    const auto seen = assignmentFrame.load();
    if (now > seen + 30 || seen > now + 30) {
        rtaAssignment = assignmentCancelled;
        return;
    }
    for (bool &block : g_block_input) block = true;
    const auto *keys = SDL_GetKeyboardState(nullptr);
    bool cancel = keys[SDL_SCANCODE_BACKSPACE];
    int device = keys[SDL_SCANCODE_RETURN] ? keyboardDevice : -1;
    for (int i=0; i<4; ++i) {
        if (!g_pads[i]) continue;
        cancel |= SDL_GameControllerGetButton(g_pads[i],SDL_CONTROLLER_BUTTON_B);
        if (SDL_GameControllerGetButton(g_pads[i],SDL_CONTROLLER_BUTTON_A)) device=i;
    }
    for (unsigned i=0; i<used; ++i) {
        if (chosen[i]!=keyboardDevice && !g_pads[chosen[i]]) {
            rtaAssignment = assignmentCancelled;
            return;
        }
    }
    if (g_menu.is_open() || (!SDL_GetKeyboardFocus() && g_script.empty())) { ready=false; return; }
    if (!cancel && device<0) { ready=true; return; }
    if (!ready) return;
    ready=false;
    if (cancel) { rtaAssignment=assignmentCancelled; return; }
    if (std::find(chosen,chosen+used,device)!=chosen+used) {
        rtaAssignment=total | (used<<4) | assignmentDuplicate;
        return;
    }
    chosen[used++]=device;
    std::fprintf(stderr,"[assign] player %u chose device %d\n",used,device);
    if (used<total) { rtaAssignment=total | (used<<4); return; }
    // Keep unclaimed controllers available for later imports.
    separateKeyboard=std::find(chosen,chosen+used,keyboardDevice)!=chosen+used;
    for (int connected=1;connected>=0;--connected)
        for (int i=0;i<4 && used<4;++i)
            if ((g_pads[i]!=nullptr)==connected && std::find(chosen,chosen+used,i)==chosen+used)
                chosen[used++]=i;
    std::copy(chosen,chosen+4,seatDevice);
    rtaAssignment=assignmentDone;
}

struct CampaignPad {
    unsigned buttons{};
    int x{},y{},rx{},ry{};
};
CampaignPad campaignPad;
bool campaignActive=false;
void sample_prompt_activity(int port,unsigned keys,unsigned buttons,const int (&axes)[6]) {
    static ps2::prompts::Activity activity[4];
    const bool usedPad = activity[port].sample(ps2::room::naming>=0 || ps2::room::enteringCode ||
                          ps2::room::enteringAddress ? 0 : keys,buttons,axes);
    if (usedPad) {
        auto *pad = seatPad(port);
        cursorHiddenByPad = true;
        if (port == 0) activeSoloPad = pad;
        if (pad && pad != promptPad) select_prompt_pad(pad);
    }
}

void poll_port(int port) {
    static bool plugged[4] = {};
    SDL_GameController *pad = seatPad(port);
    const bool keyboard = separateKeyboard ? seatDevice[port] == keyboardDevice : port == 0;
    if (port > 0 && plugged[port] != (keyboard || pad)) {
        plugged[port] = keyboard || pad;
        ps2::set_pad_connected(port, plugged[port]);
    }
    std::uint16_t pressed = 0;
    std::uint8_t l2 = 0xFF, r2 = 0xFF;
    std::uint8_t lx = 0x80, ly = 0x80, rx = 0x80, ry = 0x80;
    // Continue network polling in the background, with neutral local input.
    static const bool launched = !ps2::os::env("RTA_INSTANCE").empty();
    const bool active = !launched || !g_window || !g_script.empty() ||
                        (SDL_GetWindowFlags(g_window) & SDL_WINDOW_INPUT_FOCUS);
    // Steam desktop layouts can emit keyboard/mouse actions alongside a pad.
    // An explicitly assigned keyboard has a seat of its own and no pad.
    static const bool exclusive = ps2::os::env("RTA_PAD_EXCLUSIVE") == "1";
    const bool useKeyboard = keyboard && (!exclusive || !pad);
    if (g_pad_log) {
        static int lastSource[4] = {-1,-1,-1,-1};
        const int source = int(useKeyboard) + 2 * int(pad != nullptr);
        if (lastSource[port] != source) {
            static const char *sources[] = {"none", "keyboard/mouse only", "controller only", "mixed"};
            std::fprintf(stderr, "[pad] port %d input source: %s\n", port + 1, sources[source]);
            lastSource[port] = source;
        }
    }
    unsigned keyActions=0, padButtons=0;
    int axes[6]{};
    const bool gameplay=!chatting && !ps2::room::editingProfile && !ps2::room::captureChat;
    if (active && useKeyboard && gameplay) keyActions=read_keyboard(pressed, lx, ly, rx, ry);
    if (active && pad) {
        for (const PadBinding &b : kPadButtons){
            if(!SDL_GameControllerGetButton(pad,b.button))continue;
            padButtons|=1u<<b.button;
            if(b.button!=SDL_CONTROLLER_BUTTON_BACK)pressed|=b.mask;
        }
        for(int i=0;i<6;++i)axes[i]=SDL_GameControllerGetAxis(pad,static_cast<SDL_GameControllerAxis>(i));
        // Select, then Start opens the quick menu, and the game must get neither. So the game gets this Select late: once it has been
        // held for 300 ms without Start, or as a short press when it is let go without Start. (Start first and then Select would
        // already have reached the game: the way is Select first.) A Select of the keyboard (Tab) is not held back.
        static Uint32 select_since[4] = {}, select_tap_until[4] = {};
        static bool select_combo[4] = {};
        const bool sel = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK), st = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START);
        const Uint32 now = SDL_GetTicks();
        // The launcher stores a physical button index, independent of PS2 remaps.
        const int chatPad=ps2::room::chatButton.load();
        static bool chatCombo=false;
        if(port==0 && chatPad>=1 && chatPad<=8){
            const auto &binding=kPadButtons[chatPad-1];
            const bool down=SDL_GameControllerGetButton(pad,binding.button);
            if(sel && down && !st && !chatCombo && !g_menu.is_open() && can_chat()){
                chatCombo=true;
                select_combo[port]=true;
                select_tap_until[port]=0;
                if(!chatting)begin_chat();
            }
            if(chatCombo){
                pressed &= ~binding.mask;
                if(!sel && !down)chatCombo=false;
            }
        }
        bool select_to_game = false;
        if (sel) {
            if (!select_since[port]) select_since[port] = now ? now : 1;
            if (st) select_combo[port] = true;
            select_to_game = !select_combo[port] && now - select_since[port] >= 300;
        } else {
            if (select_since[port] && !select_combo[port]) select_tap_until[port] = now + 80;
            select_since[port] = 0;
            select_combo[port] = false;
        }
        if (select_to_game || static_cast<Sint32>(select_tap_until[port] - now) > 0) pressed |= kSelect;
        if (sel && st) pressed &= ~kStart;
        const auto trigger = [&](SDL_GameControllerAxis a, std::uint16_t bit, std::uint8_t &pressure) {
            const int v = SDL_GameControllerGetAxis(pad, a);
            if (v <= 2000 || (pressed & bit)) return;
            pressed |= bit;
            pressure = static_cast<std::uint8_t>(std::max(1, v * 255 / 32767));
        };
        trigger(SDL_CONTROLLER_AXIS_TRIGGERLEFT, kL2, l2);
        trigger(SDL_CONTROLLER_AXIS_TRIGGERRIGHT, kR2, r2);
        stick(pad, SDL_CONTROLLER_AXIS_LEFTX, SDL_CONTROLLER_AXIS_LEFTY, lx, ly);
        stick(pad, SDL_CONTROLLER_AXIS_RIGHTX, SDL_CONTROLLER_AXIS_RIGHTY, rx, ry);
    }
    if(active && gameplay && !g_menu.is_open() && !g_block_input[port])
        sample_prompt_activity(port,keyActions,padButtons,axes);
    if(menuPointer.active && useKeyboard){
        if(!active || !gameplay || g_block_input[port] || !ps2::prompts::keyboard || pressed || keyActions)
            menuPointer.cancel();
        else {
            using Action=ps2::pointer::Action;
            switch(menuPointer.sample(ps2::frames_run(),lx,ly)){
            case Action::up: pressed|=kUp;break;
            case Action::down: pressed|=kDown;break;
            case Action::left: pressed|=kLeft;break;
            case Action::right: pressed|=kRight;break;
            case Action::accept: pressed|=kCross;break;
            case Action::back: pressed|=kCircle;break;
            default: break;
            }
        }
    }
    if(chatting)pressed&=~(kUp|kDown);
    if (g_menu.is_open()) g_block_input[port] = true;
    if (g_block_input[port]) {
        if (!pressed) g_block_input[port] = false;  // all let go: from the next pass on the game gets this port again
        pressed = 0;
        lx = ly = rx = ry = 0x80;
        l2 = r2 = 0xFF;
    } else {
        rumble(port);  // while the game waits its rumble is not sent again, so it stops after 200 ms
    }
    if(campaignActive && !port){
        campaignPad={pressed,lx-128,128-ly,rx-128,128-ry};
        return;
    }
    static std::uint64_t last[4] = {~0ull, ~0ull, ~0ull, ~0ull};
    const std::uint64_t state = pressed | (static_cast<std::uint64_t>(rx) << 16) | (static_cast<std::uint64_t>(ry) << 24) | (static_cast<std::uint64_t>(lx) << 32) |
                                (static_cast<std::uint64_t>(ly) << 40) | (static_cast<std::uint64_t>(l2) << 48) | (static_cast<std::uint64_t>(r2) << 56);
    if (state == last[port]) return;
    last[port] = state;
    if (g_pad_log) {
        static const char *const kNames[16] = {"select", "l3", "r3", "start", "up", "right", "down", "left",
                                               "l2", "r2", "l1", "r1", "triangle", "circle", "cross", "square"};
        std::string names;
        for (int i = 0; i < 16; ++i)
            if (pressed & (1u << i)) names += std::string(" ") + kNames[i];
        std::fprintf(stderr, "[pad] frame %llu port %d buttons %04X%s, left stick %u %u, right stick %u %u, l2 %u r2 %u\n",
                     static_cast<unsigned long long>(ps2::frames_run()), port + 1, pressed, names.empty() ? " none" : names.c_str(), lx, ly, rx, ry,
                     pressed & kL2 ? l2 : 0, pressed & kR2 ? r2 : 0);
    }
    ps2::set_pad_pressure(8, l2, port);
    ps2::set_pad_pressure(9, r2, port);
    ps2::set_pad_buttons(pressed, port);
    ps2::set_pad_axis(0, rx, port);
    ps2::set_pad_axis(1, ry, port);
    ps2::set_pad_axis(2, lx, port);
    ps2::set_pad_axis(3, ly, port);
}

// keys.ini with some lines changed (`change` maps the file's text to the new text, e.g. with keymap::with_look), the other lines as they are
void rewrite_keys_file(const std::function<std::string(const std::string &)> &change, const char *what) {
    if (g_keys_path.empty()) return;
    std::string text;
    if (std::FILE *f = ps2::os::open(g_keys_path, "rb")) {
        char buffer[4096];
        std::size_t n;
        while ((n = std::fread(buffer, 1, sizeof buffer, f)) > 0) text.append(buffer, n);
        std::fclose(f);
    } else {
        text = keymap::default_file_text();
    }
    text = change(text);
    if (std::FILE *out = ps2::os::open(g_keys_path, "wb")) {
        std::fwrite(text.data(), 1, text.size(), out);
        std::fclose(out);
        remember_keys_time();
    } else {
        std::fprintf(stderr, "[keys] cannot write %s: the %s is kept until the game closes\n", g_keys_path.c_str(), what);
    }
}

// F2: the next look (step -1: the one before, from the quick menu). The title says which one, and the choice goes into keys.ini (the
// other lines of the file stay as they are).
void cycle_look(int step = 1) {
    if(ps2::visual::managed)g_look=int(ps2::visual::look(g_look));
    g_look = (g_look + step + keymap::kLookCount) % keymap::kLookCount;
    if(ps2::visual::managed){
        unsigned flags=ps2::visual::flags();
        if(bool(flags&ps2::visual::smooth)!=bool(g_look&1))ps2::visual::set(flags^ps2::visual::smooth);
    }
    g_keys.look = g_look;
    apply_video_options();
    g_notice_text = std::string("Picture look (F2): ") + keymap::look_name(g_look);
    g_notice_until = SDL_GetTicks() + 4000;
    refresh_title();
    std::fprintf(stderr, "[video] picture look %d: %s\n", g_look, keymap::look_name(g_look));
    if (g_look_forced) return;
    rewrite_keys_file([](const std::string &t) { return keymap::with_look(t, g_look); }, "look");
}

// --- the quick menu ---

// All SDL mode changes run on the window thread. F11 remembers the last
// variant on each side, including the requested size for exclusive mode.
namespace display {
using namespace ps2::window_mode;
static int lastWindow=windowed,lastFull=desktop;
static int width=1280,height=720;
static bool pendingWindowResize=false;

static void notify(int mode){
    ps2::room::changedFull=mode;
    std::fprintf(stderr,"[rta-full] %d\n",mode);
}

static int current(){
    auto flags=SDL_GetWindowFlags(g_window);
    if((flags&SDL_WINDOW_FULLSCREEN_DESKTOP)==SDL_WINDOW_FULLSCREEN_DESKTOP)return desktop;
    if(flags&SDL_WINDOW_FULLSCREEN)return exclusive;
    return flags&SDL_WINDOW_BORDERLESS?borderless:windowed;
}

static void apply(int mode,bool resize){
    const int monitor=std::max(0,SDL_GetWindowDisplayIndex(g_window));
    const int previous=current();
    if(resize && fullscreen(mode))pendingWindowResize=true;
    // Applying unrelated display settings must not switch the monitor twice.
    if(mode==previous && mode==desktop)return;
    if(mode==previous && mode==exclusive){
        SDL_DisplayMode active{};
        if(!SDL_GetWindowDisplayMode(g_window,&active) && active.w==width && active.h==height)return;
    }
    if(fullscreen(previous) && SDL_SetWindowFullscreen(g_window,0)!=0){
        std::fprintf(stderr,"[display] Cannot leave fullscreen: %s\n",SDL_GetError());
        notify(current());
        return;
    }
    if(mode==exclusive){
        SDL_DisplayMode target{},match{};
        target.w=width;
        target.h=height;
        if(SDL_GetClosestDisplayMode(monitor,&target,&match) && match.w==width && match.h==height &&
           SDL_SetWindowDisplayMode(g_window,&match)==0 &&
           SDL_SetWindowFullscreen(g_window,SDL_WINDOW_FULLSCREEN)==0){
            lastFull=exclusive;
            return;
        }
        std::fprintf(stderr,"[display] Fullscreen %dx%d unavailable, using desktop resolution\n",width,height);
        mode=desktop;
        notify(mode);
    }
    if(mode==desktop){
        if(SDL_SetWindowFullscreen(g_window,SDL_WINDOW_FULLSCREEN_DESKTOP)==0){
            lastFull=desktop;
            return;
        }
        std::fprintf(stderr,"[display] Cannot enter fullscreen: %s\n",SDL_GetError());
        mode=lastWindow;
        notify(mode);
    }
    lastWindow=mode;
    const auto decorated=mode==windowed?SDL_TRUE:SDL_FALSE;
    SDL_SetWindowBordered(g_window,decorated);
    SDL_SetWindowResizable(g_window,decorated);
    if(!resize && !pendingWindowResize)return;
    pendingWindowResize=false;
    int w=width,h=height;
    SDL_Rect area{};
    if(decorated && SDL_GetDisplayUsableBounds(monitor,&area)==0){
        int top=0,left=0,bottom=0,right=0;
        SDL_GetWindowBordersSize(g_window,&top,&left,&bottom,&right);
        w=std::min(w,std::max(1,area.w-left-right));
        h=std::min(h,std::max(1,area.h-top-bottom));
        SDL_SetWindowSize(g_window,w,h);
        SDL_SetWindowPosition(g_window,area.x+(area.w-w-left-right)/2+left,
                                      area.y+(area.h-h-top-bottom)/2+top);
    }else{
        SDL_SetWindowSize(g_window,w,h);
        SDL_SetWindowPosition(g_window,SDL_WINDOWPOS_CENTERED_DISPLAY(monitor),SDL_WINDOWPOS_CENTERED_DISPLAY(monitor));
    }
}
}

void toggle_fullscreen() {
    const bool leaving=ps2::window_mode::fullscreen(display::current());
    display::apply(leaving?display::lastWindow:display::lastFull,false);
    if(leaving!=ps2::window_mode::fullscreen(display::current()))display::notify(display::current());
}

void window_pixels(int &w, int &h) {
    w = h = 0;
    if (g_renderer) SDL_GetRendererOutputSize(g_renderer, &w, &h);
    else SDL_GetWindowSizeInPixels(g_window, &w, &h);
}

// Makes the panel (the menu, or the note after it) for the window's size and hands it to the one who draws (or takes it away).
void menu_paint(bool show_again = true) {
    if (show_again) g_menu_redraw = true;
    g_overlay_on = chatting || chatWindow.visible || g_waiting_save || g_waiting_rewards || g_menu.is_open() || !g_note_text.empty() || g_visual_hint || !g_title_version.empty();
    if (!g_overlay_on) {
#ifdef PS2_GPU
        if (g_gpu_present) ps2::gs::gpu::set_overlay(nullptr, 0, 0, 0, 0);
#endif
        return;
    }
    int w = 0, h = 0;
    window_pixels(w, h);
    if (g_menu.is_open()) {
        g_scale_now = g_scale_next = static_cast<int>(ps2::video_scale());
        quickmenu::Values v;
        v.look = keymap::look_name(ps2::visual::managed?int(ps2::visual::look(g_look)):g_look);
        v.scale_now = g_scale_now;
        v.scale_next = g_scale_next;
        v.scale_locked = false;
        v.sharp_now = g_sharp_now;
        v.sharp_next = g_sharp_next;
        v.sharp_locked = g_sharp_locked;
        v.overscan = g_overscan;
        v.fullscreen = SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN;
        if (g_menu.on_keys_page()) {
            for (int a = 0; a < keymap::kChangeableCount; ++a) v.key_rows.push_back({keymap::action_label(a), keymap::keys_text(g_keys, a)});
            v.key_note = g_key_note;
        }
        g_menu.draw(w, h, v, g_menu_picture);
    } else if (chatting || (chatWindow.visible && !g_waiting_rewards && !g_waiting_save)) {
        chatWindow.draw(w,h,g_menu_picture,chatting?&chatDraft:nullptr,g_note_text);
    } else if (g_waiting_rewards) {
        quickmenu::Menu::draw_note(w, h, "Waiting for kill rewards before saving...", g_menu_picture, "Back to cancel");
    } else if (g_waiting_save) {
        quickmenu::Menu::draw_note(w, h, "Waiting for player to save...", g_menu_picture);
    } else if (!g_note_text.empty()) {
        quickmenu::Menu::draw_note(w, h, g_note_text, g_menu_picture);
    } else if (g_visual_hint) {
        quickmenu::Menu::draw_note(w, h, g_visual_hint, g_menu_picture);
    } else {
        quickmenu::Menu::draw_version(w, h, g_title_version, g_menu_picture);
    }
    const quickmenu::Picture &p = g_menu_picture;
#ifdef PS2_GPU
    if (g_gpu_present) {
        ps2::gs::gpu::set_overlay(p.rgba.data(), static_cast<std::uint32_t>(p.width), static_cast<std::uint32_t>(p.height), static_cast<std::uint32_t>(p.x),
                                  static_cast<std::uint32_t>(p.y));
        return;
    }
#endif
    if (!g_renderer) return;
    if (!g_menu_texture || g_menu_texture_w != p.width || g_menu_texture_h != p.height) {
        if (g_menu_texture) SDL_DestroyTexture(g_menu_texture);
        // ABGR8888 is a packed format: red in the low byte of the 32-bit value, as the panel is made
        g_menu_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, p.width, p.height);
        if (g_menu_texture) SDL_SetTextureBlendMode(g_menu_texture, SDL_BLENDMODE_BLEND);
        g_menu_texture_w = p.width;
        g_menu_texture_h = p.height;
    }
    if (g_menu_texture) SDL_UpdateTexture(g_menu_texture, nullptr, p.rgba.data(), p.width * 4);
}

#ifdef PS2_GPU
// Only one PNG encoder at a time, even when the key is pressed repeatedly.
static std::future<bool> screenshotJob;
static bool captureRequested=false;
static void captureScreenshot(){
    captureRequested=false;
    try{
        auto keys=ps2::os::env("PS2_KEYS");
        if(keys.empty())throw std::runtime_error("Missing profile");
        auto folder=ps2::os::path(keys).parent_path()/"Screenshots";
        std::filesystem::create_directories(folder);
        auto now=std::time(nullptr);
        char stamp[40]{};
        auto local=std::localtime(&now);
        if(!local || !std::strftime(stamp,sizeof stamp,"%Y-%m-%d_%H-%M-%S",local))throw std::runtime_error("Invalid time");
        std::string name=std::string("Champions_")+stamp;
        auto path=folder/(name+".png");
        for(unsigned n=2;std::filesystem::exists(path);++n)
            path=folder/(name+"_"+std::to_string(n)+".png");
        unsigned w=0,h=0;
        std::vector<std::uint8_t> pixels;
        if(g_gpu_present){
            if(!ps2::gs::gpu::screenshot(pixels,w,h))throw std::runtime_error("No picture");
        }else{
            int width=0,height=0;
            if(SDL_GetRendererOutputSize(g_renderer,&width,&height) || width<=0 || height<=0)throw std::runtime_error("Invalid size");
            w=width;h=height;pixels.resize(std::size_t(w)*h*4);
            if(SDL_RenderReadPixels(g_renderer,nullptr,SDL_PIXELFORMAT_RGBA32,pixels.data(),w*4))throw std::runtime_error("Read failed");
            for(size_t i=3;i<pixels.size();i+=4)pixels[i]=255;
        }
        screenshotJob=std::async(std::launch::async,[path,w,h,pixels=std::move(pixels)]{
            return ps2::gs::gpu::save_screenshot(ps2::os::utf8(path),w,h,pixels);
        });
    }catch(...){set_notice("Could not capture screenshot");}
}
#endif

// the SDL renderer: the panel on top of the game's picture, in window pixels (the game's picture is drawn with a logical size)
void present_sdl() {
#ifdef PS2_GPU
    if(captureRequested)captureScreenshot();
#endif
    static ps2::fps::Meter meter;
    if(!ps2::fps::enabled().load()){
        meter.active=false;
        SDL_RenderPresent(g_renderer);
        return;
    }
    meter.update(true,ps2::fps::Meter::Clock::now());
    int w,h;
    SDL_RenderGetLogicalSize(g_renderer,&w,&h);
    const int scale=ps2::fps::scale(h);
    SDL_Rect panel{w-(ps2::fps::width+5)*scale,h-(ps2::fps::height+5)*scale,
                   ps2::fps::width*scale,ps2::fps::height*scale};
    SDL_BlendMode mode;
    Uint8 r,g,b,a;
    SDL_GetRenderDrawColor(g_renderer,&r,&g,&b,&a);
    SDL_GetRenderDrawBlendMode(g_renderer,&mode);
    SDL_SetRenderDrawBlendMode(g_renderer,SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(g_renderer,0,0,0,160);
    SDL_RenderFillRect(g_renderer,&panel);
    SDL_SetRenderDrawColor(g_renderer,255,255,255,255);
    ps2::fps::glyphs(meter.value,[&](int x,int y){
        SDL_Rect dot{panel.x+x*scale,panel.y+y*scale,scale,scale};
        SDL_RenderFillRect(g_renderer,&dot);
    });
    SDL_SetRenderDrawColor(g_renderer,r,g,b,a);
    SDL_SetRenderDrawBlendMode(g_renderer,mode);
    SDL_RenderPresent(g_renderer);
    meter.frames.fetch_add(1,std::memory_order_relaxed);
}

void draw_menu_sdl() {
    if (!g_overlay_on || !g_menu_texture) return;
    int lw = 0, lh = 0;
    SDL_RenderGetLogicalSize(g_renderer, &lw, &lh);
    SDL_RenderSetLogicalSize(g_renderer, 0, 0);
    const SDL_Rect place{g_menu_picture.x, g_menu_picture.y, g_menu_picture.width, g_menu_picture.height};
    SDL_RenderCopy(g_renderer, g_menu_texture, nullptr, &place);
    if (lw && lh) SDL_RenderSetLogicalSize(g_renderer, lw, lh);
}

// the last picture once more, with the panel as it is now: the game sends no new ones while it waits
void menu_show_again() {
    g_menu_redraw = false;
#ifdef PS2_GPU
    if (g_gpu_present) {
        ps2::gs::gpu::present_again();
        return;
    }
#endif
    if (!g_renderer || !g_texture) return;
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
    draw_menu_sdl();
    present_sdl();
}

void open_menu(const char *why) {
    if (g_menu.is_open()) return;
    ++ps2::comfort::resetInput;
    reload_keys_if_changed();
    g_note_text.clear();
    g_key_note.clear();
    g_menu.open();
    g_menu.set_key_rows(keymap::kChangeableCount);
    g_menu_hold.store(true, std::memory_order_release);
    g_menu_opened_ticks = SDL_GetTicks();
    SDL_SetRelativeMouseMode(SDL_FALSE);  // the pointer can click the entries
    SDL_ShowCursor(cursorHiddenByPad ? SDL_DISABLE : SDL_ENABLE);
    if (g_notice_text == kStartNotice) {
        g_notice_text.clear();
        refresh_title();
    }
    std::fprintf(stderr, "[menu] the quick menu opens (%s) at frame %llu; the game waits\n", why, static_cast<unsigned long long>(ps2::frames_run()));
    menu_paint();
}

void close_menu(const char *why) {
    if (!g_menu.is_open()) return;
    g_menu.close();
    for (auto &blocked : g_block_input) blocked = true;
    menu_paint();  // takes the panel away (shown at once, before the game's next picture)
    SDL_ShowCursor(SDL_DISABLE);
    apply_mouse_mode();
    std::fprintf(stderr, "[menu] the quick menu closes (%s) after %.1f s; the game goes on\n", why, (SDL_GetTicks() - g_menu_opened_ticks) / 1000.0);
    g_menu_hold.store(false, std::memory_order_release);
}


void set_notice(const std::string &text) {
    g_notice_text = text;
    g_notice_until = SDL_GetTicks() + 5000;
    refresh_title();
}

// the lines of keys.ini for these buttons, written with the keys now in force (comments and every other line stay as they are)
void write_key_lines(const std::vector<int> &actions) {
    if (actions.empty()) return;
    rewrite_keys_file(
        [&](const std::string &text) {
            std::string out = text;
            for (int a : actions) out = keymap::with_inputs(out, a, g_keys.inputs[a]);
            return out;
        },
        "new keys");
}

// the key card's and the menu's idea of a mouse button
int mouse_input(Uint8 button) {
    switch (button) {
    case SDL_BUTTON_LEFT: return keymap::kMouseLeft;
    case SDL_BUTTON_MIDDLE: return keymap::kMouseMiddle;
    case SDL_BUTTON_RIGHT: return keymap::kMouseRight;
    case SDL_BUTTON_X1: return keymap::kMouseX1;
    case SDL_BUTTON_X2: return keymap::kMouseX2;
    default: return 0;
    }
}

// The keys page waits for a key: the next key or mouse button (wheel too) is the highlighted button's new key. Esc or a controller button
// cancels. Always true for the events that belong to input (nothing reaches the game).
bool capture_event(const SDL_Event &e) {
    int input = 0;
    switch (e.type) {
    case SDL_KEYDOWN:
        if (e.key.repeat) return true;
        if (e.key.keysym.scancode == SDL_SCANCODE_ESCAPE) {
            g_menu.stop_capture();
            g_key_note = "Nothing changed.";
            menu_paint();
            return true;
        }
        input = e.key.keysym.scancode;
        break;
    case SDL_MOUSEBUTTONDOWN: input = mouse_input(e.button.button); break;
    case SDL_MOUSEWHEEL: input = e.wheel.y > 0 ? keymap::kWheelUp : e.wheel.y < 0 ? keymap::kWheelDown : 0; break;
    case SDL_CONTROLLERBUTTONDOWN:
        g_menu.stop_capture();
        g_key_note = "Nothing changed.";
        menu_paint();
        return true;
    case SDL_KEYUP: case SDL_MOUSEBUTTONUP: case SDL_MOUSEMOTION: case SDL_CONTROLLERBUTTONUP: case SDL_CONTROLLERAXISMOTION: return true;
    default: return false;
    }
    if (input == 0) return true;
    std::vector<int> changed;
    std::string message;
    const int action = g_menu.key_row();
    if (!keymap::assign_input(g_keys, action, input, changed, message)) {
        g_key_note = message;  // (it stays waiting)
    } else {
        g_menu.stop_capture();
        g_key_note = message;
        write_key_lines(changed);
        publish_prompt_keys();
        std::fprintf(stderr, "[menu] keys: %s\n", message.c_str());
    }
    menu_paint();
    return true;
}

// what an entry does; step is -1 or 1 for left and right (Enter and a click go forward)
void menu_command(quickmenu::Command c, int step) {
    using quickmenu::Command;
    switch (c) {
    case Command::none: menu_paint(); return;  // (Quit asked once: the entry shows the question)
    case Command::resume: close_menu("Resume"); return;
        return;
    case Command::look: cycle_look(step); break;
    case Command::scale:
        g_scale_now = g_scale_next = (static_cast<int>(ps2::video_scale()) - 1 + step + 4) % 4 + 1;
        ps2::set_video_scale(static_cast<std::uint32_t>(g_scale_next));
        ps2::room::changedScale=g_scale_next;
        std::fprintf(stderr,"[rta-scale] %d\n",g_scale_next);
        g_keys.scale = g_scale_next;
        rewrite_keys_file([](const std::string &t) { return keymap::with_scale(t, g_scale_next); }, "resolution");
        set_notice("Resolution " + std::to_string(g_scale_next) + "x" + (g_scale_locked ? " (PS2_SCALE still sets the next start)" : ""));
        std::fprintf(stderr, "[menu] resolution switched live to %dx\n", g_scale_next);
        break;
    case Command::sharp_2d:
        if (g_sharp_locked) {
            set_notice("Text and menus are set by PS2_SHARP_2D; remove it to choose here");
            break;
        }
        g_sharp_next = (g_sharp_next + step + 3) % 3;
        g_keys.sharp_2d = g_sharp_next;
        rewrite_keys_file([](const std::string &t) { return keymap::with_sharp_2d(t, g_sharp_next); }, "2D art filter");
        set_notice(std::string("Text and menus: ") + keymap::sharp_2d_word(g_sharp_next) + (g_sharp_next == g_sharp_now ? "" : ", used when the game starts the next time"));
        std::fprintf(stderr, "[menu] 2D art %s for the next start (this run: %s)\n", keymap::sharp_2d_word(g_sharp_next), keymap::sharp_2d_word(g_sharp_now));
        break;
    case Command::overscan: {
        static const char *const kCrop[] = {"off", "3%", "5%", "7%", "10%"};
        g_overscan = (g_overscan + step + kOverscanCount) % kOverscanCount;
        apply_video_options();
        set_notice(std::string("Overscan crop: ") + kCrop[g_overscan]);
        std::fprintf(stderr, "[menu] overscan crop: %s\n", kCrop[g_overscan]);
        break;
    }
    case Command::fullscreen: toggle_fullscreen(); break;
    case Command::change_keys: g_key_note.clear(); break;  // (the menu has switched to its keys page)
    case Command::key_edit: g_key_note.clear(); break;     // (the highlighted line waits for a key now)
    case Command::key_defaults: {
        std::vector<int> changed;
        keymap::restore_default_inputs(g_keys, changed);
        write_key_lines(changed);
        g_key_note = changed.empty() ? "These are the default keys already." : "The default keys are back.";
        std::fprintf(stderr, "[menu] the default keys are back (%zu button%s changed)\n", changed.size(), changed.size() == 1 ? "" : "s");
        break;
    }
    case Command::keys:
        // the menu stays open behind the card (the game keeps holding); the card's own buttons close it when they save or load
        show_key_card("Keys in the quick menu");
        break;
    case Command::quit:
        std::fprintf(stderr, "[menu] Quit the game: the memory card is written, the game ends\n");
        ps2::flush_memory_card();  // right away, as when the window is closed
        ps2::halt("quit from the quick menu");
        close_menu("Quit the game");  // a game that waits for the menu must go on to see the halt
        return;
    }
    menu_paint();
}

bool is_help_key(SDL_Scancode k) {
    const std::vector<int> &keys = g_keys.inputs[keymap::Help];
    return std::find(keys.begin(), keys.end(), static_cast<int>(k)) != keys.end();
}

bool is_menu_key(SDL_Scancode k) {
    const std::vector<int> &keys = g_keys.inputs[keymap::Menu];
    return k == SDL_SCANCODE_F1 || std::find(keys.begin(), keys.end(), static_cast<int>(k)) != keys.end();
}

// the pointer in window pixels (events can be in the SDL renderer's logical units; the mouse state is not)
bool menu_pointer_select() {
    int x = 0, y = 0, ww = 1, wh = 1, pw = 0, ph = 0;
    SDL_GetMouseState(&x, &y);
    SDL_GetWindowSize(g_window, &ww, &wh);
    window_pixels(pw, ph);
    return g_menu.select_at(x * pw / std::max(ww, 1), y * ph / std::max(wh, 1));
}

// Keys, buttons and the mouse for the menu. True when the event was the menu's (while it is open every key and button is).
bool menu_event(const SDL_Event &e) {
    using quickmenu::Command;
    if (!g_menu.is_open()) {
        if (e.type == SDL_KEYDOWN && !e.key.repeat && is_menu_key(e.key.keysym.scancode)) {
            open_menu((std::string("key ") + SDL_GetScancodeName(e.key.keysym.scancode)).c_str());
            return true;
        }
        if (e.type == SDL_CONTROLLERBUTTONDOWN) {
            SDL_GameController *pad = SDL_GameControllerFromInstanceID(e.cbutton.which);
            const int b = e.cbutton.button;
            const bool both = pad && ((b == SDL_CONTROLLER_BUTTON_START && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK)) ||
                                      (b == SDL_CONTROLLER_BUTTON_BACK && SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START)));
            if (b == SDL_CONTROLLER_BUTTON_GUIDE || both) {
                open_menu(b == SDL_CONTROLLER_BUTTON_GUIDE ? "the controller's Guide button" : "Select + Start on the controller");
                return true;
            }
        }
        return false;
    }
    const auto side = [](int step) { menu_command(g_menu.side(), step); };
    const auto move = [](int step) {
        g_menu.move(step);
        menu_paint();
    };
    // Esc, Circle, the right mouse button: one page back on the keys page, else the menu closes
    const auto back = [](const char *why) {
        if (g_menu.back()) menu_paint();
        else close_menu(why);
    };
    if (g_menu.capturing()) return capture_event(e);
    switch (e.type) {
    case SDL_KEYDOWN: {
        const SDL_Scancode k = e.key.keysym.scancode;
        if (!e.key.repeat && is_menu_key(k)) {
            close_menu("its key");
            return true;
        }
        switch (k) {
        case SDL_SCANCODE_UP: case SDL_SCANCODE_W: move(-1); break;
        case SDL_SCANCODE_DOWN: case SDL_SCANCODE_S: move(1); break;
        case SDL_SCANCODE_LEFT: case SDL_SCANCODE_A: side(-1); break;
        case SDL_SCANCODE_RIGHT: case SDL_SCANCODE_D: side(1); break;
        case SDL_SCANCODE_RETURN: case SDL_SCANCODE_KP_ENTER: case SDL_SCANCODE_SPACE:
            if (!e.key.repeat) menu_command(g_menu.choose(), 1);
            break;
        case SDL_SCANCODE_ESCAPE: case SDL_SCANCODE_BACKSPACE:
            if (!e.key.repeat) back(k == SDL_SCANCODE_ESCAPE ? "Esc" : "Backspace");
            break;
        // the program's keys keep working; those that need the game running close the menu first
        case SDL_SCANCODE_F2: if (!e.key.repeat) menu_command(Command::look, 1); break;
        case SDL_SCANCODE_F9:
            if (!e.key.repeat) {
                close_menu("F9");
                ps2::request_report();
            }
            break;
        case SDL_SCANCODE_F11: if (!e.key.repeat) menu_command(Command::fullscreen, 1); break;
        default:
            if (!e.key.repeat && is_help_key(k)) menu_command(Command::keys, 1);
            break;
        }
        return true;
    }
    case SDL_KEYUP: return true;
    case SDL_CONTROLLERBUTTONDOWN:
        switch (e.cbutton.button) {
        case SDL_CONTROLLER_BUTTON_DPAD_UP: move(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_DOWN: move(1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_LEFT: side(-1); break;
        case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: side(1); break;
        case SDL_CONTROLLER_BUTTON_A: menu_command(g_menu.choose(), 1); break;  // Cross (the bottom button)
        case SDL_CONTROLLER_BUTTON_B: back("Circle"); break;              // Circle (the right one)
        case SDL_CONTROLLER_BUTTON_GUIDE: close_menu("the Guide button"); break;
        case SDL_CONTROLLER_BUTTON_START: close_menu("Start"); break;
        default: break;
        }
        return true;
    case SDL_CONTROLLERBUTTONUP: return true;
    case SDL_CONTROLLERAXISMOTION:
        if (e.caxis.axis == SDL_CONTROLLER_AXIS_LEFTY) {
            // the left stick moves the highlight once per push
            int index = 0;
            for (int i = 1; i < 4; ++i)
                if (g_pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_pads[i])) == e.caxis.which) index = i;
            int &was = g_stick_step[index];
            const int now = e.caxis.value < -20000 ? -1 : e.caxis.value > 20000 ? 1 : (std::abs(e.caxis.value) < 8000 ? 0 : was);
            if (now && now != was) move(now);
            was = now;
        }
        return true;
    case SDL_MOUSEMOTION:
        if ((e.motion.xrel || e.motion.yrel) && menu_pointer_select()) menu_paint();  // only a pointer that moved (not one that the window moved under)
        return true;
    case SDL_MOUSEBUTTONDOWN:
        if (e.button.button == SDL_BUTTON_LEFT && menu_pointer_select()) menu_command(g_menu.choose(), 1);
        else if (e.button.button == SDL_BUTTON_RIGHT) back("the right mouse button");
        return true;
    case SDL_MOUSEBUTTONUP: return true;
    case SDL_MOUSEWHEEL:
        if (e.wheel.y) move(e.wheel.y > 0 ? -1 : 1);
        return true;
    default: return false;
    }
}

void show_notice() {
    // This is the normal window and quick-menu overlay, including fullscreen.
    static std::string lastTrip;
    auto& travel=ps2::campaign::kelethin;
    if(travel.selected && !travel.trips.empty()){
        auto here=travel.destination();
        auto label=here?"Visiting "+here->name:"PgUp/PgDn - "+travel.trips[travel.choice.load()].name;
        if(label!=lastTrip && !g_menu.is_open()){
            lastTrip=label;
            g_note_text=label;
            g_note_until=SDL_GetTicks()+3500;
            refresh_title();
            menu_paint(false);
        }
    }else if(!lastTrip.empty()){
        lastTrip.clear();
        refresh_title();
    }
    const bool waiting = ps2::room::waitingForSave.load();
    const bool rewards = ps2::checkpoint::waiting.load();
    if (ps2::checkpoint::timedOut.exchange(false)) {
        g_note_text = "Rewards still pending. Save cancelled. Try again.";
        g_note_until = SDL_GetTicks() + 3500;
        if (!g_menu.is_open()) menu_paint(false);
    }
    if (waiting != g_waiting_save || rewards != g_waiting_rewards) {
        g_waiting_rewards = rewards;
        g_waiting_save = waiting;
        if (!g_menu.is_open()) menu_paint(false);
    }
    // Both launchers run from engine/. Cache the release number per process.
    static const std::string version = [] {
        std::string number;
        std::ifstream file("../VERSION");
        if (!(file >> number) || number.size() > 24 || number.find_first_not_of("0123456789.") != std::string::npos)
            return std::string{};
        return "RecompEngine  v" + number;
    }();
    const auto last = ps2::room::titleFrame.load();
    const auto now = ps2::frames_run() + 1;
    const auto hintFrame = ps2::visual::menuHintFrame.load();
    const char* hint = hintFrame && now >= hintFrame && now - hintFrame <= 4
        ? ps2::visual::menuHint.load() : nullptr;
    if (hint != g_visual_hint) {
        g_visual_hint = hint;
        if (!g_menu.is_open() && g_note_text.empty()) menu_paint(false);
    }
    const bool visible = last && now >= last && now - last <= 4 && !version.empty();
    if (visible != !g_title_version.empty()) {
        g_title_version = visible ? version : std::string{};
        if (!g_menu.is_open() && g_note_text.empty()) menu_paint(false);
    }
    if(!g_menu.is_open() && g_note_text.empty() && ps2::visual::fallbackNotice.exchange(false)){
        g_note_text=std::string(ps2::visual::apiName(ps2::visual::startupApi))+" unavailable - using "+
                    ps2::visual::apiName(ps2::visual::activeApi.load());
        g_note_until=SDL_GetTicks()+6500;
        menu_paint(false);
    }
    ps2::QuickNotice n;
    if (ps2::quick_notice(n)) {
        g_notice_text = n.text;
        g_notice_until = SDL_GetTicks() + (n.kind == 0 ? 5000u : 6000u);
        if (g_beep_on && n.kind > 0) g_beep_request = n.kind;
        refresh_title();
    } else if (!g_notice_text.empty() && static_cast<Sint32>(SDL_GetTicks() - g_notice_until) >= 0) {
        g_notice_text.clear();
        refresh_title();
    }
    if (!g_note_text.empty() && static_cast<Sint32>(SDL_GetTicks() - g_note_until) >= 0) {
        g_note_text.clear();
        if (!g_menu.is_open()) menu_paint(false);
    }
}

// PS2_HITCH_LOG=<ms>: SDL_PollEvent also pumps the system's messages and looks for controllers; say when it, or the handling of
// one event, took long (docs/hitches.md).
bool timed_poll_event(SDL_Event &e) {
    window_stage("asking the system for window events (SDL_PollEvent)");
    if (!ps2::hitch::on()) return SDL_PollEvent(&e) != 0;
    const auto t0 = ps2::hitch::Clock::now();
    const bool got = SDL_PollEvent(&e) != 0;
    const double ms = ps2::hitch::ms_since(t0);
    if (ms > ps2::hitch::threshold_ms() / 3)
        std::fprintf(stderr, "[hitch] SDL_PollEvent took %.1f ms (it returned %s, event type 0x%x)%s", ms, got ? "an event" : "nothing", got ? e.type : 0u, "\n");
    return got;
}

struct EventTimer {
    Uint32 type;
    ps2::hitch::Clock::time_point t0 = ps2::hitch::on() ? ps2::hitch::Clock::now() : ps2::hitch::Clock::time_point{};
    ~EventTimer() {
        if (!ps2::hitch::on()) return;
        const double ms = ps2::hitch::ms_since(t0);
        if (ms > ps2::hitch::threshold_ms() / 3) std::fprintf(stderr, "[hitch] handling the event of type 0x%x took %.1f ms%s", type, ms, "\n");
    }
};

void poll() {
    if (unsigned request = ps2::rta_resize.exchange(0)) {
        display::width=request&0xffff;
        display::height=(request>>16)&0x3fff;
        display::apply(request>>30,true);
        if (g_renderer && g_tex_w) SDL_RenderSetLogicalSize(g_renderer,g_tex_w,int(g_tex_w/ps2::display_aspect()+.5f));
    }
    window_stage("window thread: starting a pass of poll()");
    if (!g_script.empty()) play_pad_script();
    ps2::quick_watchdog();
    take_key_card_answer();
    const bool wasChatting=chatting;
    const auto previousDraft=chatDraft;
    const auto previousOffset=chatWindow.offset;
    // Allow the disc handler to become ready again after a brief interruption.
    static Uint32 lastChatReady=0;
    const Uint32 chatNow=SDL_GetTicks();
    if(!chatting || can_chat())lastChatReady=chatNow;
    if(chatting && (draftSession!=ps2::room::onlineChat.session ||
                    g_menu.is_open() || chatNow-lastChatReady>=500))cancel_chat();
    if(ps2::room::resetChat.exchange(false)){
        g_keys.inputs[keymap::Chat]={SDL_SCANCODE_F6};
        write_key_lines({keymap::Chat});
    }
    {
        std::lock_guard guard(ps2::room::chatLabelLock);
        ps2::room::chatLabel=keymap::keys_text(g_keys,keymap::Chat);
    }
    // Join codes accept typed digits and mouse navigation at the same time.
    const bool editingText=chatting || ps2::room::editingProfile || ps2::room::naming>=0;
    const bool typing=editingText || ps2::room::enteringCode;
    if(typing && !SDL_IsTextInputActive())SDL_StartTextInput();
    ps2::pointer::keyboardSeat=separateKeyboard ?
        unsigned(std::find(seatDevice,seatDevice+4,keyboardDevice)-seatDevice) : 0;
    const bool hadMenu=menuPointer.active;
    static const bool padOnly=ps2::os::env("RTA_PAD_EXCLUSIVE")=="1";
    menuPointer.update(g_window && !editingText && !ps2::room::captureChat && !g_menu.is_open() &&
        !g_card.state.load() && (!padOnly || separateKeyboard || !seatPad(0)) &&
        (SDL_GetWindowFlags(g_window)&SDL_WINDOW_INPUT_FOCUS),ps2::frames_run());
    if(hadMenu!=menuPointer.active)apply_mouse_mode();
    SDL_Event e;
    while (timed_poll_event(e)) {
        window_stage("handling a window event");
        const EventTimer event_timer{e.type};
        if ((e.type == SDL_MOUSEMOTION && (e.motion.xrel || e.motion.yrel)) ||
            e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEWHEEL) {
            cursorHiddenByPad = false;
            if (g_menu.is_open()) SDL_ShowCursor(SDL_ENABLE);
        } else if (e.type == SDL_CONTROLLERBUTTONDOWN ||
                   (g_menu.is_open() && e.type == SDL_CONTROLLERAXISMOTION && std::abs(e.caxis.value) > 11000)) {
            cursorHiddenByPad = true;
            if (g_menu.is_open()) SDL_ShowCursor(SDL_DISABLE);
        }
        if (e.type == SDL_QUIT) {
            ps2::flush_memory_card();  // right away: a save made a moment ago must not wait for the emulation to wind down
            ps2::halt("window closed");
            close_menu("the window was closed");  // a game that waits for the menu must go on to see the halt
        }
        if (g_pad_log && (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_CONTROLLERBUTTONUP)) {
            const auto button = static_cast<SDL_GameControllerButton>(e.cbutton.button);
            const char *name = SDL_GameControllerGetStringForButton(button);
            std::fprintf(stderr, "[pad] SDL id %d button %s %s\n", int(e.cbutton.which),
                         name ? name : "unknown", e.type == SDL_CONTROLLERBUTTONDOWN ? "down" : "up");
        }
        if(ps2::room::captureChat){
            int input=0;
            if(e.type==SDL_KEYDOWN){
                if(e.key.repeat)continue;
                input=e.key.keysym.scancode;textHeld[input]=true;
                if(input==SDL_SCANCODE_ESCAPE){ps2::room::captureChat=false;continue;}
            }else if(e.type==SDL_MOUSEBUTTONDOWN)input=mouse_input(e.button.button);
            else if(e.type==SDL_MOUSEWHEEL)input=e.wheel.y>0?keymap::kWheelUp:keymap::kWheelDown;
            if(input){
                g_keys.inputs[keymap::Chat]={input};
                write_key_lines({keymap::Chat});
                ps2::room::captureChat=false;
                continue;
            }
        }
        if (!g_menu.is_open() && text_event(e)) continue;
        if(!g_menu.is_open() && menuPointer.event(g_window,e,ps2::display_aspect())){
            ps2::prompts::keyboard=true;
            continue;
        }
#ifndef PS2_CHAMPIONS_WINDOW
        if (menu_event(e)) continue;
#endif
        if (ps2::room::enteringAddress && e.type==SDL_KEYDOWN && !e.key.repeat &&
            e.key.keysym.scancode==SDL_SCANCODE_V && (e.key.keysym.mod & KMOD_CTRL)) {
            char *text=SDL_GetClipboardText();
            unsigned a,b,c,d;
            char extra;
            if (text && std::sscanf(text,"%3u.%3u.%3u.%3u %c",&a,&b,&c,&d,&extra)==4 &&
                a && a<=255 && b<=255 && c<=255 && d<=255)
                ps2::room::pastedIP=(a<<24)|(b<<16)|(c<<8)|d;
            else set_notice("Copy a valid IPv4 address first");
            SDL_free(text);
            continue;
        }
#ifdef PS2_GPU
        if(e.type==SDL_KEYDOWN && e.key.keysym.scancode==SDL_SCANCODE_F12 && !e.key.repeat){
            if(!screenshotJob.valid() && !captureRequested){
                if(g_gpu_present)captureScreenshot();
                else captureRequested=true;
            }
        }
#endif
        if (e.type == SDL_KEYDOWN && e.key.keysym.scancode == SDL_SCANCODE_F11 && !e.key.repeat) toggle_fullscreen();
        auto& travel=ps2::campaign::kelethin;
        if(e.type==SDL_KEYDOWN && !e.key.repeat && !g_menu.is_open() && travel.selected && !travel.trips.empty() &&
           !travel.destination() && (e.key.keysym.scancode==SDL_SCANCODE_PAGEUP ||
                                     e.key.keysym.scancode==SDL_SCANCODE_PAGEDOWN)){
            unsigned n=unsigned(travel.trips.size());
            travel.choice=(travel.choice.load()+(e.key.keysym.scancode==SDL_SCANCODE_PAGEUP?n-1:1))%n;
            continue;
        }
        // F1 the quick menu (menu_event), F9 "something is wrong here" (the game's own buttons: keys.ini,
        // host/keymap.cpp); a help key of the player's own shows the key card at once
        if (e.type == SDL_KEYDOWN && !e.key.repeat) {
            if (is_help_key(e.key.keysym.scancode))
                show_key_card((std::string("key ") + SDL_GetScancodeName(e.key.keysym.scancode) + " went down").c_str());
            if (e.key.keysym.scancode == SDL_SCANCODE_F2) cycle_look();
            if (e.key.keysym.scancode == SDL_SCANCODE_F9) ps2::request_report();
        }
        if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && g_gpu_present) {
            int w = 0, h = 0;
            SDL_GetWindowSizeInPixels(g_window, &w, &h);
            ps2::resize_window(static_cast<std::uint32_t>(w), static_cast<std::uint32_t>(h));
        }
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_EXPOSED) && g_overlay_on)
            menu_paint();  // the panel for the new size
        if (e.type == SDL_WINDOWEVENT && (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED || e.window.event == SDL_WINDOWEVENT_FOCUS_LOST)) {
            if (e.window.event == SDL_WINDOWEVENT_FOCUS_GAINED) {
                g_focus_gained_ticks = SDL_GetTicks();
                reload_keys_if_changed();
            }
            apply_mouse_mode();
        }
        if (e.type == SDL_MOUSEMOTION && g_keys.mouse_stick) {
            g_mouse_sum_x += e.motion.xrel;
            g_mouse_sum_y += e.motion.yrel;
        }
        if (e.type == SDL_MOUSEWHEEL) {
            // a turn of the wheel is a press of about a tenth of a second, which the game sees for a few frames
            (e.wheel.y > 0 ? g_wheel_up_until : g_wheel_down_until) = SDL_GetTicks() + 100;
        }
        if (e.type == SDL_CONTROLLERDEVICEADDED) open_pad(e.cdevice.which);
        if (e.type == SDL_CONTROLLERDEVICEREMAPPED && promptPad &&
            SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(promptPad)) == e.cdevice.which)
            select_prompt_pad(promptPad);
        if (e.type == SDL_CONTROLLERDEVICEREMOVED) close_pad(e.cdevice.which);
        if (e.type == SDL_JOYDEVICEADDED && !SDL_IsGameController(e.jdevice.which))
            std::fprintf(stderr, "[pad] %s is not used: SDL knows no button layout for it (docs/sound-pad.md: gamecontrollerdb.txt)\n",
                         or_unknown(SDL_JoystickNameForIndex(e.jdevice.which)));
    }
    ps2::comfort::updateFocus(g_window);
    window_stage("reading the controllers");
    const auto after_events = ps2::hitch::on() ? ps2::hitch::Clock::now() : ps2::hitch::Clock::time_point{};
    // Match the serialized party order when a guest leaves a middle seat.
    if (unsigned change = ps2::rtaVacatedSeat.exchange(0)) {
        unsigned seat = change & 255, last = change >> 8;
        if (seat && seat < last && last < 4) {
            std::rotate(seatDevice + seat, seatDevice + seat + 1, seatDevice + last + 1);
            std::fprintf(stderr, "[party] moved controller %u to seat %u\n", seat + 1, last + 1);
        }
    }
    // The Champions caption is fixed, so use the in-game notice layer.
    static bool warnedCharacter=false;
    bool mismatch=(ps2::room::nativeEvents.load() & 512u)!=0;
    if (const char* notice=ps2::room::roomNotice.exchange(nullptr)) {
        g_note_text=notice;
        const bool saved=g_note_text=="Game saved" || g_note_text=="Checkpoint saved";
        g_note_until=SDL_GetTicks()+(saved ? 2000 : 6500);
        if(!g_menu.is_open())menu_paint(false);
    } else if(mismatch && !warnedCharacter){
        g_note_text="Character mismatch - rejoin before saving";
        g_note_until=SDL_GetTicks()+6500;
        if(!g_menu.is_open())menu_paint(false);
    }
#ifdef PS2_GPU
    if(screenshotJob.valid() && screenshotJob.wait_for(std::chrono::seconds(0))==std::future_status::ready){
        bool ok=false;
        try{ok=screenshotJob.get();}catch(...){}
        set_notice(ok?"Screenshot saved":"Could not save screenshot");
    }
#endif
    if(auto code=ps2::room::copyRoomCode.exchange(0)){
        set_notice(SDL_SetClipboardText(std::to_string(code).c_str())==0?"Room code copied":"Couldn't copy room code");
    }
    auto& mailbox=ps2::room::onlineChat;
    bool repaintChat=chatWindow.expire(chatNow);
    if(chatWindow.session!=mailbox.session){
        chatWindow={};
        sentChat.clear();savedDraft.clear();recallIndex=0;
        chatWindow.session=mailbox.session.load();
        repaintChat=true;
    }
    chatWindow.local=mailbox.local.load();
    for(;;){
        auto line=mailbox.nextLine();
        if(line.empty())break;
        const auto clock=std::time(nullptr);
        char stamp[6]{};
        if(auto local=std::localtime(&clock))std::strftime(stamp,sizeof stamp,"%H:%M",local);
        chatWindow.receive({line.seat,std::move(line.name),std::move(line.text),stamp},chatNow);
        repaintChat=true;
    }
    if(repaintChat)menu_paint(false);
    warnedCharacter=mismatch;
    pollAssignment();
    for (int port = 0; port < 4; ++port) poll_port(port);
    if(g_window && !g_menu.is_open() && !g_card.state.load())
        menuPointer.show(g_window,ps2::prompts::keyboard && !cursorHiddenByPad);
    if(wasChatting!=chatting || previousDraft!=chatDraft || previousOffset!=chatWindow.offset)menu_paint(false);
    show_notice();
    if (g_menu_redraw) menu_show_again();
    if (ps2::hitch::on() && ps2::hitch::ms_since(after_events) > ps2::hitch::threshold_ms() / 3)
        std::fprintf(stderr, "[hitch] reading the controllers and the notice took %.1f ms%s", ps2::hitch::ms_since(after_events), "\n");
}

void show_pixels(const std::uint32_t *rgba, std::uint32_t w, std::uint32_t h) {
    if (w != g_tex_w || h != g_tex_h) {
        if (g_texture) SDL_DestroyTexture(g_texture);
        g_texture = SDL_CreateTexture(g_renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STREAMING, static_cast<int>(w), static_cast<int>(h));
        SDL_RenderSetLogicalSize(g_renderer, static_cast<int>(w), int(w / ps2::display_aspect() + .5f));
        g_tex_w = w;
        g_tex_h = h;
    }
    SDL_UpdateTexture(g_texture, nullptr, rgba, static_cast<int>(w * 4));
    SDL_RenderClear(g_renderer);
    SDL_RenderCopy(g_renderer, g_texture, nullptr, nullptr);
    draw_menu_sdl();
    present_sdl();
}

void present() {
    if (g_gpu_present) {
        ps2::present_frame();
        return;
    }
    std::uint32_t w = 0, h = 0;
    if (ps2::display_frame(g_pixels, w, h)) show_pixels(g_pixels.data(), w, h);
}

double audio_seconds() { return static_cast<double>(SDL_GetPerformanceCounter()) / static_cast<double>(SDL_GetPerformanceFrequency()); }

double queued_ms() { return g_pipe ? g_pipe->queued_ms() : 0.0; }  // the game's sound waiting for the device, in milliseconds of game time

void write_audio_dumps();
void note_audio();

// PS2_NO_LIMIT=1 (docs/speed.md): a window run goes as fast as it can, with no wait for the sound device and no wait for the clock, to
// measure what the processor threads and the graphics chip can do. The sound plays out of step (it is dropped when it runs too far
// behind). Off unless set; "0" counts as off.
bool no_limit() {
    static const bool on = [] {
        const std::string value = ps2::os::env("PS2_NO_LIMIT");
        const bool set = !value.empty() && value != "0";
        if (set) std::fprintf(stderr, "[pace] PS2_NO_LIMIT is set: the game runs with no speed limit; the sound plays out of step\n");
        return set;
    }();
    return on;
}

// PS2_PACE=audio: the sound device paces the game (the game waits while more than ~80 ms of sound is waiting), as before. A device
// that takes its sound in large blocks (wireless headsets over WASAPI) then makes the frames uneven: seven of 20 ms, one of 30 ms, one
// of 3 ms, about six times a second (measured with Urban Reign and a Corsair HS80), which shows as judder in every camera pan even
// at a steady 50 fps. By default the clock paces the game instead, one frame every 1/50 or 1/60 s, and the sound only steers that
// clock: frames up to 1% longer while more sound than kSteerMs is waiting, up to 1% shorter while less. The sound stretcher still
// covers a game that runs slow.
bool audio_paced() {
    static const bool on = ps2::os::env("PS2_PACE") == "audio";
    return on;
}

constexpr double kSteerMs = 90.0;  // the sound the clock-paced game keeps waiting for the device: enough that a device taking large blocks does not dip it under the stretcher's gap guard (~45 ms with a 20 ms frame), which would stretch the sound for no reason

// Waits until the performance counter reaches `target`: sleeps while more than 2 ms are left, then spins, for a frame edge within
// a few microseconds (SDL_Delay alone wakes up to a millisecond late, which is the unevenness this is meant to remove).
void wait_until(std::uint64_t target) {
    const std::uint64_t frequency = SDL_GetPerformanceFrequency();
    for (;;) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        if (now >= target) return;
        const double left_ms = static_cast<double>(target - now) * 1000.0 / static_cast<double>(frequency);
        if (left_ms > 2.0) SDL_Delay(static_cast<Uint32>(left_ms - 1.5));
        else std::this_thread::yield();
    }
}

void pace() {
    static champions::platform::SimulationClock simulation;
    const bool pal=champions::room::palClock(ps2::g_options.pal);
    if(!g_last)simulation={};
    if (no_limit()) return;
    static bool stuck = false;  // the device took no sound for a second; the clock paces the game until it takes some again
    if (g_audio && !audio_paced() && !stuck) {
        g_pipe->frame(audio_seconds(), ps2::visual::nativeStartup);
        const double started = audio_seconds();
        const double frequency = static_cast<double>(SDL_GetPerformanceFrequency());
        const double steer = std::clamp((g_pipe->queued_ms() - kSteerMs) / kSteerMs * 0.02, -0.01, 0.01);
        const auto period = static_cast<std::uint64_t>(frequency / (pal ? 50.0 : 60000.0 / 1001.0) * (1.0 + steer));
        const std::uint64_t now = SDL_GetPerformanceCounter();
        // more than two frames behind (a load, a hold): start counting again from now rather than rushing to catch up
        if(ps2::visual::nativeStartup){
            g_last=simulation.next(now,SDL_GetPerformanceFrequency(),pal,steer);
            if(g_last>now)wait_until(g_last);
        }else if (g_last && now < g_last + 2 * period) {
            g_last += period;
            wait_until(g_last);
        } else {
            g_last = now;
        }
        // a device that takes far less than the game makes (or none at all) must still hold the game: the old wait, as a ceiling
        const double hold = audio_seconds();
        while (g_pipe->queued_ms() > 3.0 * kSteerMs && audio_seconds() - hold < 1.0) SDL_Delay(1);
        const double waited = audio_seconds() - started;
        g_pipe->note_wait(waited);
        note_audio();
        if (audio_seconds() - hold >= 1.0) {
            std::fprintf(stderr, "[audio] the sound device took no sound for a second (unplugged?); the clock paces the game until it does\n");
            stuck = true;
        }
        return;
    }
    if (g_audio && !(stuck && g_pipe->full())) {
        // The audio device clock paces emulation: wait while more than ~80 ms of sound is waiting. The pipe times the game between
        // the frames (how much it slows down decides how much the sound is stretched) and does not count this wait as slowness.
        g_pipe->frame(audio_seconds());
        const double started = audio_seconds();
        while (g_pipe->full() && audio_seconds() - started < 1.0) SDL_Delay(1);  // at most a second: a stopped device must not hold the game
        const double waited = audio_seconds() - started;
        g_pipe->note_wait(waited);
        note_audio();
        if (!stuck && waited >= 1.0) std::fprintf(stderr, "[audio] the sound device took no sound for a second (unplugged?); the clock paces the game until it does\n");
        stuck = waited >= 1.0;
        return;
    }
    const std::uint64_t frequency = SDL_GetPerformanceFrequency();
    const std::uint64_t period = pal ? frequency / 50 : frequency * 1001 / 60000;  // NTSC fields are 59.94 a second (system.cpp, frame_cycles)
    const std::uint64_t now = SDL_GetPerformanceCounter();
    if(ps2::visual::nativeStartup){
        g_last=simulation.next(now,frequency,pal);
        if(g_last>now)wait_until(g_last);
    }else if (g_last && now - g_last < period) {
        SDL_Delay(static_cast<Uint32>((period - (now - g_last)) * 1000 / frequency));
        g_last += period;
    } else {
        g_last = now;
    }
}

double process_cpu_seconds() {
#ifdef _WIN32
    FILETIME created, exited, kernel, user;
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    const auto ticks = [](const FILETIME &t) { return static_cast<double>((static_cast<std::uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime); };
    return (ticks(kernel) + ticks(user)) / 1e7;
#else
    rusage usage{};
    getrusage(RUSAGE_SELF, &usage);
    return static_cast<double>(usage.ru_utime.tv_sec + usage.ru_stime.tv_sec) + static_cast<double>(usage.ru_utime.tv_usec + usage.ru_stime.tv_usec) / 1e6;
#endif
}

double resident_mb() {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS counters{};
    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters);
    return static_cast<double>(counters.WorkingSetSize) / (1024.0 * 1024.0);
#elif defined(__APPLE__)
    mach_task_basic_info_data_t info{};
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) != KERN_SUCCESS) return 0.0;
    return static_cast<double>(info.resident_size) / (1024.0 * 1024.0);
#else
    long pages = 0, resident = 0;
    if (std::FILE *f = std::fopen("/proc/self/statm", "r")) {
        if (std::fscanf(f, "%ld %ld", &pages, &resident) != 2) resident = 0;
        std::fclose(f);
    }
    return static_cast<double>(resident) * static_cast<double>(sysconf(_SC_PAGESIZE)) / (1024.0 * 1024.0);
#endif
}

void show_speed() {
    static std::uint64_t start = 0, frames = 0;
    static double cpu_start = 0.0, gpu_start = 0.0;
    const std::uint64_t now = SDL_GetPerformanceCounter();
    const int cur_scale = static_cast<int>(ps2::video_scale());
    if (cur_scale != g_scale_now) {
        g_scale_now = g_scale_next = g_keys.scale = cur_scale;
        rewrite_keys_file([cur_scale](const std::string &t) { return keymap::with_scale(t, cur_scale); }, "resolution");
    }
#ifdef PS2_CHAMPIONS_WINDOW
    return;  // Scale persistence above still runs. FPS is an optional in-game overlay.
#endif
    if (!start) {
        start = now;
        cpu_start = process_cpu_seconds();
        gpu_start = ps2::gpu_busy_ms();
    }
    ++frames;
    const double seconds = static_cast<double>(now - start) / static_cast<double>(SDL_GetPerformanceFrequency());
    if (seconds < 1.0) return;
    const double cpu = process_cpu_seconds(), gpu = ps2::gpu_busy_ms();
    char title[192];
    const double queued = queued_ms();
    char stretched[40] = "";  // "audio 62 ms" is the game's sound waiting; when it is played slower, by how much
    if (g_pipe && g_pipe->tempo() < 0.995) std::snprintf(stretched, sizeof stretched, ", stretched x%.1f", 1.0 / g_pipe->tempo());
    std::snprintf(title, sizeof title, "ps2-native-recomp  %.1f fps  CPU %.0f%%  GPU %.0f%%  RAM %.0f MB  audio %.0f ms%s", static_cast<double>(frames) / seconds,
                  (cpu - cpu_start) / seconds * 100.0, (gpu - gpu_start) / (seconds * 10.0), resident_mb(), queued, stretched);
    g_speed_title = title;
    refresh_title();
    start = now;
    frames = 0;
    cpu_start = cpu;
    gpu_start = gpu;
}

// PS2_PRESENT_LOG=1: once a second, how long the emulation thread waited per frame for the window thread (post_present: the
// window thread is two pictures behind) and for the sound (pace), and how the window thread's time was spent (docs/speed.md).
struct WaitLog {
    using Clock = std::chrono::steady_clock;
    bool on = std::getenv("PS2_PRESENT_LOG") != nullptr;
    Clock::time_point since = Clock::now();
    double post = 0, sound = 0, seen_working = 0, seen_idle = 0;
    std::atomic<double> working{0}, idle{0};  // written by the window thread, read by the emulation thread
    std::uint32_t frames = 0;
    static double ms(Clock::time_point from) { return std::chrono::duration<double, std::milli>(Clock::now() - from).count(); }
    void emulation_frame() {
        if (++frames < 60) return;
        const double seconds = std::chrono::duration<double>(Clock::now() - since).count();
        std::fprintf(stderr, "[waits] %.1f frames/s; emulation thread per frame: waiting for the window thread %.2f ms, for the sound %.2f ms; window thread per second: rendering %.0f ms, no work %.0f ms\n",
                     frames / seconds, post / frames, sound / frames, (working.load() - seen_working) / seconds, (idle.load() - seen_idle) / seconds);
        since = Clock::now();
        post = sound = 0;
        seen_working = working.load();
        seen_idle = idle.load();
        frames = 0;
    }
};
WaitLog &waits() {  // made on first use, not when the program loads, so switches.txt can set PS2_PRESENT_LOG
    static WaitLog log;
    return log;
}

// PS2_FRAME_LOG=<file>: one line per emulated frame, to find what happens when a scene suddenly gets slow (docs/speed.md, the arena).
// Columns: frame number, milliseconds since the previous frame, CPU milliseconds all the threads used meanwhile, milliseconds the emulation
// thread waited for the window thread and for the sound, shapes drawn, vector programs run by the slow interpreter, sound queued (ms).
struct FrameLog {
    std::FILE *file = nullptr;
    std::uint64_t last_counter = 0, last_prims = 0, last_interpreted = 0;
    double last_cpu = 0;
    FrameLog() {
        const std::string path = ps2::os::env("PS2_FRAME_LOG");
        if (!path.empty()) {
            file = ps2::os::open(path, "w");
            if (file) std::fprintf(file, "frame wall_ms cpu_ms wait_window_ms wait_sound_ms shapes interpreted audio_ms\n");
        }
    }
    void frame(double wait_window_ms, double wait_sound_ms, double queued_ms) {
        const std::uint64_t now = SDL_GetPerformanceCounter();
        const double cpu = process_cpu_seconds();
        const std::uint64_t prims = ps2::primitives_drawn(), interpreted = ps2::vu1_interpreted_calls();
        if (last_counter)
            std::fprintf(file, "%llu %.2f %.2f %.2f %.2f %llu %llu %.0f\n", static_cast<unsigned long long>(ps2::frames_run()),
                         static_cast<double>(now - last_counter) * 1000.0 / static_cast<double>(SDL_GetPerformanceFrequency()), (cpu - last_cpu) * 1000.0,
                         wait_window_ms, wait_sound_ms, static_cast<unsigned long long>(prims - last_prims), static_cast<unsigned long long>(interpreted - last_interpreted), queued_ms);
        last_counter = now;
        last_cpu = cpu;
        last_prims = prims;
        last_interpreted = interpreted;
        if (ps2::frames_run() % 60 == 0) std::fflush(file);
    }
};
FrameLog &frame_log() {  // made on first use, so switches.txt can set PS2_FRAME_LOG
    static FrameLog log;
    return log;
}

void on_vblank() {
    show_speed();
    poll();
    present();
    pace();
    if (frame_log().file) frame_log().frame(0.0, 0.0, queued_ms());
    if (g_menu.is_open()) {  // the quick menu: this thread is the window's too, so it answers the window while the game waits
        const double since = audio_seconds();
        while (g_menu.is_open()) {
            poll();
            SDL_Delay(10);
        }
        if (g_pipe) g_pipe->note_wait(audio_seconds() - since);  // the wait is no slowness of the game: no stretched sound after it
        g_last = 0;
    }
}

// The quick menu with threads: the emulation thread waits here, at the end of its frame, until the menu closes.
void hold_for_menu() {
    if (!g_menu_hold.load(std::memory_order_acquire)) return;
    const double since = audio_seconds();
    while (g_menu_hold.load(std::memory_order_acquire)) std::this_thread::sleep_for(std::chrono::milliseconds(2));
    if (g_pipe) g_pipe->note_wait(audio_seconds() - since);  // the wait is no slowness of the game: no stretched sound after it
    g_last = 0;
}

// PS2_AUDIO_DUMP=<file.wav>: the sound exactly as the stretcher hands it to the sound device (no silence where it ran short),
// PS2_AUDIO_HEARD=<file.wav>: what the speaker got, silence included. 48000 Hz 16-bit stereo. The header is brought up to date
// about once a second, so a run that is killed keeps a file that plays up to there.
class WavOut {
public:
    ~WavOut() { close(); }
    bool open(const std::string &path) {
        file_ = ps2::os::open(path, "wb");
        if (!file_) std::fprintf(stderr, "[audio] cannot write %s\n", path.c_str());
        path_ = path;
        if (file_) header();
        return file_ != nullptr;
    }
    void write(const std::int16_t *samples, std::size_t frames) {
        if (!file_ || frames_ + frames > (0xFFFFFFFFull - 36) / 4) return;
        std::fwrite(samples, 4, frames, file_);
        frames_ += frames;
        if (frames_ - synced_ >= 48000) header();
    }
    void close() {
        if (!file_) return;
        header();
        std::fclose(file_);
        file_ = nullptr;
        std::fprintf(stderr, "[audio] wrote %llu samples (%.2f s) to %s\n", static_cast<unsigned long long>(frames_), static_cast<double>(frames_) / 48000.0, path_.c_str());
    }

private:
    void header() {
        const std::uint32_t bytes = static_cast<std::uint32_t>(frames_ * 4);
        const std::uint32_t words[] = {0x46464952u, 36 + bytes, 0x45564157u, 0x20746D66u, 16, 0x00020001u, 48000, 48000 * 4, 0x00100004u, 0x61746164u, bytes};
        std::fseek(file_, 0, SEEK_SET);
        std::fwrite(words, 4, sizeof words / 4, file_);
        std::fseek(file_, 0, SEEK_END);
        std::fflush(file_);
        synced_ = frames_;
    }
    std::FILE *file_ = nullptr;
    std::string path_;
    std::uint64_t frames_ = 0, synced_ = 0;
};

WavOut g_dump, g_heard;

// PS2_AUDIO_PUSHLOG=<file>: when the sound chip pushed its sound and when each video frame ended (time in seconds, kind and size, waiting
// ms, frame), written at the end. tests/stretch_test.cpp replay <file> runs the sound pipe on the real timing (docs/sound.md).
struct PushLog {
    struct Row {
        double time;
        int kind, frames;
        float waiting;
        unsigned frame;
    };
    std::vector<Row> rows;
    std::string path = ps2::os::env("PS2_AUDIO_PUSHLOG");
    void add(int kind, int frames, double now) {
        if (!path.empty()) rows.push_back({now, kind, frames, static_cast<float>(queued_ms()), static_cast<unsigned>(ps2::frames_run())});
    }
    void write() {
        if (path.empty()) return;
        if (std::FILE *f = ps2::os::open(path, "w")) {
            for (const Row &r : rows) std::fprintf(f, "%.6f %d %.1f %u\n", r.time, r.kind * 100000 + r.frames, static_cast<double>(r.waiting), r.frame);
            std::fclose(f);
        }
        path.clear();
    }
};
PushLog &pushlog() {  // made on first use, so switches.txt can set PS2_AUDIO_PUSHLOG
    static PushLog log;
    return log;
}

struct Tone {
    int hz, ms;
};
constexpr Tone kBeepSaved[] = {{1047, 90}};
constexpr Tone kBeepLoaded[] = {{784, 80}, {0, 40}, {1047, 80}};
constexpr Tone kBeepReport[] = {{1047, 70}, {0, 40}, {784, 70}, {0, 40}, {523, 110}};
constexpr Tone kBeepTrouble[] = {{196, 300}};
bool g_beep_running = false;

// Adds the tone that was asked for to the game's sound (48000 Hz stereo), in place. Runs on the sound device's thread.
void mix_beep(std::int16_t *samples, std::size_t frames) {
    static const Tone *seq = nullptr;
    static std::size_t count = 0, index = 0;
    static int left = 0, total = 0;
    static double phase = 0.0;
    if (const int kind = g_beep_request.exchange(0)) {
        seq = kind == 1 ? kBeepSaved : kind == 2 ? kBeepLoaded : kind == 3 ? kBeepReport : kBeepTrouble;
        count = kind == 1 ? std::size(kBeepSaved) : kind == 2 ? std::size(kBeepLoaded) : kind == 3 ? std::size(kBeepReport) : std::size(kBeepTrouble);
        index = 0;
        total = left = seq[0].ms * 48;
        phase = 0.0;
    }
    g_beep_running = seq != nullptr;
    for (std::size_t i = 0; seq && i < frames; ++i) {
        while (left == 0) {
            if (++index >= count) {
                seq = nullptr;
                g_beep_running = false;
                return;
            }
            total = left = seq[index].ms * 48;
            phase = 0.0;
        }
        const int position = total - left--;
        if (!seq[index].hz) continue;
        const double ramp = std::min({1.0, position / 240.0, left / 240.0});  // 5 ms in and out, so the tone does not click
        const int v = static_cast<int>(std::sin(phase) * ramp * 3500.0);
        phase += 2.0 * 3.14159265358979 * seq[index].hz / 48000.0;
        for (int ch = 0; ch < 2; ++ch) samples[i * 2 + ch] = static_cast<std::int16_t>(std::clamp(samples[i * 2 + ch] + v, -32768, 32767));
    }
}

// The sound chip's batches of 32 frames arrive here on the emulation thread.
void queue_audio(const std::int16_t *samples, std::size_t frames) {
    const double now = audio_seconds();
    pushlog().add(0, static_cast<int>(frames), now);
    g_pipe->push(samples, frames, now);
}

// The sound device asks for its next block (its own thread): the pipe hands over the game's sound, stretched when the game is slow,
// and the tone for F9 is mixed on top.
void audio_callback(void *, Uint8 *stream, int length) {
    static thread_local bool named = false;  // the sound device's own thread
    if (!named) {
        named = true;
        ps2::crash::enter_thread(ps2::crash::Thread::Sound);
    }
    ps2::crash::test_poll(ps2::crash::Thread::Sound);
    auto *samples = reinterpret_cast<std::int16_t *>(stream);
    const auto frames = static_cast<std::size_t>(length) / 4;
    g_pipe->render(samples, frames, audio_seconds(), mix_beep);
    static thread_local ps2::comfort::FocusGain gain;
    gain.apply(samples, frames);
}

void write_audio_dumps() {
    static std::vector<std::int16_t> chunk;
    if (g_pipe->device_tap.on) {
        chunk.clear();
        g_pipe->device_tap.take(chunk);
        g_dump.write(chunk.data(), chunk.size() / 2);
    }
    if (g_pipe->heard_tap.on) {
        chunk.clear();
        g_pipe->heard_tap.take(chunk);
        g_heard.write(chunk.data(), chunk.size() / 2);
    }
}

// once per video frame (from pace): the dump files, and a line when the sound had to stop for lack of sound
void note_audio() {
    static std::uint64_t seen = 0, last_report = 0;
    write_audio_dumps();
    pushlog().add(1, 0, audio_seconds());
    const std::uint64_t dry = g_pipe->stats().dry;
    const std::uint64_t now = SDL_GetPerformanceCounter();
    if (dry > seen && (!last_report || now - last_report > 5 * SDL_GetPerformanceFrequency())) {
        std::fprintf(stderr, "[audio] the sound ran dry at frame %llu (%llu times so far): the game runs slower than real time%s\n", static_cast<unsigned long long>(ps2::frames_run()),
                     static_cast<unsigned long long>(dry), g_pipe->config().stretch ? " than the sound can be stretched to" : "");
        last_report = now;
    }
    seen = dry;
}

// at the end of a window run: how much sound the game made, how it was played, and how much silence there was
void finish_audio() {
    if (g_audio && g_pipe) {
        SDL_CloseAudioDevice(g_audio);  // the device thread stops here
        g_audio = 0;
        write_audio_dumps();
        const ps2sound::PipeStats s = g_pipe->stats();
        const double wall = s.first >= 0.0 ? s.last - s.first : 0.0;
        std::fprintf(stderr, "[audio] the device got %.2f s of sound in %.2f s; the queue ran dry %llu times (about %.2f s of silence in between), %llu samples dropped\n",
                     static_cast<double>(s.pushed) / 48000.0, wall, static_cast<unsigned long long>(s.dry), static_cast<double>(s.silence) / 48000.0,
                     static_cast<unsigned long long>(s.dropped));
        if (g_pipe->config().stretch)
            std::fprintf(stderr, "[audio] stretching: %.2f s of game sound played as %.2f s, %.2f s of that stretched (slowest tempo x%.2f; %.2f s at the limit of x%.1f, where it runs dry like without stretching)\n",
                         s.consumed / 48000.0, static_cast<double>(s.played) / 48000.0, static_cast<double>(s.stretched) / 48000.0, 1.0 / s.slowest,
                         static_cast<double>(s.at_cap) / 48000.0, g_pipe->config().max_ratio);
        else
            std::fprintf(stderr, "[audio] stretching is off (PS2_AUDIO_STRETCH=0)\n");
        pushlog().write();
        g_dump.close();
        g_heard.close();
    }
}

}

void poll_input() { poll(); }

// Headless tests supply mapped actions, after the SDL bindings stage.
void replay_input_activity(unsigned keys, unsigned buttons) {
    static bool initialized=false;
    if(!initialized){
        // Replays can test remapped legends without writing defaults or applying video settings.
        auto path=ps2::os::env("PS2_KEYS");
        std::string text;
        if(!path.empty() && read_key_file(path,text)){
            std::vector<std::string> problems;
            keymap::parse(text,g_keys,problems);
            for(auto& problem:problems)std::fprintf(stderr,"[input-replay] %s\n",problem.c_str());
        }
        publish_prompt_keys();
        initialized=true;
    }
    const int axes[6]{};
    const bool before=ps2::prompts::keyboard.load();
    sample_prompt_activity(0,keys,buttons,axes);
    if(before!=ps2::prompts::keyboard.load())
        std::fprintf(stderr,"[input-replay] prompts=%s\n",before?"pad":"keyboard");
}

#include "campaign_game.hpp"

// Between open_window and run_window the runner loads what earlier runs compiled (the live vector programs and translated code windows,
// main.cpp). That can take long: on one player's PC a single library of the cache took 11 s to load (a virus scanner most likely) and the
// window took no message for about a minute. Windows marks such a window "not responding" after 5 s and ends the program when it is clicked
// (exit code CFFFFFFF, no crash line in the log). So the work runs on a helper thread (with the emulation's big stack)
// while this thread lets SDL take the window's messages. SDL_PumpEvents only queues the events: a close request waits in the queue for
// run_window, which handles it as usual.
void while_window_answers(const std::function<void()> &work) {
    std::atomic<bool> finished{false};
    ps2::host::BigStackThread helper([&] {
        work();
        finished.store(true);
    });
    while (!finished.load()) {
        SDL_PumpEvents();
        ps2::comfort::updateFocus(g_window);
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    helper.join();
}

bool open_window(bool fullscreen, bool restoring) {
#ifdef _WIN32
    // Preset sizes and the GPU surface use physical pixels, including on scaled desktops.
    SDL_SetHintWithPriority(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2", SDL_HINT_OVERRIDE);
    SDL_SetHintWithPriority(SDL_HINT_WINDOWS_DPI_SCALING, "0", SDL_HINT_OVERRIDE);
#endif
    const std::string script = ps2::os::env("PS2_PAD_SCRIPT"), pad_log = ps2::os::env("PS2_PAD_LOG"), no_beep = ps2::os::env("PS2_NO_BEEP");
    g_beep_on = no_beep.empty() || no_beep == "0";
    g_pad_log = !pad_log.empty() && pad_log != "0";
    if (!script.empty()) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) != 0) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
    // button layouts for pads SDL does not know by itself: a gamecontrollerdb.txt next to ps2run (SDL_GAMECONTROLLERCONFIG_FILE
    // and SDL_GAMECONTROLLERCONFIG work too)
    if (char *base = SDL_GetBasePath()) {
        const std::string db = std::string(base) + "gamecontrollerdb.txt";
        SDL_free(base);
        if (SDL_RWops *file = SDL_RWFromFile(db.c_str(), "rb")) std::fprintf(stderr, "[pad] %d button layouts from %s\n", SDL_GameControllerAddMappingsFromRW(file, 1), db.c_str());
    }
    if (!script.empty()) load_pad_script(script);
    g_keys_path = ps2::os::env("PS2_KEYS");
    if (g_keys_path.empty()) g_keys_path = ps2::quick_folder("keys.ini");  // next to the memory card
    if (const std::string word = ps2::os::env("PS2_LOOK"); !word.empty()) {
        for (int i = 0; i < keymap::kLookCount; ++i)
            if (word == keymap::look_word(i) || word == std::to_string(i)) g_look = i, g_look_forced = true;
        if (!g_look_forced) std::fprintf(stderr, "[video] PS2_LOOK=%s is not crisp, crisp_edges, soft, soft_edges, sharp, sharp_edges or 0 to 5, ignored\n", word.c_str());
    }
    load_keys();
    // The inner resolution: PS2_SCALE when it is set, else the 'scale' line of keys.ini (the quick menu writes it), else 1. It is read
    // when the graphics start (run_window, after this), so setting it here is in time.
    g_scale_locked = !ps2::os::env("PS2_SCALE").empty();
    if (!g_scale_locked && g_keys.scale >= 1 && g_keys.scale <= 4) {
        ps2::os::set_env("PS2_SCALE", std::to_string(g_keys.scale));
        std::fprintf(stderr, "[video] resolution %dx from %s (scale = %d)\n", g_keys.scale, g_keys_path.c_str(), g_keys.scale);
    }
    // The picture pace (ps2/pace.hpp): the 'pace' line of keys.ini, unless PS2_PACE is set. The runtime reads it at boot, after this.
    if (!g_keys.pace.empty() && ps2::os::env("PS2_PACE").empty()) {
        ps2::os::set_env("PS2_PACE", g_keys.pace);
        ps2::os::set_env("PS2_PACE_FROM", g_keys_path);
    }
    g_scale_now = std::clamp(std::atoi(ps2::os::env("PS2_SCALE").c_str()), 1, 4);
    g_scale_next = g_scale_now;
    ps2::set_video_scale(static_cast<std::uint32_t>(g_scale_now));
    // the 2D art filter the same way: PS2_SHARP_2D, else the 'sharp_2d' line of keys.ini, else sharp (gpu.cpp reads it at its start)
    g_sharp_locked = !ps2::os::env("PS2_SHARP_2D").empty();
    if (!g_sharp_locked && g_keys.sharp_2d >= 0) ps2::os::set_env("PS2_SHARP_2D", std::to_string(g_keys.sharp_2d));
    g_sharp_now = ps2::os::env("PS2_SHARP_2D").empty() ? 1 : std::clamp(std::atoi(ps2::os::env("PS2_SHARP_2D").c_str()), 0, 2);
    g_sharp_next = g_sharp_locked ? g_sharp_now : (g_keys.sharp_2d >= 0 ? g_keys.sharp_2d : g_sharp_now);
    const int requestedMode=ps2::window_mode::parse(std::getenv("RTA_FULL"),fullscreen);
    Uint32 flags = SDL_WINDOW_ALLOW_HIGHDPI |
        (requestedMode==ps2::window_mode::borderless ? SDL_WINDOW_BORDERLESS : SDL_WINDOW_RESIZABLE);
#ifdef __APPLE__
    if (!std::getenv("PS2_SDL_RENDERER")) flags |= SDL_WINDOW_METAL;
#endif
#ifdef PS2_CHAMPIONS_WINDOW
    const std::string initial_title = "Champions Reborn";
#else
    g_game_title = ps2::os::env("PS2_WINDOW_TITLE");
    const std::string initial_title = g_game_title.empty() ? g_speed_title : g_game_title + "   |   " + g_speed_title;
#endif
    const auto layout = ps2::os::env("RTA_PAD");
    if (layout.size() == 8) {
        const auto original = std::to_array(kPadButtons);
        for (int i = 0; i < 8; ++i) {
            const auto pos = std::string("01234567").find(layout[i]);
            if (pos < original.size()) kPadButtons[i].mask = original[pos].mask;
        }
    }
    int height = std::atoi(ps2::os::env("RTA_HEIGHT").c_str());
    if (height < 480 || height > 2160) height = 720;
    const int requestedWidth = std::atoi(ps2::os::env("RTA_WIDTH").c_str());
    const int width = requestedWidth>=640 && requestedWidth<=7680 ? requestedWidth : int(height * ps2::display_aspect() + .5f);
    display::width=width;
    display::height=height;
    const bool measure = ps2::os::env("RTA_MEASURE_WINDOW") == "1";
    if (measure) flags |= SDL_WINDOW_HIDDEN;
    g_window = SDL_CreateWindow(initial_title.c_str(), SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, width, height, flags);
    if (!g_window) {
        std::fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return false;
    }
#if defined(__linux__) && defined(PS2_CHAMPIONS_WINDOW) && defined(PS2_GPU)
    auto icon_pixels = ps2::gs::gpu::window_icon();
    if (!icon_pixels.empty()) {
        if (auto *icon = SDL_CreateRGBSurfaceWithFormatFrom(icon_pixels.data(), 128, 128, 32, 128 * 4, SDL_PIXELFORMAT_RGBA32)) {
            SDL_SetWindowIcon(g_window, icon);
            SDL_FreeSurface(icon);
        }
    }
#endif
    display::apply(requestedMode,true);
    {
        int w,h,x,y;
        SDL_GetWindowSizeInPixels(g_window,&w,&h);
        SDL_GetWindowPosition(g_window,&x,&y);
        if(ps2::os::env("RTA_PACING_TRACE")=="1"){
            SDL_DisplayMode mode{};
            if(SDL_GetCurrentDisplayMode(SDL_GetWindowDisplayIndex(g_window),&mode)==0)
                std::fprintf(stderr,"[monitor] %dx%d refresh=%d Hz\n",mode.w,mode.h,mode.refresh_rate);
        }
        SDL_Rect b{};
        SDL_GetDisplayBounds(SDL_GetWindowDisplayIndex(g_window),&b);
        std::fprintf(stderr,"[display] requested %dx%d, client %dx%d at %d,%d, display %dx%d, borderless %d\n",width,height,w,h,x,y,b.w,b.h,int(bool(SDL_GetWindowFlags(g_window) & SDL_WINDOW_BORDERLESS)));
    }
    if (measure) {
        std::fprintf(stderr,"[display] aspect %.4f\n",ps2::display_aspect());
        SDL_DestroyWindow(g_window);
        g_window=nullptr;
        return false;
    }
    SDL_ShowWindow(g_window);
    SDL_RaiseWindow(g_window);
#ifdef _WIN32
    SDL_SysWMinfo wm_info;
    SDL_VERSION(&wm_info.version);
    if (SDL_GetWindowWMInfo(g_window, &wm_info) && wm_info.subsystem == SDL_SYSWM_WINDOWS) {
        ShowWindow(static_cast<HWND>(wm_info.info.win.window), SW_SHOWNORMAL);
        SetForegroundWindow(static_cast<HWND>(wm_info.info.win.window));
    }
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    ps2::comfort::updateFocus(g_window);
    if(campaignActive){
        // Campaign dialogue owns the audio device. No emulated SPU or card is running.
        for(int i=0;i<SDL_NumJoysticks();++i)if(SDL_IsGameController(i))open_pad(i);
        SDL_ShowCursor(SDL_DISABLE);
        return true;
    }
    SDL_AudioSpec want{}, have{};
    want.freq = 48000;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    // PS2_AUDIO_STRETCH=0 plays the sound as it comes (silence where it runs short); PS2_AUDIO_STRETCH_MAX=<ratio> changes the limit
    static ps2sound::PipeConfig config;
    const std::string stretch = ps2::os::env("PS2_AUDIO_STRETCH"), stretch_max = ps2::os::env("PS2_AUDIO_STRETCH_MAX");
    config.stretch = stretch != "0";
    // The first three restored fields can arrive before scene and pipeline
    // setup stalls the producer. Prime past that burst only on a cold restore.
    if (ps2::visual::nativeStartup && restoring)
        config.initial_ms = 75.0;
    if (const double limit = std::atof(stretch_max.c_str()); limit >= 1.5 && limit <= 20.0) config.max_ratio = limit;
    static ps2sound::SoundPipe pipe(config);
    g_pipe = &pipe;
    want.callback = audio_callback;
    g_audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (g_audio) {
        // SDL converts the 48000 Hz stereo queue to whatever the device itself runs at
        SDL_AudioSpec device{};
        char *name = nullptr;
        if (SDL_GetDefaultAudioInfo(&name, &device, 0) == 0)
            std::fprintf(stderr, "[audio] sound device %s (%s): %d Hz, %d channels; the game's sound is 48000 Hz stereo\n", name ? name : "?",
                         SDL_GetCurrentAudioDriver(), device.freq, device.channels);
        SDL_free(name);
        const std::string dump = ps2::os::env("PS2_AUDIO_DUMP");
        if (!dump.empty() && g_dump.open(dump)) {
            g_pipe->device_tap.on = true;
            std::fprintf(stderr, "[audio] writing the sound that goes to the device to %s\n", dump.c_str());
        }
        const std::string heard = ps2::os::env("PS2_AUDIO_HEARD");
        if (!heard.empty() && g_heard.open(heard)) {
            g_pipe->heard_tap.on = true;
            std::fprintf(stderr, "[audio] writing what the speaker plays (silence included) to %s\n", heard.c_str());
        }
        std::fprintf(stderr, "[audio] %s\n", config.stretch ? "when the game runs slower than real time its sound is played slower, with the same pitch (PS2_AUDIO_STRETCH=0 switches that off)"
                                                          : "stretching is off: the sound is played as it comes, with silence where the game was too slow");
        SDL_PauseAudioDevice(g_audio, 0);
        ps2::set_audio_sink(queue_audio);
    } else {
        std::fprintf(stderr, "[audio] no sound device: %s\n", SDL_GetError());
    }
    for (int i = 0; i < SDL_NumJoysticks(); ++i)
        if (SDL_IsGameController(i)) open_pad(i);
#ifdef PS2_CHAMPIONS_WINDOW
    if(!menuPointer.loadInventoryCursor())
        std::fprintf(stderr,"[menu] Inventory pointer unavailable, using system cursor\n");
#endif
    SDL_ShowCursor(SDL_DISABLE);  // no pointer over the game (the title bar and the window's edge still show it)
#ifndef PS2_CHAMPIONS_WINDOW
    g_notice_text = kStartNotice;
    std::fprintf(stderr, "[menu] the quick menu: F1%s on the keyboard, hold Select then press Start (or Guide) on a controller\n",
                 g_keys.inputs[keymap::Menu].empty() ? "" : (" or " + keymap::input_name(g_keys.inputs[keymap::Menu][0])).c_str());
    g_notice_until = SDL_GetTicks() + 30000;
#endif
    refresh_title();
    apply_mouse_mode();
    return true;
}

#ifdef __linux__
// A window run whose game stops (no new frame) used to stay silent: the owner closed the window, nothing answered, the compositor's
// "not responding" window killed the process, and the log ended without a word about where the threads were. This watches the frame
// counter; after kWatchdogSeconds without a new frame it writes one line and the stack of every thread (each thread is sent SIGUSR2 and
// writes its own, which is what the unwinder needs), once per stall. Nothing here touches the game.
namespace {
constexpr int kWatchdogSeconds = 10;
std::atomic<int> g_stack_done{0};

void write_number(long long value) {
    char digits[24];
    int n = 0;
    unsigned long long v = value < 0 ? 0ull : static_cast<unsigned long long>(value);
    do digits[n++] = static_cast<char>('0' + v % 10);
    while ((v /= 10) && n < 23);
    char text[24];
    for (int i = 0; i < n; ++i) text[i] = digits[n - 1 - i];
    ssize_t ignored = write(2, text, static_cast<std::size_t>(n));
    (void)ignored;
}

void on_stack_request(int) {
    const int saved = errno;
    char name[32] = {};
    prctl(PR_GET_NAME, name, 0, 0, 0);
    ssize_t ignored = write(2, "[watchdog] thread ", 18);
    write_number(syscall(SYS_gettid));
    ignored = write(2, " (", 2);
    ignored = write(2, name, std::strlen(name));
    ignored = write(2, "):\n", 3);
    (void)ignored;
#ifdef __GLIBC__
    void *frames[48];
    const int count = backtrace(frames, 48);
    backtrace_symbols_fd(frames, count, 2);
#endif
    g_stack_done.fetch_add(1);
    errno = saved;
}

void report_threads(std::uint64_t frame, int stalled_seconds) {
    std::fprintf(stderr, "[watchdog] no new frame for %d s (stuck at frame %llu); the stack of every thread, as addresses in ps2run (addr2line -f -C -e ps2run <address>):\n", stalled_seconds,
                 static_cast<unsigned long long>(frame));
    {
        const ps2::hitch::PresentStage &stage = ps2::hitch::present_stage();
        const char *where = stage.name.load(std::memory_order_acquire);
        if (where)
            std::fprintf(stderr, "[watchdog] the window thread has been in \"%s\" for %.1f s\n", where,
                         static_cast<double>(ps2::hitch::now_ns() - stage.since_ns.load(std::memory_order_relaxed)) / 1e9);
        else
            std::fprintf(stderr, "[watchdog] the window thread is not in the hand-over of a picture to the screen\n");
        const char *loop = g_window_stage.load(std::memory_order_acquire);
        if (loop)
            std::fprintf(stderr, "[watchdog] the window thread's loop has been in \"%s\" for %.1f s\n", loop,
                         static_cast<double>(ps2::hitch::now_ns() - g_window_stage_since_ns.load(std::memory_order_relaxed)) / 1e9);
        if (g_card.state.load() == 1) std::fprintf(stderr, "[watchdog] the key card is open (its box runs on a thread of its own)\n");
    }
    std::fflush(stderr);
    const pid_t self = getpid();
    std::error_code error;
    for (const auto &entry : std::filesystem::directory_iterator("/proc/self/task", error)) {
        const long tid = std::strtol(entry.path().filename().string().c_str(), nullptr, 10);
        if (tid <= 0 || tid == syscall(SYS_gettid)) continue;
        const int before = g_stack_done.load();
        if (syscall(SYS_tgkill, self, tid, SIGUSR2) != 0) continue;
        for (int waited = 0; g_stack_done.load() == before && waited < 500; ++waited) std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (g_stack_done.load() == before) std::fprintf(stderr, "[watchdog] thread %ld did not answer in 1 s (blocked inside the kernel)\n", tid);
    }
}

void watchdog() {
    ps2::crash::enter_thread(ps2::crash::Thread::Watchdog);
    std::signal(SIGUSR2, on_stack_request);
#ifdef __GLIBC__
    void *warm[2];
    backtrace(warm, 2);  // loads the unwinder now, not inside the handler
#endif
    std::uint64_t seen = ps2::frames_run();
    auto since = std::chrono::steady_clock::now();
    bool reported = false;
    for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        const std::uint64_t frame = ps2::frames_run();
        const auto now = std::chrono::steady_clock::now();
        const int stalled = static_cast<int>(std::chrono::duration_cast<std::chrono::seconds>(now - since).count());
        if (g_menu_hold.load()) since = now;  // the game waits for the quick menu: no stall
        if (frame != seen) {
            if (reported) std::fprintf(stderr, "[watchdog] the game runs again at frame %llu after %d s\n", static_cast<unsigned long long>(frame), stalled);
            seen = frame;
            since = now;
            reported = false;
        } else if (!reported && stalled >= kWatchdogSeconds) {
            reported = true;
            report_threads(frame, stalled);
        }
    }
}
}  // namespace
#endif

int run_window(const std::function<int()> &emulate) {
#ifdef _WIN32
    // The graphics start compiles the shaders: about 4 s with DXC on the test laptop (7 s without an answer from the window), 37 s with FXC
    // on a weak PC (Tekken 5's log). Windows marks a window "not responding" after 5 s, so it runs as the cache loading does
    // (while_window_answers). The live resolution switch, the same kind of work, gets the same through while_busy (system.hpp). wgpu's
    // device, queue and pipelines may be made on any thread; the surface is made and set up below (attach_gpu), on this thread as before.
    // Only on Windows: the other systems keep their path as it was.
    while_window_answers([] { ps2::init_graphics(); });
    ps2::g_options.while_busy = while_window_answers;
#else
    ps2::init_graphics();
#endif
    g_gpu_present = attach_gpu();
    std::fprintf(stderr, "[window] %s\n", g_gpu_present ? "presenting through WebGPU" : "presenting through SDL");
    if (!g_gpu_present && !create_renderer()) return 1;
    const bool threads = !std::getenv("PS2_ONE_THREAD") && !std::getenv("PS2_TIME") && ps2::g_options.frames_dir.empty();
    if (!threads) {
        ps2::g_options.on_vblank = on_vblank;
        // The game runs on this thread, so while it waits for a live translation (15 to 35 s) it must still take the window's messages, or
        // Windows marks the window "not responding" and ends the program when it is clicked (ee_live.cpp, while_pumping).
        ps2::g_options.keep_alive = [] { poll(); };
        const int result = emulate();
        finish_audio();
#ifdef __APPLE__
        destroy_metal_view();
#endif
        return result;
    }
    ps2::g_options.on_vblank = [] {
        const auto t0 = WaitLog::Clock::now();
        ps2::post_present();
        const auto t1 = WaitLog::Clock::now();
        pace();
        hold_for_menu();
        if (ps2::hitch::on()) {  // PS2_HITCH_LOG=<ms>: a frame of the emulation thread that took long, and what it waited for (docs/hitches.md)
            static auto last = WaitLog::Clock::now();
            static double last_cpu = ps2::hitch::thread_cpu_ms();
            const auto now = WaitLog::Clock::now();
            const double frame_ms = std::chrono::duration<double, std::milli>(now - last).count(), cpu = ps2::hitch::thread_cpu_ms();
            if (frame_ms > ps2::hitch::threshold_ms())
                std::fprintf(stderr, "[hitch] frame %llu took %.1f ms: waited for the window thread %.1f ms, for the sound %.1f ms; the emulation thread itself used %.1f ms of CPU; sound queued %.0f ms\n",
                             static_cast<unsigned long long>(ps2::frames_run()), frame_ms, std::chrono::duration<double, std::milli>(t1 - t0).count(), WaitLog::ms(t1), cpu - last_cpu, queued_ms());
            last = now;
            last_cpu = cpu;
        }
        if (frame_log().file)
            frame_log().frame(std::chrono::duration<double, std::milli>(t1 - t0).count(), WaitLog::ms(t1), queued_ms());
        if (waits().on) {
            waits().post += std::chrono::duration<double, std::milli>(t1 - t0).count();
            waits().sound += WaitLog::ms(t1);
            waits().emulation_frame();
        }
    };
    ps2::start_render_thread();
    if (!std::getenv("PS2_NO_VU_THREAD")) {
        ps2::start_vu_thread();
        std::thread(ps2::run_vu_thread).detach();
    }
#ifdef __linux__
    if (!std::getenv("PS2_NO_WATCHDOG")) std::thread(watchdog).detach();
#endif
    std::atomic<bool> done{false};
    int result = 0;
    ps2::host::BigStackThread emulation([&] {
        result = emulate();
        done.store(true);
        ps2::wake_render_thread();
    });
    const std::function<void(const std::uint32_t *, std::uint32_t, std::uint32_t)> copy = show_pixels, none;
    while (!done.load()) {
        if (ps2::hitch::on()) {  // PS2_HITCH_LOG=<ms>: the window's own event handling
            const auto p0 = WaitLog::Clock::now();
            poll();
            const double p_ms = WaitLog::ms(p0);
            if (p_ms > ps2::hitch::threshold_ms() / 3) std::fprintf(stderr, "[hitch] window event polling took %.1f ms (around frame %llu)\n", p_ms, static_cast<unsigned long long>(ps2::frames_run()));
        } else {
            poll();
        }
        window_stage("drawing the pictures of the emulation (render_pending)");
        auto idleRender=[&]{
            static const int renderHz=std::atoi(ps2::os::env("RTA_RENDER_HZ").c_str());
            static const bool interpolate=renderHz==-1 || renderHz>60;
            if(interpolate && g_gpu_present && ps2::visual::nativeStartup){
                if(!ps2::render_between_ticks())ps2::wait_render_work(1);
            }else ps2::wait_render_work(4);
        };
        if (!waits().on) {
            if (ps2::render_pending(g_gpu_present, g_gpu_present ? none : copy, show_speed, 8.0) == ps2::Rendered::idle) {
                window_stage("waiting for the emulation to post work (wait_render_work)");
                idleRender();
            }
            continue;
        }
        const auto t0 = WaitLog::Clock::now();
        const bool idle = ps2::render_pending(g_gpu_present, g_gpu_present ? none : copy, show_speed, 8.0) == ps2::Rendered::idle;
        const auto t1 = WaitLog::Clock::now();
        if (idle) {
            window_stage("waiting for the emulation to post work (wait_render_work)");
            idleRender();
        }
        waits().working.store(waits().working.load() + std::chrono::duration<double, std::milli>(t1 - t0).count());
        if (idle) waits().idle.store(waits().idle.load() + WaitLog::ms(t1));
    }
    emulation.join();
    ps2::flush_memory_card();
    finish_audio();
#ifdef __APPLE__
    destroy_metal_view();
#endif
    if (g_card.state.load() == 0) {
        menuPointer.close();
        SDL_Quit();
    }
    if (ps2::g_options.on_exit) ps2::g_options.on_exit();  // the host's log copy hands over the last lines before the process ends
    std::fflush(nullptr);
    std::_Exit(result);
}
