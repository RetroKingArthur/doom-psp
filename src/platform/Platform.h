// SPDX-License-Identifier: GPL-2.0-or-later
//
// Platform abstraction layer.
//
// The engine never talks to hardware or OS APIs directly. Everything it needs
// from the outside world goes through the small set of interfaces declared
// here. A backend (src/platform/psp) implements them using native services
// and installs itself with platform::install() before the engine starts.
//
// Design rules:
//  * Interfaces describe *capabilities*, not engine concepts. The video device
//    knows about indexed framebuffers and palettes, not about Doom's status
//    bar; the input device reports pad state, not Doom key codes.
//  * Policy (key bindings, sound mixing, gamma) lives in portable engine code
//    so it is identical on every backend.
//
#pragma once

#include <cstddef>
#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

namespace platform {

// ---------------------------------------------------------------------------
// Sampling profiler (HW TEST SAMPLE)
// ---------------------------------------------------------------------------
//
// The part of the frame running now: one byte the code sets as it goes (a
// store, nearly free), which a sampler (System::sample) counts at a steady
// rate. The counts give each part's share of the time without the clock
// readings of HW TEST PROFILE distorting it.
enum class Phase : std::uint8_t
{
    Other, // the main loop, waiting for a tic, sound, input
    Game,  // the game's tic, outside the parts below
    Sight,
    Monsters,
    Things,
    Sectors,  // other thinkers: doors, lifts, lights
    Specials, // P_UpdateSpecials (the fire skies)
    Setup,    // the 3D view's setup
    Tree,     // its walk: the BSP and its box tests
    Rooms,
    Floors,
    Walls,
    Sprites,
    Sky,
    Test, // the renderer: polygons against the view
    Clip,
    Emit,
    Send,
    Draw2D, // the frame's 2D, outside the parts below
    Present,
    Weapon,    // the hardware view's frame: its window cleared, the weapon
    StatusBar, // and the full-screen HUD, the weapon choice
    Minimap,
    Hud,    // messages, crosshair, the FPS counter, menus
    Net,    // NetUpdate while drawing
    Sound,  // S_UpdateSounds
    Tic,    // a tic outside P_Ticker and below (the other tickers, demo)
    Interp, // R_InterpStoreTic: where things were, for FRAME RATE 60
    Input,  // events, tic commands, the menu's ticker
    // The walk's parts in finer parts (inside walls, floors, rooms, tree):
    WallPrep,    // a seg: its side, points, sectors (R_FakeFlat), light level
    WallLight,   // its points' light
    WallBuild,   // its sections' quads (texture coordinates, repeats)
    FloorLight,  // a subsector's corners' light falloff
    FloorBuild,  // its floor's and ceiling's polygons
    Fog,         // fog passes
    RoomBounds,  // its box against the view (Renderer3D::setBounds)
    TreeBox,     // a node's box against the view and the occlusion columns
    WallAngle,   // the angles to a seg's ends (vertexAngle)
    WallSpan,    // its columns: span, hidden, marked solid
    FloorSetup,  // a floor's or ceiling's flat, offsets, sky mark
    RoomZ,       // a subsector's heights, its neighbours' included
    WallPoints,  // a seg's points and their distances along it
    WallSectors, // its sectors as seen (R_FakeFlat), its light level, heights
    WallImage,   // its sections' textures: translation, image, height
    // The software view's and the 2D's in finer parts:
    MapNear,     // the minimap's lines near the player (the blockmap)
    MapLines,    // drawing them (clipped, a pixel at a time)
    MapDim,      // its dimmed square or circle, and its edge
    SpriteClip,  // a sprite's clip against the walls in front of it
    SpriteDraw,  // drawing its columns
    MaskedWalls, // see-through middle textures
    Count
};
// (Atomic, relaxed: set by the game's thread and a core building for it,
// read by the sampler's.)
inline std::atomic<std::uint8_t> profilePhase{0};
inline std::uint32_t profileSamples[static_cast<int>(Phase::Count)] = {};

// Sets the phase while it lives, the one before back after.
class PhaseScope
{
public:
    explicit PhaseScope(Phase phase) : saved_(profilePhase.load(std::memory_order_relaxed))
    {
        profilePhase.store(static_cast<std::uint8_t>(phase), std::memory_order_relaxed);
    }
    ~PhaseScope() { profilePhase.store(saved_, std::memory_order_relaxed); }
    PhaseScope(const PhaseScope&) = delete;
    PhaseScope& operator=(const PhaseScope&) = delete;

private:
    std::uint8_t saved_;
};

inline void setPhase(Phase phase)
{
    profilePhase.store(static_cast<std::uint8_t>(phase), std::memory_order_relaxed);
}

// ---------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------

class File
{
public:
    enum class Mode
    {
        Read,
        Write
    };
    enum class Origin
    {
        Begin,
        Current,
        End
    };

    virtual ~File() = default;

    virtual std::size_t read(void* dst, std::size_t bytes) = 0;
    virtual std::size_t write(const void* src, std::size_t bytes) = 0;
    virtual bool seek(std::int64_t offset, Origin origin = Origin::Begin) = 0;
    virtual std::int64_t tell() const = 0;
    virtual std::int64_t size() const = 0;

