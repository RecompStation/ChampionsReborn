#pragma once

#include "../gs.hpp"

#include <cstdint>
#include <vector>

namespace champions { struct PlayerStatus; }
namespace ps2::bridge { struct Builder; using PlayerStatus=champions::PlayerStatus; }
namespace ps2::ui { struct List; }
namespace ps2::live { struct ActorBatch; }
#include "champions/instances.hpp"
namespace champions::lighting { struct Frame; }
namespace ps2::gs::gpu {

enum class Mode { off, mirror, primary };

struct DisplaySource {
    std::uint32_t fbp, fbw, psm, dbx, dby, width, height;
    bool halved;
    DisplayOverlay overlay;
};

struct SurfaceTarget {
    enum Kind { X11, Wayland, Canvas, Win32, Metal } kind;
    void *display;
    std::uint64_t window;
    void *surface;
    const char *selector;
    std::uint32_t width, height;
};

extern Mode g_current_mode;  // set by init(); read through mode() on every shape, so it is not a call
inline Mode mode() { return g_current_mode; }
bool init(Mode m);
bool drawActor(const live::ActorBatch& actor,bridge::Builder& scene,const champions::display::Instance* instance=nullptr);
void inventoryFeedback(unsigned weight);
void sealNativeFrame(std::uint64_t tick=0,unsigned epoch=0,std::uint64_t area=0);
bool hasPresentationHistory();
bool presentationDue(unsigned epoch);
bool renderBetweenTicks(unsigned epoch);
void serviceSceneDeadline(unsigned epoch,std::uint64_t tick,std::uint64_t zone);
bool ownsPicture();
bool nativeOutput(DisplaySource& src);
bool beginModels(unsigned w,unsigned h);
bool deferInterface(ui::List& list,unsigned w,unsigned h,std::uint64_t tick,unsigned epoch,std::uint64_t area);
void drawInterface(ui::List& list,unsigned w,unsigned h,std::uint64_t tick,unsigned epoch);
void planNativeFrame(unsigned w,unsigned h,const champions::lighting::Frame& lighting,const bridge::PlayerStatus (&status)[4],std::uint64_t previewRevision);
void finishTerrain(const champions::lighting::Frame& lighting);
void beginOpaque(const State& state,const champions::lighting::Frame& lighting);
void draw(const State &s, const Vertex *v, int count);
void image_begin(const State &s);
void image_data(const std::uint8_t *data, std::size_t bytes);
void local_copy(const State &s);
void load_clut(std::uint64_t tex0, std::uint64_t texclut);
void flush();
void texflush();
void wait_idle();
void download(std::uint8_t *memory, std::uint32_t offset = 0, std::uint32_t bytes = kMemorySize);
bool download_async(std::uint8_t *memory, std::uint32_t offset, std::uint32_t bytes, std::uint32_t serial);
bool finish_download(std::uint32_t serial);
// The depth round trip: trip_save copies graphics memory offset..offset+bytes (every sample) into one of
// kTripSlots copies, trip_restore puts it back in place of the upload under way (false, and nothing done, unless that upload has had
// no data yet), trip_read gives the copy's bytes as a download would have. trip_supported: the compute path only, not PS2_GPU_HW.
inline constexpr std::uint32_t kTripSlots = 4;
bool trip_supported();
void trip_save(std::uint32_t slot, std::uint32_t offset, std::uint32_t bytes);
bool trip_restore(std::uint32_t slot, std::uint32_t offset, std::uint32_t bytes);
void trip_read(std::uint32_t slot, std::uint32_t bytes, std::uint8_t *out);
void read_state(std::vector<std::uint32_t> &vram, std::uint32_t &scale, std::vector<std::uint32_t> &clut);
void write_state(const std::vector<std::uint32_t> &vram, std::uint32_t scale, const std::vector<std::uint32_t> &clut);
bool display(const DisplaySource &src, std::vector<std::uint32_t> &rgba, std::uint32_t &width, std::uint32_t &height);
bool display_async(const DisplaySource &src, std::vector<std::uint32_t> &rgba, std::uint32_t &width, std::uint32_t &height);
bool attach_surface(const SurfaceTarget &target);
void resize_surface(std::uint32_t width, std::uint32_t height);
bool has_surface();
bool present(const DisplaySource &src);
std::uint32_t scale();
void set_scale(std::uint32_t s);
double busy_ms();
void stats();

}