    // Convenience: read exactly `bytes` or report failure.
    bool readExact(void* dst, std::size_t bytes) { return read(dst, bytes) == bytes; }
};

class FileSystem
{
public:
    virtual ~FileSystem() = default;

    // Returns nullptr when the file cannot be opened.
    virtual std::unique_ptr<File> open(const std::string& path, File::Mode mode) = 0;
    virtual bool exists(const std::string& path) = 0;
    virtual bool makeDirectory(const std::string& path) = 0;
    // A file, or an empty folder.
    virtual bool remove(const std::string& path) = 0;
    // A file's new name, on the same device; nothing may have it yet.
    virtual bool rename(const std::string& /*from*/, const std::string& /*to*/) { return false; }
    // The bytes free where `path` is (-1: unknown).
    virtual std::int64_t freeBytes(const std::string& /*path*/) { return -1; }
    // When a file was last changed, as a number that grows with the time (0:
    // unknown, or no such file). Caches tell an updated file by it.
    virtual std::int64_t modifiedTime(const std::string& /*path*/) { return 0; }
    // A file's size in bytes, without opening it (-1: unknown, or no such
    // file). With modifiedTime, caches tell an unchanged file without
    // reading it.
    virtual std::int64_t fileSize(const std::string& /*path*/) { return -1; }

    // The entries of a directory (`path` ends with '/'), without "." and
    // "..": file names as they are, directory names with a '/' appended.
    // Empty when the directory cannot be read.
    virtual std::vector<std::string> list(const std::string& path) = 0;

    // list's entries, each file's size and modifiedTime with it (a folder's:
    // -1 and 0). Where the listing itself tells them (the PSP's), no further
    // call a file: telling many files unchanged costs one listing.
    struct Entry
    {
        std::string name;
        std::int64_t size = -1;
        std::int64_t modified = 0;
    };
    virtual std::vector<Entry> listWithSizes(const std::string& path)
    {
        std::vector<Entry> entries;
        for (std::string& name : list(path)) {
            Entry e;
            if (name.back() != '/') {
                e.size = fileSize(path + name);
                e.modified = modifiedTime(path + name);
            }
            e.name = std::move(name);
            entries.push_back(std::move(e));
        }
        return entries;
    }

    // Called again and again, on the thread that set it, while one of its
    // long reads waits on the device (a few milliseconds apart): a loading
    // screen kept moving. Backends that cannot read in the background never
    // call it. nullptr: none.
    virtual void setReadWait(void (*wait)()) { (void)wait; }

    // Directory holding the game data: the WADs (and mods), in any folders
    // under it (the PSP: WADS/ in the EBOOT's folder). May be read-only.
    // Always ends with '/'.
    virtual const std::string& dataDirectory() const = 0;

    // The program's own folder: doomargs.txt, test scripts (the PSP: the
    // EBOOT's). Always ends with '/'.
    virtual const std::string& programDirectory() const { return dataDirectory(); }

    // Writable directory for configuration, saved games, screenshots and
    // logs. Always ends with '/'.
    virtual const std::string& saveDirectory() const = 0;

    // Where older versions kept what saveDirectory() holds now (each ending
    // with '/'): the installation moves their files from there, once.
    virtual std::vector<std::string> formerSaveDirectories() const { return {}; }
};

// ---------------------------------------------------------------------------
// Video
// ---------------------------------------------------------------------------

struct Rgb
{
    std::uint8_t r, g, b;
};

struct VideoOptions
{
    bool keepAspect = true; // 4:3 pillarbox instead of stretching to fill
    bool smooth = true;     // bilinear filtering when scaling
    bool vsync = false;     // each frame shown at a display refresh, waited for
};

// Beside the screenshots (Video::screenshotFolder): which game each is of,
// "NAME.PNG<tab>key" a line (one without: none).
inline constexpr const char* kShotsIndex = "SHOTS.TXT";

class Video
{
public:
    virtual ~Video() = default;

    virtual void configure(const VideoOptions& options) = 0;

    // Creates a presentation surface for an 8-bit indexed framebuffer of the
    // given size, its rows `pitch` bytes apart (width of them shown). The
    // backend decides how to scale it to the physical display.
    virtual bool init(int width, int height, int pitch) = 0;
    // A new size for the framebuffer after init (widescreen switched).
    virtual bool resize(int width, int height, int pitch) = 0;
    virtual void shutdown() = 0;

    // The display's own size in pixels, as the backend's screen is (the
    // launcher's frame is made for it: I_ApplyVideoOptions).
    virtual void displaySize(int& width, int& height) const = 0;

    // 256 entries. Takes effect from the next present().
    virtual void setPalette(const Rgb* colors) = 0;

    // Displays an indexed frame (height rows, pitch bytes apart: init).
    virtual void present(const std::uint8_t* pixels) = 0;

    // The screen's melt (Doom's wipe) over the picture as it is shown, a 3D
    // view and all: keepShownFrame keeps what is on the screen now (false:
    // the backend cannot; the caller melts its own frame); presentMelting
    // presents `pixels`, then the kept picture over them in `columns`
    // columns across the screen, each moved down by drops[i] of `height`
    // (0: in place; height: gone).
    virtual bool keepShownFrame() { return false; }
    virtual void presentMelting(const std::uint8_t* pixels, const int* drops, int columns,
                                int height)
    {
        (void)drops;
        (void)columns;
        (void)height;
        present(pixels);
    }

    // The frames from the next on show only part of the framebuffer, the
    // rectangle given, scaled to the display's height at 4:3 (NATIVE: the
    // full-screen pictures made for the classic 320x200); a width of 0: the
    // whole frame again, as configured.
    virtual void showPart(int x, int y, int width, int height)
    {
        (void)x;
        (void)y;
        (void)width;
        (void)height;
    }

    // A screenshot: what the display shows at the next frame (the 3D view
    // too), saved without holding the game up. false: none can be taken
    // now (news says why).
    virtual bool takeScreenshot() { return false; }
    // What came of the last one, once ("": nothing new).
    virtual std::string screenshotNews() { return {}; }
    // Whether a button of the console's takes them (the PSP's sound button).
    virtual bool screenshotButton() const { return false; }
    // One is about to be taken: what should not be in it (a message that
    // the last was saved) is left out of the frames drawn now.
    virtual bool screenshotWanted() const { return false; }
    // Where they are saved (a folder, '/' at its end; "": nowhere).
    virtual std::string screenshotFolder() const { return {}; }
    // The game the next ones are of (its key; "": none, the launcher's):
    // kept beside them, in kShotsIndex of their folder, a line each.
    virtual void setScreenshotTag(const std::string& tag) { (void)tag; }

    // Behind the next frame, filling the screen: a picture in full colour
    // (0xAABBGGRR, `stride` pixels a row; at most 512 x 512 here), the
    // frame drawn over it with palette index `key` see-through. false: not
    // here (the frame alone is shown).
    virtual bool drawBehind(const std::uint32_t* pixels, int width, int height, int stride, int key)
    {
        (void)pixels;
        (void)width;
        (void)height;
        (void)stride;
        (void)key;
        return false;
    }

    // A view sharper than the frame: the scale (2: twice the frame's
    // columns and rows) at which this backend shows a software view drawn
    // in a layer of its own under a frame of this size (the Vita: NATIVE's
    // 480x272 frame, its view at the screen's 960x544). 1: none, the view
    // is drawn in the frame.
    virtual int viewLayerScale(int frameWidth, int frameHeight) const
    {
        (void)frameWidth;
        (void)frameHeight;
        return 1;
    }
    // For the next present() only: that layer (the frame's size times the
    // scale, rows `pitch` bytes apart, coloured by the frame's palette),
    // shown under the frame, whose `key` index is see-through.
    virtual void setViewLayer(const std::uint8_t* pixels, int pitch, int key)
    {
        (void)pixels;
        (void)pitch;
        (void)key;
    }
    // With a layer, for the next present() only: the frame's `index` shows
    // it darkened, through black of `opacity` (of 255; a menu over the
    // view).
    virtual void setViewShade(int index, int opacity)
    {
        (void)index;
        (void)opacity;
    }

    // Asks a debugging host (an emulator) to capture what is on the
    // display, for automated tests. Does nothing elsewhere.
    virtual void captureDisplay() {}

    // Where the last present() spent its time waiting for the graphics
    // hardware to finish (for performance readouts).
    struct PresentStats
    {
        std::uint32_t gpuWaitMicros = 0;
    };
    virtual PresentStats lastPresentStats() const { return {}; }
};

// ---------------------------------------------------------------------------
// 3D rendering (optional)
// ---------------------------------------------------------------------------
//
// Draws the 3D view with the graphics hardware. The engine decides what is
// visible, lights it and submits convex polygons in world space; the backend
// projects, clips and rasterises them with a depth buffer. The indexed frame
// passed to the next Video::present() is then drawn over the scene, with
// the scene showing through wherever that frame holds the transparent index
// (the HUD, menus and status bar stay software-drawn).

// An 8-bit indexed image, row-major (or in blocks: see textureBlocks()).
// Width and height are powers of two and width is at least 16. The memory is owned by the engine; it must be
// 16-byte aligned, hold at least kTextureMinRows rows, and stay valid and
// unchanged until endScene() returns. Once passed to textureWritten() the
// pixels are the backend's: it may rearrange them in place (into the
// layout its hardware reads fastest), so the engine must not read them.
constexpr int kTextureMinRows = 8;

// Where texel (x, y) of an image `width` wide is in the block layout: blocks
// of 16 bytes by 8 rows, each block's rows stored together, blocks left to
// right then top to bottom.
constexpr std::size_t textureBlockOffset(int x, int y, int width)
{
    return (static_cast<std::size_t>(y >> 3) * static_cast<std::size_t>(width >> 4) +
            static_cast<std::size_t>(x >> 4)) *
               128 +
           static_cast<std::size_t>((y & 7) * 16 + (x & 15));
}

struct Texture3D
{
    const std::uint8_t* pixels = nullptr;
    int width = 0;
    int height = 0;
};

// Layout matches what graphics hardware commonly consumes directly.
struct Vertex3D
{
    float u, v;          // texture coordinates; 1.0 = texture size, repeats
    std::uint32_t color; // 0xAABBGGRR multiplied with the texel
    float x, y, z;       // world position, z up
};

struct Camera3D
{
    float x = 0, y = 0, z = 0; // eye position
    float angle = 0;           // yaw in radians; 0 looks along +x
    // A point at view depth d, offset s to the right and h up projects to
    // normalised view-window coordinates (s * scaleX / d, h * scaleY / d).
    float scaleX = 1, scaleY = 1;
    float nearZ = 4, farZ = 32768;
    // View window inside the indexed frame, in frame pixels; the scene is
    // scaled to the display exactly like the frame.
    int windowX = 0, windowY = 0, windowWidth = 0, windowHeight = 0;
    // Diagnostic: the hardware starts drawing only once the scene is
    // complete, instead of while it is recorded (memory traffic shared by
    // the CPU and the graphics hardware then cannot slow the recording).
    bool drawAfterRecording = false;
    // Diagnostic: time drawPolygon's stages (Stats::*Micros).
    bool profile = false;
    // Textures may be kept in the graphics hardware's own memory (false: a
    // diagnostic, every one read from main memory).
    bool vramTextures = true;
    // Distance fog (Renderer3D::fogsByDistance): what is drawn fades to
    // black from fogNear to fogFar along the view; fogFar 0: none.
    float fogNear = 0, fogFar = 0;
};

enum class Blend3D
{
    Opaque,
    Masked,      // texels with the transparent index are not drawn
    Translucent, // masked, then blended using the vertex alpha; no depth write
    DepthOnly,   // writes depth but no colour (hides what lies behind)
    Fog,         // adds the vertex colour where the (masked) texture is, over
                 // the polygon just drawn at the same place; once a pixel
                 // (no depth write)
};

// An axis-aligned box in Vertex3D coordinates (Renderer3D::setBounds).
struct Bounds3D
{
    float minX, minY, minZ;
    float maxX, maxY, maxZ;
};

// A column of drawBackground's: x across the view window (0 to 1), u the
// texture's there.
struct BackgroundStop
{
    float x;
    float u;
};

class Renderer3D
{
public:
    virtual ~Renderer3D() = default;

    // The scene's working memory (the chip's lists and vertices) where the
    // renderer takes it from the game: its bytes (0: it has its own), given
    // 64-byte aligned before the first scene; null lets it go (waiting until
    // the chip is done with it). Never while a scene is drawn.
    virtual std::size_t sceneMemoryBytes() { return 0; }
    virtual void setSceneMemory(void* /*memory*/) {}

    // Starts a scene: clears the view window. `transparentIndex` is the
    // palette index that is transparent in masked textures and in the
    // indexed frame drawn over the scene.
    virtual void beginScene(const Camera3D& camera, int transparentIndex) = 0;

    // Palette index remap applied to the following draws (256 entries,
    // nullptr for none); used for colour translations. Must stay valid
    // until endScene().
    virtual void setRemap(const std::uint8_t* remap) = 0;

    // Fills the view window with a texture region behind everything (the
    // sky): rows v0 to v1 top to bottom, its columns `stops` (`count` >= 2,
    // left to right: x 0 to 1 across the window, u its column there, the
    // u between two stops in a straight line; a sky's are not even, each
    // screen column its own angle). u/v are as in Vertex3D; the region
    // repeats. masked: the transparent texels show what was drawn before (a
    // sky's foreground). mark (1 to 15): only where depth-only polygons
    // drawn with that mark (setSkyMark) are still showing, drawn after the
    // scene's polygons (another sky in the same view).
    virtual void drawBackground(const Texture3D& texture, const BackgroundStop* stops, int count,
                                float v0, float v1, bool masked = false, int mark = 0) = 0;

    // Draws a convex polygon (`count` >= 3 vertices, in order). It may
    // extend beyond the view; the backend clips it.
    virtual void drawPolygon(const Texture3D& texture, Blend3D blend, const Vertex3D* vertices,
                             int count) = 0;

    // Whether it fades what it draws by the distance (Camera3D::fogNear,
    // fogFar): GRAPHICS: DRAW DISTANCE needs it.
    virtual bool fogsByDistance() const { return false; }

    // Whether it works out Doom's diminishing light itself, at each pixel
    // from its distance (colormap = startmap - 1280 / depth, its brightness
    // (32 - colormap) / 32). Then the engine gives each polygon's light by
    // setLight, its vertices white (or as they are: a tint, a shadow's
    // alpha), and does not cut the level's polygons up to light their
    // corners.
    virtual bool lightsByDistance() const { return false; }
    // The following polygons' light (lightsByDistance): Doom's starting
    // colormap (0 bright to 31 dark, before the distance's falloff), or
    // below 0: none, the vertex colours as they are (full bright, a fixed
    // colormap, a fog pass's colour).
    virtual void setLight(float startmap) { (void)startmap; }

    // A promise about the following polygons, until the next call: all
    // their vertices lie inside this box (nullptr: no promise). The backend
    // can test the view once for the box instead of for every polygon.
    virtual void setBounds(const Bounds3D* /*bounds*/) {}

    // The following depth-only polygons (sky surfaces) mark the pixels they
    // cover with `mark` (1 to 15; 0: none), for drawBackground.
    virtual void setSkyMark(int /*mark*/) {}

    // Ends the scene; the next Video::present() composites over it.
    virtual void endScene() = 0;

    // The indexed frame drawn over this scene darkens it where it holds
    // `index` (see-through black, `opacity` of 255: the partial-invisibility
    // weapon, the scene dimmed behind a page). For the next Video::present()
    // only.
    virtual void setShadeIndex(int /*index*/, int /*opacity*/) {}

    // The engine wrote a texture's pixels; makes them ready for (and visible
    // to) the hardware. Called once per texture, after which the engine
    // leaves the pixels alone (see Texture3D). `inBlocks`: written in the
    // block layout (textureBlockOffset), as textureBlocks() asks.
    virtual void textureWritten(const Texture3D& texture, bool inBlocks) = 0;

    // True: the hardware reads textures in the block layout, and the engine
    // writes them that way where it can (else the backend rearranges them).
    virtual bool textureBlocks() const { return false; }

    // What drawPolygon did since the last call (performance readouts).
    struct Stats
    {
        int polygons = 0; // drawPolygon calls
        int dropped = 0;  // entirely outside the view
        int clipped = 0;  // crossing its edge or the near plane
        int vertices = 0; // sent to the hardware
        // With Camera3D::profile: time spent testing polygons against the
        // view, clipping them and writing them for the hardware, less the
        // cost of the clock itself. Zero otherwise.
        std::uint32_t testMicros = 0;
        std::uint32_t clipMicros = 0;
        std::uint32_t emitMicros = 0;
        // With Camera3D::profile: sending the recorded polygons to the
        // hardware (sorted, batched; not in emitMicros).
        std::uint32_t sendMicros = 0;
        int batches = 0; // draws sending several polygons at once
        // A backend keeping textures in video memory: binds from there,
        // textures copied there (and their bytes), binds from main memory;
        // what it holds.
        int vramHits = 0;
        int vramCopies = 0;
        int vramMisses = 0;
        std::uint32_t vramCopiedBytes = 0;
        std::uint32_t vramHeldBytes = 0;
    };
    virtual Stats takeStats() { return {}; }
};

// ---------------------------------------------------------------------------
// Audio
// ---------------------------------------------------------------------------

// Diagnostics: where audio rendering is, for a coprocessor that stops
// mid-block (PspMediaEngine points it at memory both CPUs see directly).
// Null when unused. Slots: see AudioTrace.
inline volatile std::uint32_t* audioTrace = nullptr;
enum AudioTrace : int
{
    kTraceStep,   // which part of the render (below)
    kTraceCursor, // music: next event
    kTraceClock,  // music: synth sample clock
    kTraceEvents, // music: events in the score
    kTraceLoops,  // music: generate() iterations this block
    kTraceSynth,  // music: what plays it, 1 + MusicPlayer::Synth (0: nothing)
    kTraceVoices, // music: notes sounding
    kTraceSounds, // sound effects playing
    kTraceOps,    // the commands this block took: bit n, engine::audio::AudioOp n
    kTraceSlots = 9,
};
enum AudioTraceStep : std::uint32_t
{
    kStepMixStart = 1,
    kStepMusicStart,
    kStepDispatch,
    kStepSynth,
    kStepUpsample,
    kStepMusicDone,
    kStepVoices,
    kStepMixDone,
};
inline void traceAudio(int slot, std::uint32_t value)
{
    if (audioTrace)
        audioTrace[slot] = value;
}

// Pulled from the audio thread. Must fill `frames` interleaved stereo frames.
class AudioSource
{
public:
    virtual ~AudioSource() = default;
    virtual void render(std::int16_t* stereoOut, std::size_t frames) = 0;
};

class Audio
{
public:
    virtual ~Audio() = default;

    // Before start(): let a coprocessor, where the hardware has one, run
    // AudioSource::render() (the PSP's Media Engine). The backend falls back
    // to its own thread if the coprocessor cannot be used.
    virtual void setUseCoprocessor(bool use) { (void)use; }
    // Whether audio is being produced on the coprocessor right now.
    virtual bool usesCoprocessor() const { return false; }

    // The rate the device plays best (the engine mixes and synthesizes at
    // it): the PSP's hardware is 44.1 kHz; another may want 48.
    virtual int preferredSampleRate() const { return 44100; }


    // Starts streaming from `source` on a backend-owned real-time thread.
    virtual bool start(AudioSource& source, int sampleRate) = 0;
    virtual void stop() = 0;
    virtual int sampleRate() const = 0;

    // Sharing with the renderer (the AudioSource, maybe on a CPU of its own
    // whose cache the game's writes do not reach, as the PSP's Media
    // Engine). The engine shares no state with it under a lock: it sends
    // commands (sound/audio/AudioQueue.h). Defaults: one CPU, nothing to do.
    //
    // Memory both sides read and write as it is, the queue's (the PSP: an
    // uncached view). Whole cache lines; kept for the program's life.
    virtual void* sharedMemory(std::size_t bytes)
    {
        return ::operator new((bytes + 63) & ~std::size_t{63}, std::align_val_t(64));
    }
    // The order of writes to that memory, as written (between a command's
    // contents and the index that hands it over).
    virtual void fence() {}
    // The game: data it wrote, for the renderer to read (to memory, past
    // its own cache). All: everything (rare, big things).
    virtual void publish(const void* /*data*/, std::size_t /*bytes*/) {}
    virtual void publishAll() {}
    // The renderer: before it reads data the game wrote (its own copy of
    // that memory, from before, dropped). All: everything.
    virtual void acquire(const void* /*data*/, std::size_t /*bytes*/) {}
    virtual void acquireAll() {}
    // The renderer: what it wrote, back to memory and dropped from its
    // cache, before it gives the memory back to the game to free.
    virtual void giveBackAll() {}
    // The game: before it reads and frees what was given back, its own
    // older copies of it dropped (rare: a song or SoundFont replaced).
    virtual void receiveAll() {}

    // Total time the audio thread has spent producing audio (rendering the
    // source), for performance readouts; wraps around, so use differences.
    // 0 if not measured.
    virtual std::uint32_t busyMicros() const { return 0; }
};

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------

// Abstract gamepad buttons. Backends map their native buttons onto these.
enum class PadButton : std::uint32_t
{
    Up = 1u << 0,
    Down = 1u << 1,
    Left = 1u << 2,
    Right = 1u << 3,
    South = 1u << 4, // PSP Cross
    East = 1u << 5,  // PSP Circle
    West = 1u << 6,  // PSP Square
    North = 1u << 7, // PSP Triangle
    LShoulder = 1u << 8,
    RShoulder = 1u << 9,
    Start = 1u << 10,
    Select = 1u << 11,
};
constexpr int kPadButtonCount = 12;

constexpr std::uint32_t operator|(PadButton a, PadButton b)
{
    return static_cast<std::uint32_t>(a) | static_cast<std::uint32_t>(b);
}
constexpr bool hasButton(std::uint32_t mask, PadButton b)
{
    return (mask & static_cast<std::uint32_t>(b)) != 0;
}

struct PadState
{
    std::uint32_t buttons = 0; // PadButton bit mask
    float stickX = 0.0f;       // -1 (left) .. +1 (right), dead zone applied
    float stickY = 0.0f;       // -1 (up)   .. +1 (down),  dead zone applied
};

// Which face button confirms in menus. A system-wide user setting on the
// PSP: Cross in most regions, Circle on Japanese units.
enum class ConfirmButton
{
    South,
    East
};

class Input
{
public:
    virtual ~Input() = default;
    virtual void init() = 0;
    virtual PadState poll() = 0;
    virtual ConfirmButton confirmButton() const = 0;

    // What a line of text is, for the keyboard shown: anything, or a
    // network address (digits, '.' and ':': the PSP's number and symbol
    // keys only).
    enum class TextKind
    {
        Any,
        Address,
    };
    // Asks the user for a line of text (e.g. a save-game name) using the
    // platform's native facility. Blocks. Returns false if cancelled or
    // unsupported; `text` holds the initial value on entry.
    virtual bool editText(std::string_view title, std::string& text, std::size_t maxLength,
                          TextKind kind = TextKind::Any) = 0;

    // The stick's push, as a fraction of its full push, that counts as none
    // (round its centre); past it the stick goes from 0 to 1 smoothly. A
    // platform without a stick ignores it.
    virtual void setDeadZone(float fraction) { (void)fraction; }
};

// ---------------------------------------------------------------------------
// Saved games
// ---------------------------------------------------------------------------

// Stores saved games by slot the platform's way (on the PSP: the system
// Savedata utility, so saves appear in the XMB's Saved Data list). The
// contents are opaque to the backend.
class SaveStorage
{
public:
    // Shown by the system's save data browser, where it has one.
    struct Labels
    {
        std::string title;  // the save's title, e.g. "E1M3: Hangar"
        std::string detail; // longer description
        // The game's picture (its title screen), for the save's icon and
        // background where the browser shows them: RGB, 3 bytes a pixel
        // (empty: none).
        const std::vector<std::uint8_t>* picture = nullptr;
        int pictureWidth = 0;
        int pictureHeight = 0;
    };

    virtual ~SaveStorage() = default;

    // Keeps each game's saves apart. `id` (letters and digits, at most 12)
    // tells this game's slots from other games' and may be empty; `title`
    // names the game in the system's save data browser. Called once at
    // start-up, before any read or write.
    virtual void setGame(const std::string& id, const std::string& title) = 0;

    virtual bool write(int slot, const std::vector<std::uint8_t>& data, const Labels& labels) = 0;
    // Returns false if the slot is empty or unreadable.
    virtual bool read(int slot, std::vector<std::uint8_t>& data) = 0;
    // The slot emptied (HARDCORE's run, over); false: it could not be.
    virtual bool remove(int slot)
    {
        (void)slot;
        return false;
    }
};

// ---------------------------------------------------------------------------
// Network: local wireless sessions, and UDP over IP (Wi-Fi, a LAN)
// ---------------------------------------------------------------------------

// Where a datagram goes or came from, with its port: an IPv4 address (in
// bytes[0..3]), or on local wireless a console's hardware address.
struct NetAddress
{
    std::uint8_t bytes[6] = {};
    std::uint16_t port = 0;

    bool operator==(const NetAddress& other) const
    {
        if (port != other.port)
            return false;
        for (int i = 0; i < 6; ++i)
            if (bytes[i] != other.bytes[i])
                return false;
        return true;
    }
    bool operator!=(const NetAddress& other) const { return !(*this == other); }
};

// Unreliable datagrams to and from any address.
class DatagramSocket
{
public:
    virtual ~DatagramSocket() = default;
    virtual void send(const NetAddress& to, const void* data, std::size_t size) = 0;
    // Non-blocking. Returns the number of bytes received, or -1 if none.
    virtual int receive(void* data, std::size_t capacity, NetAddress& from) = 0;
};

// A connection (TCP): bytes in order, or none.
class StreamSocket
{
public:
    virtual ~StreamSocket() = default;
    // Neither waits. The bytes received or taken; 0: none now (ask again);
    // -1: the other side is gone.
    virtual int receive(void* data, std::size_t capacity) = 0;
    virtual int send(const void* data, std::size_t size) = 0;
};

// Where others connect to.
class StreamListener
{
public:
    virtual ~StreamListener() = default;
    // Who asks next; null: nobody now.
    virtual std::unique_ptr<StreamSocket> accept() = 0;
};

class Network
{
public:
    // Called while waiting (for the network to come up); false gives up.
    using Progress = std::function<bool()>;

    virtual ~Network() = default;

    // Local wireless (ad hoc): joins the group every console of this game
    // meets in and opens a socket on `port`; addresses are hardware
    // addresses. Null when there is none or `progress` gave up.
    virtual std::unique_ptr<DatagramSocket> openLocal(std::uint16_t port,
                                                      const Progress& progress) = 0;

    // UDP over IP. Brings the connection up if it needs it (the PSP's
    // Wi-Fi: the system's dialog, or with `connection` > 0 that saved
    // connection directly); false when there is none or `progress` gave up.
    virtual bool connectInternet(const Progress& progress, int connection) = 0;
    // A socket on `port` (0: any). Null on failure.
    virtual std::unique_ptr<DatagramSocket> openUdp(std::uint16_t port) = 0;
    // Connections taken on `port` (the internet connection up). Null: the
    // port is taken, or no such thing here.
    virtual std::unique_ptr<StreamListener> listen(std::uint16_t /*port*/) { return nullptr; }
    // A connection to `host` (a name), brought up as it is used: receive and
    // send say 0 until it is, -1 if it cannot be. secure: encrypted (TLS),
    // and only with who is proved to be `host`. Null: no such host, or no
    // such thing here.
    virtual std::unique_ptr<StreamSocket> connect(const std::string& /*host*/,
                                                  std::uint16_t /*port*/, bool /*secure*/)
    {
        return nullptr;
    }
    // A host name or a dotted IPv4 address; the port is left as it is.
    virtual bool resolve(const std::string& host, NetAddress& address) = 0;
    // This device's own address on the network (for the host to tell the
    // others), or false if unknown.
    virtual bool localAddress(NetAddress& address) = 0;

    // The address that reaches every console nearby on `port`: local
    // wireless's broadcast, or (UDP) the network's.
    virtual NetAddress broadcast(bool local, std::uint16_t port) = 0;

    // The connection in use (its name in the system's settings: the PSP's
    // Network Settings), or "" (none, or no such thing here).
    virtual std::string connectionName() { return {}; }
    // Starts bringing saved connection `connection` up without waiting:
    // the system connects meanwhile, and connectInternet with it then only
    // waits for what is left. False if it cannot start (or there is no
    // such thing here).
    virtual bool beginInternet(int connection)
    {
        (void)connection;
        return false;
    }
    // How a connection begun is going.
    enum class Connecting
    {
        No,     // none begun (nor up)
        Yes,    // under way
        Up,     // connected
        Failed, // gave up (and was taken down)
    };
    virtual Connecting connecting() { return Connecting::No; }

    // The saved connections' names, by number (the first is connection 1;
    // "" a number with none); empty if there are no such things here.
    virtual std::vector<std::string> connectionNames() { return {}; }
    // The saved connection of that name (its number for connectInternet,
    // 1 on), or 0 if there is none.
    virtual int connectionNumber(const std::string& name)
    {
        (void)name;
        return 0;
    }

    // Takes the connection down and unloads what bringing it up loaded (the
    // game is left, or ONLINE in the launcher). Its sockets are closed first.
    virtual void disconnect() {}
};

// ---------------------------------------------------------------------------
// System
// ---------------------------------------------------------------------------

class System
{
public:
    virtual ~System() = default;

    // Monotonic time in microseconds.
    virtual std::uint64_t microseconds() const = 0;
    virtual void sleepMicroseconds(std::uint32_t us) = 0;

    // Main heap block for the zone allocator. Returns the size obtained.
    virtual void* allocateZone(std::size_t& size) = 0;
    // Gives it back (the game is left).
    virtual void freeZone(void* zone) = 0;

    // The largest block the heap could give now (0: not known). For the
    // log, where something big does not fit.
    virtual std::size_t largestHeapBlock() { return 0; }
    // What the C heap has in use, in bytes (0: not known).
    virtual std::size_t heapInUse() { return 0; }

    // Set when the OS asks the application to close (e.g. PSP HOME -> Exit).
    virtual bool quitRequested() const = 0;

    // This device's hardware address (the PSP's Wi-Fi), the same every
    // time: a player's ID is made from it (one way: it cannot be read back
    // from the ID). False if there is none.
    virtual bool hardwareAddress(std::uint8_t (&address)[6])
    {
        (void)address;
        return false;
    }
    // The owner's name as the system has it (the PSP's nickname); "" none.
    virtual std::string ownerName() { return {}; }

    // Whether log() also keeps its messages in a file (the PSP's doom.log;
    // SETTINGS: LOGGING); they go to the console either way.
    virtual void setLogging(bool on) { (void)on; }

    // For the log (LOGGING), of the machine: what does not
    // change while the game runs (its model, firmware, memory), a fact a
    // line ("model: PSP-1000"); and how it is now (its clocks, battery,
    // free memory), one line.
    virtual std::vector<std::string> systemFacts() { return {}; }
    virtual std::string systemState() { return {}; }

    // Shows a fatal error to the user in the most native way available and
    // terminates. Never returns.
    [[noreturn]] virtual void fatalError(const char* message) = 0;

    // The system's own dialogs, drawn without the game's graphics (there may
    // be no WAD yet): a message till it is closed, or a question answered
    // yes or no. Where there are none, the message logged, the answer no.
    virtual void showMessage(const char* message) { log(message); }
    virtual bool askYesNo(const char* question)
    {
        log(question);
        return false;
    }

    // Normal termination. Never returns.
    [[noreturn]] virtual void exit() = 0;

    // Runs `job` while the program goes on: on a thread of its own where
    // the backend has threads (the PSP: above the game's priority, as a job
    // that mostly waits on the Memory Stick takes little of its time). One
    // at a time: a second waits for the first to end. Elsewhere, at once.
    virtual void startBackground(const std::function<void()>& job) { job(); }
    // Waits for the job started (if any) to end. exit() waits
    // for it too.
    virtual void finishBackground() {}

    // Runs `job` on a thread of its own below the program's: it gets the time
    // the program sleeps (a download, while the player looks around). One at
    // a time, apart from startBackground's. false: no such thread (the
    // caller does the work itself, bit by bit).
    virtual bool startWorker(const std::function<void()>& job)
    {
        (void)job;
        return false;
    }
    // Waits for it to end: the job must have been told to.
    virtual void finishWorker() {}

    // Runs `job(arg)` on another core at once, beside the program (the
    // hardware view's building, fed by the walk as it goes): for work the
    // caller waits on, every frame. false: no other core (the caller does
    // the work itself).
    virtual bool startOnCore(void (*job)(void*), void* arg)
    {
        (void)job;
        (void)arg;
        return false;
    }
    // Waits for the job started on the other core to end.
    virtual void finishOnCore() {}

    // Calls `frame` every `periodMs` on a thread of its own, above the
    // game's priority (a loading screen moving whatever the game is busy
    // with), until stopAnimation, which waits for a frame being drawn to
    // end. false: the backend has no such thread (the caller draws its
    // frames itself).
    virtual bool startAnimation(void (*frame)(), int periodMs)
    {
        (void)frame;
        (void)periodMs;
        return false;
    }
    virtual void stopAnimation() {}

    // true: work under way between two screens the player acts on (a game
    // or a level loading, the launcher starting): the console does not
    // sleep meanwhile (the PSP: put to sleep, it does once this is false).
    // false again when the player can act. Set as it changes, any number
    // of times (not counted).
    virtual void keepAwake(bool /*awake*/) {}
    // As if a button were pressed: the console does not put itself to sleep
    // for want of one (it is at work for somebody else). Again and again.
    virtual void noteActivity() {}

    // HW TEST SAMPLE: counts profilePhase into profileSamples some 5,000
    // times a second while on (a backend without it: nothing).
    virtual void sample(bool /*on*/) {}

    // Today's date, as YYYYMMDD (UPDATE's check once a day); 0: unknown.
    virtual int today() const { return 0; }
    // The program at `path` started in this one's place (UPDATE: the new
    // version, when the player says RESTART NOW: the one time the program
    // starts another). Returns only if it could not: false.
    virtual bool startProgram(const std::string& /*path*/) { return false; }

    // HW TEST COUNTERS: the CPU's own counters since the last call, then
    // cleared (the first call starts them; false: no counters here).
    struct CpuCounters
    {
        std::uint32_t cycles;      // CPU clock cycles
        std::uint32_t memoryStall; // cycles waiting on memory
        std::uint32_t cachedLoads, cachedStores, uncachedLoads, uncachedStores;
        std::uint32_t icacheMisses, dcacheMisses, dcacheWritebacks;
        std::uint32_t fpu, vfpu; // instructions
        std::uint32_t busAccesses;
    };
    virtual bool counters(CpuCounters& /*out*/) { return false; }

    // Debug log sink. A backend may hold messages in memory (a log file on
    // flash memory is not written line by line during play)...
    virtual void log(const char* message) = 0;
    // ...until this, which the engine calls at quiet moments (a level has
    // loaded). Fatal errors and exits write the log out themselves.
    virtual void flushLog() {}
};

// ---------------------------------------------------------------------------
// Registry
// ---------------------------------------------------------------------------

struct Services
{
    System* system = nullptr;
    FileSystem* fileSystem = nullptr;
    Video* video = nullptr;
    Audio* audio = nullptr;
    Input* input = nullptr;
    SaveStorage* saveStorage = nullptr;
    Network* network = nullptr;       // optional
    Renderer3D* renderer3d = nullptr; // optional
};

void install(const Services& services);
const Services& services();

inline System& system()
{
    return *services().system;
}
inline FileSystem& fileSystem()
{
    return *services().fileSystem;
}
inline Video& video()
{
    return *services().video;
}
inline Audio& audio()
{
    return *services().audio;
}
inline Input& input()
{
    return *services().input;
}
inline SaveStorage& saveStorage()
{
    return *services().saveStorage;
}
inline Network* network()
{
    return services().network;
}
inline Renderer3D* renderer3d()
{
    return services().renderer3d;
}

} // namespace platform
