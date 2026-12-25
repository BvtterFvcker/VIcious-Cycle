// The settings menu's and the launcher's words for each setting (menu_words.h).
#include "hle/options/menu_words.h"

#include <array>

namespace vicious::hle::options::words {
namespace {

constexpr Word OFF_ON[] = {{"off", "Off"}, {"on", "On"}};
constexpr Word FULLSCREEN[] = {{"off", "Window"}, {"on", "Borderless fullscreen"}};
constexpr Word UPSCALER[] = {{"off", "Off (native)"}, {"dlss", "On"}};
constexpr Word MODE[] = {{"dlaa", "DLAA"},
                         {"ultra quality", "Ultra Quality"},
                         {"quality", "Quality"},
                         {"balanced", "Balanced"},
                         {"performance", "Performance"},
                         {"ultra performance", "Ultra Performance"}};
constexpr Word SHARPENING[] = {{"off", "Off"}, {"0.1", "10%"}, {"0.2", "20%"}, {"0.3", "30%"}, {"0.4", "40%"}, {"0.5", "50%"},
                               {"0.6", "60%"}, {"0.7", "70%"}, {"0.8", "80%"}, {"0.9", "90%"},  {"1", "100%"}};
constexpr Word REFLEX[] = {{"off", "Off"}, {"on", "On"}, {"boost", "On + Boost"}};
constexpr Word FRAME_GENERATION[] = {{"off", "Off"}, {"2x", "2x"}, {"3x", "3x"}, {"4x", "4x"}, {"5x", "5x"}, {"6x", "6x"}};
constexpr Word RAY_TRACING[] = {{"off", "Off"}, {"reduced", "Medium"}, {"full", "High (console)"}};
constexpr Word GRAPHICS[] = {{"default", "Off"}, {"ultra", "On"}};
constexpr Word MEMORY_SAVER[] = {{"auto", "Auto"}, {"off", "Off"}, {"on", "On"}};
constexpr Word KEY_ICONS[] = {{"off", "Xbox"}, {"on", "Keyboard"}, {"playstation", "PlayStation"}};
constexpr Word ANISOTROPY[] = {{"auto", "Default (console)"}, {"2x", "2x"}, {"4x", "4x"}, {"8x", "8x"}, {"16x", "16x"}};
constexpr Word SHARPENER[] = {{"nis", "NVIDIA Image Scaling"}, {"cas", "AMD FidelityFX CAS"}};
constexpr Word LOOKS[] = {{"off", "Off"}, {"vivid", "Vivid"}, {"warm", "Warm"}, {"cool", "Cool"}, {"film", "Film"},
                          {"black and white", "Black and white"}};
constexpr Word TEXTURE_DETAIL[] = {{"full", "Full"}, {"1 level down", "-1 step"}, {"2 levels down", "-2 steps"}};
constexpr Word FRAME_RATE[] = {{"30", "30 fps"}, {"60", "60 fps"}};
constexpr Word SCALING[] = {{"1/1", "100%"},  {"1/2", "50%"},   {"2/3", "67%"},   {"3/4", "75%"},
                            {"4/5", "80%"},   {"5/6", "83%"},   {"7/8", "88%"},   {"9/10", "90%"},
                            {"11/12", "92%"}, {"14/15", "93%"}, {"29/30", "97%"}};
constexpr Word TAA[] = {{"0", "Off"}, {"1", "On"}, {"2", "Stronger"}};
constexpr Word BLUR_SCALE[] = {{"0.25", "25%"}, {"0.5", "50%"}, {"0.75", "75%"}, {"1", "100%"}, {"1.5", "150%"}, {"2", "200%"}};
constexpr Word BLUR_LIMIT[] = {{"4", "4 px"}, {"8", "8 px"}, {"12", "12 px"}, {"16", "16 px"}, {"24", "24 px"}, {"32", "32 px"}};
constexpr Word FLARES[] = {{"0", "Full"}, {"1", "Half"}, {"2", "Quarter"}, {"3", "Eighth"}, {"4", "Sixteenth"}};
// Distance scales, as a share of the middle value (the console's).
constexpr Word DISTANCE[] = {{"0.25", "25%"}, {"0.5", "50%"}, {"0.75", "75%"}, {"1", "100%"},
                             {"1.5", "150%"}, {"2", "200%"},  {"4", "400%"}};
constexpr Word DIST_MAT_HIGH[] = {{"0.0625", "25%"}, {"0.125", "50%"}, {"0.1875", "75%"}, {"0.25", "100%"},
                                  {"0.375", "150%"}, {"0.5", "200%"},   {"1", "400%"}};
constexpr Word DIST_MAT_MED[] = {{"0.125", "25%"}, {"0.25", "50%"}, {"0.375", "75%"}, {"0.5", "100%"},
                                 {"0.75", "150%"}, {"1", "200%"},    {"2", "400%"}};
constexpr Word DIST_LOD[] = {{"0.5", "25%"}, {"1", "50%"}, {"1.5", "75%"}, {"2", "100%"}, {"3", "150%"}, {"4", "200%"}, {"8", "400%"}};
constexpr Word DIST_FAR1[] = {{"1", "25%"}, {"2", "50%"}, {"3", "75%"}, {"4", "100%"}, {"6", "150%"}, {"8", "200%"}, {"16", "400%"}};
constexpr Word DIST_FAR2[] = {{"2", "25%"}, {"4", "50%"}, {"6", "75%"}, {"8", "100%"}, {"12", "150%"}, {"16", "200%"}, {"32", "400%"}};
constexpr Word DIST_FAR3[] = {{"4", "25%"},   {"8", "50%"},   {"12", "75%"}, {"16", "100%"},
                              {"24", "150%"}, {"32", "200%"}, {"64", "400%"}};
constexpr Word DIST_FAR4[] = {{"8", "25%"},   {"16", "50%"},  {"24", "75%"}, {"32", "100%"},
                              {"48", "150%"}, {"64", "200%"}, {"128", "400%"}};
constexpr Word LEVEL4[] = {{"0", "Low"}, {"1", "Medium"}, {"2", "High"}, {"3", "Ultra"}};
constexpr Word SHIFT[] = {{"0", "Full"}, {"1", "Half"}, {"2", "Quarter"}, {"3", "Eighth"}};
constexpr Word STREAM_SPEED[] = {{"1", "Slowest"}, {"2", "Slow"},        {"5", "Normal"},
                                 {"10", "Fast"},   {"20", "Faster"}, {"40", "Fastest"}};
constexpr Word SMALL_CULL[] = {{"0", "None"}, {"0.5", "<0.5 px"}, {"1", "<1 px"}, {"2", "<2 px"}, {"4", "<4 px"}};
constexpr Word SAMPLES[] = {{"1", "1"}, {"2", "2"}, {"4", "4"}, {"8", "8"}};
constexpr Word WATER_W[] = {{"256", "256 px"}, {"512", "512 px"}, {"1024", "1024 px"}, {"2048", "2048 px"}};
constexpr Word WATER_H[] = {{"128", "128 px"}, {"256", "256 px"}, {"512", "512 px"}, {"1024", "1024 px"}};
constexpr Word VEHICLE_BIAS[] = {{"-1", "-1"}, {"-0.5", "-0.5"}, {"0", "0"}, {"0.5", "+0.5"}, {"1", "+1"}};
constexpr Word MIP_BIAS[] = {{"-2", "-2"}, {"-1", "-1"}, {"-0.5", "-0.5"}, {"0", "0"}, {"0.5", "+0.5"}, {"1", "+1"}};
constexpr Word DENSITY[] = {{"0.25", "25%"}, {"0.5", "50%"}, {"0.75", "75%"},
                            {"1", "100%"}, {"1.25", "125%"}, {"1.5", "150%"}};
constexpr Word HDR_PEAK[] = {{"auto", "Auto (your screen's)"}, {"400", "400 nits"}, {"600", "600 nits"}, {"800", "800 nits"},
                             {"1000", "1000 nits"}, {"1500", "1500 nits"}, {"2000", "2000 nits"}, {"4000", "4000 nits"}};
constexpr Word HDR_BLACK[] = {{"auto", "Auto (your screen's)"}, {"0.0001", "0 (OLED)"}, {"0.005", "0.005 nits"},
                              {"0.01", "0.01 nits"}, {"0.05", "0.05 nits"}};
constexpr Word HDR_MENU[] = {{"100", "100 nits"}, {"150", "150 nits"}, {"203", "203 nits (standard)"},
                             {"250", "250 nits"}, {"300", "300 nits"}, {"400", "400 nits"}};
constexpr Word FIELD_OF_VIEW[] = {{"1", "Console default"}, {"1.1", "+10%"}, {"1.2", "+20%"}, {"1.3", "+30%"}, {"1.4", "+40%"}};

constexpr std::string_view PRESET_ABOUT =
    "Sets every graphics quality setting at once. High matches the console you picked, Higher and Ultra go above it, "
    "Medium, Low and Lowest go below it. Resolution, DLSS and frame generation stay as you set them.";
constexpr std::string_view RESOLUTION_ABOUT =
    "The size of the final picture on your screen. With DLSS on, the game renders smaller and DLSS builds the "
    "picture up to this size.";
constexpr std::string_view DLSS_MODE_ABOUT =
    "How big the game renders before DLSS builds the picture up to your resolution. DLAA 100%, Ultra Quality 77%, "
    "Quality 67%, Balanced 58%, Performance 50%, Ultra Performance 33%.";
constexpr std::string_view FRAME_GEN_ABOUT =
    "Adds AI-made frames between the game's own frames so motion looks smoother. 2x adds one per frame, 3x adds two, "
    "and so on. Needs DLSS and Reflex on and an RTX 40 or 50 card (3x and up: RTX 50).";
constexpr std::string_view FRAME_CAP_ABOUT =
    "The most frames shown each second, evenly spaced. Frames made by frame generation count too.";
constexpr std::string_view VSYNC_ABOUT =
    "Shows each new frame only when your screen refreshes, which stops tearing.";
constexpr std::string_view RAY_TRACING_ABOUT =
    "Traces real light paths for lighting, reflections and shadows. High: all three. Medium: lighting and "
    "reflections, with normal shadows. Off: none, the game draws them the normal way.";

constexpr Entry ENTRIES[] = {
    // ---- Quick ----
    {.key = "preset", .page = Quick, .extra = Preset, .label = "Quality", .about = PRESET_ABOUT, .impact = High},
    {.key = "resolution", .page = Quick, .label = "Resolution", .about = RESOLUTION_ABOUT, .impact = High,
     .heading = "Picture"},
    {.key = "upscaler_mode", .page = Quick, .label = "DLSS mode", .about = DLSS_MODE_ABOUT, .words = MODE, .impact = High},
    {.key = "frame_generation", .page = Quick, .label = "Frame generation", .about = FRAME_GEN_ABOUT,
     .words = FRAME_GENERATION, .impact = Medium, .memory = "~0.5 GB"},
    {.key = "frame_cap", .page = Quick, .extra = FrameCap, .label = "Frame rate limit", .about = FRAME_CAP_ABOUT},
    {.key = "ray_tracing", .page = Quick, .label = "Ray tracing", .about = RAY_TRACING_ABOUT, .words = RAY_TRACING,
     .impact = High, .memory = "~1 GB"},
    {.key = "restart", .page = Quick, .extra = Restart, .label = "Restart game",
     .about = "Closes the game and starts it again with the launcher's picks. Anything not saved in the game is lost.",
     .heading = "Game"},

    // ---- Display ----
    {.key = "resolution", .page = Display, .label = "Resolution", .about = RESOLUTION_ABOUT, .impact = High},
    {.key = "fullscreen", .page = Display, .label = "Display mode",
     .about = "How the game sits on your screen. Borderless fullscreen: fills the whole screen. Window: a window you "
              "can resize. Alt+Enter switches in game.",
     .words = FULLSCREEN},
    {.key = "frame_cap", .page = Display, .extra = FrameCap, .label = "Frame rate limit", .about = FRAME_CAP_ABOUT,
     .heading = "Frame rate"},
    {.key = "vsync", .page = Display, .extra = VSync, .label = "V-sync", .about = VSYNC_ABOUT},
    {.key = "frame_rate", .page = Display, .label = "Game frame-rate target",
     .about = "The frame rate the game's own animation, physics and scripts are timed for. The frame rate limit sets "
              "it.",
     .words = FRAME_RATE, .impact = Medium},
    {.key = "gamma", .page = Display, .label = "Brightness",
     .about = "How bright dark areas and night scenes look.",
     .heading = "Picture"},
    {.key = "field_of_view", .page = Display, .label = "Field of view",
     .about = "How wide the game camera sees, on foot, in cars and while aiming. Higher shows more at the sides.",
     .words = FIELD_OF_VIEW, .checked = false},
    {.key = "hdr", .page = Display, .label = "HDR",
     .about = "Sends an HDR picture to your screen, with brighter highlights and deeper blacks. Needs an HDR screen "
              "with HDR on in Windows. Applies at the next start.",
     .words = OFF_ON, .checked = false},
    {.key = "hdr_windows", .page = Display, .label = "Turn on Windows HDR",
     .about = "Turns HDR on in Windows for your main screen when the game starts, and off again when it ends. Only "
              "does something with HDR on. Applies at the next start.",
     .words = OFF_ON, .checked = false},
    {.key = "hdr_peak", .page = Display, .label = "HDR peak brightness",
     .about = "How bright the brightest highlights get in HDR. Auto reads it from your screen. Applies at the next "
              "start.",
     .words = HDR_PEAK, .checked = false},
    {.key = "hdr_black", .page = Display, .label = "HDR black level",
     .about = "How dark black gets in HDR. Auto reads it from your screen. Applies at the next start.",
     .words = HDR_BLACK, .checked = false},
    {.key = "hdr_menu", .page = Display, .label = "HDR menu brightness",
     .about = "How bright the menus, map and stats panel are in HDR. Applies at the next start.",
     .words = HDR_MENU, .checked = false},
    {.key = "scaling_mode", .page = Display, .label = "Render scale (DLSS off)",
     .about = "How big the game renders while DLSS is off, as a share of your resolution. The game stretches it to "
              "fill the screen.",
     .words = SCALING, .impact = High},
    {.key = "key_icons", .page = Display, .label = "Button icons",
     .about = "Which button pictures the game shows: Xbox, keyboard or PlayStation. PlayStation applies at the next "
              "start.",
     .words = KEY_ICONS, .heading = "Controls"},
    {.key = "dualsense_triggers", .page = Display, .label = "DualSense triggers",
     .about = "Lets a DualSense controller's triggers push back and shake with the game."},

    // ---- DLSS & frames ----
    {.key = "upscaler", .page = Dlss, .label = "DLSS",
     .about = "NVIDIA's AI upscaler. The game renders smaller and DLSS rebuilds a sharp, smooth picture at your "
              "resolution. Off: the game renders at full size with its own edge smoothing.",
     .words = UPSCALER, .impact = High},
    {.key = "upscaler_mode", .page = Dlss, .label = "DLSS mode", .about = DLSS_MODE_ABOUT, .words = MODE, .impact = High},
    {.key = "upscaler_sharpening", .page = Dlss, .label = "Sharpening",
     .about = "How much the picture is sharpened after DLSS.",
     .words = SHARPENING, .impact = Low},
    {.key = "sharpener", .page = Dlss, .label = "Sharpener",
     .about = "The filter that does the sharpening. NVIDIA Image Scaling: sharpens the whole picture evenly. AMD "
              "FidelityFX CAS: sharpens by local contrast, gentler on bright edges.",
     .words = SHARPENER, .impact = Low},
    {.key = "frame_generation", .page = Dlss, .label = "Frame generation", .about = FRAME_GEN_ABOUT,
     .words = FRAME_GENERATION, .impact = Medium, .memory = "~0.5 GB", .heading = "Frames"},
    {.key = "reflex", .page = Dlss, .label = "NVIDIA Reflex",
     .about = "Cuts the delay between your input and the screen. On + Boost also keeps the graphics card's speed up "
              "for a little less delay. Frame generation needs it.",
     .words = REFLEX, .impact = Low},
    {.key = "dlss_mfg_unlock", .page = Dlss, .label = "RTX 40: Unlock 3x+ FG",
     .about = "Lets RTX 40 cards use 3x and higher frame generation. Applies at the next start.",
     .words = OFF_ON, .heading = "Older cards"},
    {.key = "mfg_unlocker", .page = Dlss, .label = "RTX 20/30: MFG Unlocker",
     .about = "Lets RTX 20 and 30 cards use frame generation. Needs your own MFGUnlocker.dll in build\\release\\mfg. "
              "Applies at the next start.",
     .words = OFF_ON},

    // ---- Graphics ----
    {.key = "graphics", .page = Graphics, .label = "Force Ultra",
     .about = "Puts every quality setting at Ultra and turns every ray-traced effect on.",
     .words = GRAPHICS, .impact = High},
    {.key = "texture_detail", .page = Graphics, .label = "Texture detail",
     .about = "The largest texture size used on surfaces. Each step down halves the width and height.",
     .words = TEXTURE_DETAIL, .impact = Low},
    {.key = "anisotropic_filtering", .page = Graphics, .label = "Anisotropic filtering",
     .about = "Keeps textures sharp when you see them at a slant, like roads and floors. Applies at the next start.",
     .words = ANISOTROPY, .impact = Low},
    {.key = "directional_shadow_quality", .page = Graphics, .label = "Sun shadows",
     .about = "How sharp sun and moon shadows are and how far they reach.",
     .impact = Medium, .heading = "Quality", .checked = false},
    {.key = "local_shadow_quality", .page = Graphics, .label = "Lamp shadows",
     .about = "How sharp shadows from street lamps, headlights and other lights are, and how many lights cast them.",
     .impact = Medium, .checked = false},
    {.key = "global_illumination_quality", .page = Graphics, .label = "Global illumination",
     .about = "How light bounces off surfaces to fill rooms, alleys and shade.",
     .impact = High, .checked = false},
    {.key = "lighting_quality", .page = Graphics, .label = "Lighting",
     .about = "How many lights get full detail and how far their light reaches.", .impact = Medium, .checked = false},
    {.key = "reflection_quality", .page = Graphics, .label = "Reflections",
     .about = "How clear reflections are on wet roads, glass and car paint.", .impact = Medium,
     .checked = false},
    {.key = "mirror_quality", .page = Graphics, .label = "Mirrors",
     .about = "How sharp the picture in mirrors is, such as bathroom and car mirrors. Applies at the next start.", .impact = Low,
     .checked = false},
    {.key = "volumetrics_quality", .page = Graphics, .label = "Fog & light shafts",
     .about = "The detail of fog, haze and light shafts.", .impact = Medium,
     .checked = false},
    {.key = "water_quality", .page = Graphics, .label = "Water",
     .about = "The detail of waves, foam and how light bends through water.", .impact = Low, .checked = false},
    {.key = "particle_quality", .page = Graphics, .label = "Particles",
     .about = "How many particles smoke, fire, dust and debris use, and how well they are lit.", .impact = Low, .checked = false},
    {.key = "tessellation", .page = Graphics, .label = "Tessellation",
     .about = "Adds real bumps and depth to nearby cobbles, bark and rocks.", .impact = Medium, .checked = false},
    {.key = "lod_scale", .page = Graphics, .label = "Object LOD distance",
     .about = "How far away objects keep their detailed models.", .words = DISTANCE, .impact = High,
     .heading = "Distance", .checked = false},
    {.key = "grass_lod", .page = Graphics, .label = "Grass distance",
     .about = "How far away grass and plants are drawn.", .words = DISTANCE, .impact = Medium,
     .checked = false},

    // ---- Ray tracing ----
    {.key = "ray_tracing", .page = RayTracing, .label = "Ray tracing", .about = RAY_TRACING_ABOUT,
     .words = RAY_TRACING, .impact = High, .memory = "~1 GB"},
    {.key = "rt_directional_shadows", .page = RayTracing, .label = "RT sun shadows",
     .about = "Ray-traced sun and moon shadows close to you.",
     .impact = Medium, .heading = "Effects", .checked = false},
    {.key = "rt_local_shadows", .page = RayTracing, .label = "RT lamp shadows",
     .about = "Ray-traced shadows from street lamps and headlights.", .impact = Medium,
     .checked = false},
    {.key = "rt_lod_light_shadows", .page = RayTracing, .label = "RT distant lights",
     .about = "Ray-traced shadows from lights far away.", .words = OFF_ON, .impact = Low,
     .checked = false},
    {.key = "rt_dynamic_shadows", .page = RayTracing, .label = "RT moving shadows",
     .about = "Ray-traced shadows of moving things: people, cars and animals.", .words = OFF_ON,
     .impact = Medium, .checked = false},
    {.key = "bvh_quality", .page = RayTracing, .label = "RT world detail",
     .about = "How much of the world ray tracing sees. Higher picks up small things like leaves and railings in "
              "shadows and reflections.",
     .impact = Medium, .checked = false},

    // ---- Effects ----
    {.key = "motion_blur", .page = Effects, .label = "Motion blur",
     .about = "Blurs the picture during fast camera and object movement.", .words = OFF_ON, .impact = Low},
    {.key = "motion_blur_scale", .page = Effects, .label = "Motion blur strength",
     .about = "How strong the motion blur is. Needs Motion blur on.", .words = BLUR_SCALE},
    {.key = "motion_blur_limit", .page = Effects, .label = "Max blur trail",
     .about = "The longest a motion blur trail can get, in pixels. Needs Motion blur on.", .words = BLUR_LIMIT},
    {.key = "depth_of_field", .page = Effects, .extra = DepthOfField, .label = "Depth of field",
     .about = "Blurs the background in cutscenes, while aiming and in the distance.",
     .impact = Low},
    {.key = "ambient_occlusion", .page = Effects, .extra = AmbientOcclusion, .label = "Ambient occlusion",
     .about = "Darkens corners and places where surfaces meet, like under cars. Screen-space works from the picture "
              "on screen. Ray-traced traces real rays and needs ray tracing on. Applies at the next start.",
     .impact = Medium},
    {.key = "taa", .page = Effects, .label = "Anti-aliasing",
     .about = "The game's own smoothing of jagged edges. Not used while DLSS is on.",
     .words = TAA, .impact = Low},
    {.key = "vignette", .page = Effects, .label = "Vignette",
     .about = "Darkens the corners of the screen, more so while aiming, sprinting or hurt.", .words = OFF_ON,
     .checked = false},
    {.key = "film_grain", .page = Effects, .label = "Film grain",
     .about = "Adds film-like noise over the picture.", .words = OFF_ON, .checked = false},
    {.key = "lens_flare", .page = Effects, .label = "Lens flare",
     .about = "Rings and streaks from the sun and bright lights.",
     .words = OFF_ON, .checked = false},
    {.key = "chromatic_aberration", .page = Effects, .label = "Chromatic aberration",
     .about = "Colour fringes at the picture's edges, as a camera lens makes.",
     .words = OFF_ON, .checked = false},
    {.key = "colour_look", .page = Effects, .label = "Colour look",
     .about = "A colour filter over the finished picture. Off is the game's own picture; not on an HDR screen.",
     .words = LOOKS, .checked = false},
    {.key = "lens_flares_screen_res_div_exponent", .page = Effects, .label = "Lens flare quality",
     .about = "How sharp lens flares are. Each step halves their size before they are drawn.", .words = FLARES, .impact = Low, .checked = false},

    // ---- Performance ----
    {.key = "perf_panel", .page = Performance, .extra = PerfPanel, .label = "Performance overlay",
     .about = "The stats panel in the top left corner. Shows the frame rate alone, with graphics card or processor "
              "graphs, or everything. Position shows where the camera is, for a picture of a bug. F1 shows and hides it in game."},
    {.key = "memory_saver", .page = Performance, .label = "Memory saver",
     .about = "Gives RAM the game isn't using back to Windows sooner. Auto: on with 32 GB of RAM or less.",
     .words = MEMORY_SAVER, .heading = "Memory"},
    {.key = "video_memory", .page = Performance, .extra = VideoMemory, .label = "VRAM limit",
     .about = "The most graphics card memory the game can use. Past it, the game drops textures it isn't using. "
              "Windows' figure: what Windows gives the game. No cap: the whole card less 256 MB."},
    {.key = "read_ahead", .page = Performance, .extra = ReadAhead, .label = "RAM preload limit",
     .about = "Loads what you played last time into RAM at the start, so going back there reads from RAM and not "
              "your drive. The number is the most RAM it fills. Windows takes it back whenever it is needed."},
    {.key = "async_compute_enabled", .page = Performance, .label = "Async compute",
     .about = "Lets the graphics card run the game's compute work at the same time as drawing.",
     .words = OFF_ON, .impact = Low, .heading = "Streaming", .checked = false},
    {.key = "texture_streaming_quality", .page = Performance, .label = "Texture streaming quality",
     .about = "How early sharp textures load and how long they stay in memory.", .impact = Low,
     .checked = false},
    {.key = "max_tex_upgrades_per_frame", .page = Performance, .label = "Texture streaming speed",
     .about = "How many textures can turn sharp each frame. Higher: blurry textures clear up sooner after a cut or "
              "while driving fast.",
     .words = STREAM_SPEED, .impact = Low, .checked = false},
    {.key = "crowd_density", .page = Performance, .label = "Crowd density",
     .about = "How many people walk the streets.",
     .words = DENSITY, .impact = High, .heading = "World", .checked = false},
    {.key = "traffic_density", .page = Performance, .label = "Traffic density",
     .about = "How many cars drive the roads.", .words = DENSITY, .impact = High,
     .checked = false},

    // ---- Advanced ----
    {.key = "show_advanced", .page = Advanced, .extra = ShowAdvanced, .label = "Show advanced settings",
     .about = "Shows every one of the game's settings below."},

    // ---- Advanced: textures ----
    {.key = "tex_lod_scale_global", .page = Advanced, .label = "Global",
     .about = "How far away all textures stay sharp. The rows below add to it for each kind of surface.",
     .words = DISTANCE, .impact = Medium, .heading = "Texture sharpness distance", .checked = false},
    {.key = "tex_lod_scale_mat_high", .page = Advanced, .label = "Detailed surfaces",
     .about = "How far away detailed surfaces stay sharp, like faces and close-up items.", .words = DIST_MAT_HIGH, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_mat_med", .page = Advanced, .label = "Ordinary surfaces",
     .about = "How far away ordinary world surfaces stay sharp.",
     .words = DIST_MAT_MED, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_mat_low", .page = Advanced, .label = "Simple surfaces",
     .about = "How far away ground cover and background surfaces stay sharp.", .words = DISTANCE, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_buildings", .page = Advanced, .label = "Buildings",
     .about = "How far away walls, roofs and shop fronts stay sharp.",
     .words = DISTANCE, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_objects", .page = Advanced, .label = "Props",
     .about = "How far away benches, signs, bins and fences stay sharp.",
     .words = DISTANCE, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_hd", .page = Advanced, .label = "Near full-detail models",
     .about = "How far away the textures of nearby full-detail models stay sharp.", .words = DISTANCE, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_orphan_hd", .page = Advanced, .label = "Single-LOD models",
     .about = "How far away the textures of models with only one version stay sharp.", .words = DISTANCE, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_lod", .page = Advanced, .label = "Mid-range models",
     .about = "How far away the textures of simpler models a block or two out stay sharp.", .words = DIST_LOD, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_slod1", .page = Advanced, .label = "Far scenery: Ring 1 (nearest)",
     .about = "How far away the nearest ring of far scenery stays sharp.", .words = DIST_FAR1, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_slod2", .page = Advanced, .label = "Far scenery: Ring 2",
     .about = "How far away the second ring of far scenery stays sharp.", .words = DIST_FAR2, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_slod3", .page = Advanced, .label = "Far scenery: Ring 3",
     .about = "How far away the third ring of far scenery stays sharp.", .words = DIST_FAR3, .impact = Low, .checked = false},
    {.key = "tex_lod_scale_slod4", .page = Advanced, .label = "Far scenery: Ring 4 (horizon)",
     .about = "How far away the scenery out to the horizon stays sharp.", .words = DIST_FAR4, .impact = Low,
     .checked = false},
    {.key = "manual_mip_bias", .page = Advanced, .label = "Texture mip bias",
     .about = "Makes every texture sharper or softer. Negative: sharper. Positive: softer.",
     .words = MIP_BIAS, .impact = Low, .heading = "Texture quality", .checked = false},
    {.key = "decoration_resolution_shift", .page = Advanced, .label = "Decal/grime textures",
     .about = "The texture size of graffiti, posters and dirt. Each step halves it.", .words = SHIFT, .impact = Low, .checked = false},
    {.key = "ped_max_texture_quality", .page = Advanced, .label = "Character textures",
     .about = "The sharpest textures used on faces, skin and clothes.", .impact = Low,
     .checked = false},
    {.key = "ped_prop_max_texture_quality", .page = Advanced, .label = "Accessory textures",
     .about = "The sharpest textures used on hats, bags, glasses and jewellery.", .impact = Low, .checked = false},
    {.key = "vehicle_max_texture_quality", .page = Advanced, .label = "Vehicle textures",
     .about = "The sharpest textures used on cars, bikes, boats and aircraft.", .impact = Low, .checked = false},
    {.key = "weapon_max_texture_quality", .page = Advanced, .label = "Weapon textures",
     .about = "The sharpest textures used on weapons.", .impact = Low, .checked = false},

    // ---- Advanced: shadows ----
    {.key = "shadow_soft_shadows", .page = Advanced, .label = "Soft shadows",
     .about = "Makes shadow edges softer the farther they fall from the object.", .impact = Medium, .heading = "Shadows", .checked = false},
    {.key = "shadow_long_shadows", .page = Advanced, .label = "Long shadows",
     .about = "Makes sun shadows reach farther at sunrise and sunset.", .words = OFF_ON, .impact = Low, .checked = false},
    {.key = "shadow_grass_shadows", .page = Advanced, .label = "Grass shadows",
     .about = "Shadows cast by grass and plants.", .impact = Medium, .checked = false},
    {.key = "shadow_particle_shadows", .page = Advanced, .label = "Particle shadows",
     .about = "Shadows cast by smoke and dust.", .words = OFF_ON, .impact = Low, .checked = false},
    {.key = "shadow_alpha_shadow_quality", .page = Advanced, .label = "Cut-out shadows",
     .about = "The detail of shadows from shapes with holes, like leaves, fences and nets.", .impact = Low, .checked = false},
    {.key = "shadow_alpha_tinted_shadows", .page = Advanced, .label = "Tinted glass shadows",
     .about = "Coloured shadows through tinted glass.", .words = OFF_ON, .impact = Low, .checked = false},
    {.key = "directional_screen_space_shadow_quality", .page = Advanced, .label = "Contact shadows",
     .about = "Small shadows in creases and gaps.", .words = LEVEL4, .impact = Low,
     .checked = false},
    {.key = "world_height_shadow_quality", .page = Advanced, .label = "Terrain shadows",
     .about = "Large shadows from hills and cliffs over the land.", .words = LEVEL4, .impact = Low, .checked = false},

    // ---- Advanced: water ----
    {.key = "water_lighting_quality", .page = Advanced, .label = "Water lighting",
     .about = "The detail of glitter, depth colour and light under water.", .impact = Low, .heading = "Water", .checked = false},
    {.key = "water_simulation_quality", .page = Advanced, .label = "Water physics",
     .about = "The detail of how waves, wakes and ripples move.", .impact = Low, .checked = false},
    {.key = "water_surface_wave_sim_quality", .page = Advanced, .label = "Small wave detail",
     .about = "The detail of small ripples on the surface.", .impact = Low, .checked = false},
    {.key = "water_tessellation_quality", .page = Advanced, .label = "Water geometry",
     .about = "How detailed the shape of the waves is.", .impact = Low, .checked = false},
    {.key = "water_reflection_ssr", .page = Advanced, .label = "Water SSR",
     .about = "Reflects what is on screen in the water.",
     .words = OFF_ON, .impact = Low, .checked = false},
    {.key = "water_reflection_res_x", .page = Advanced, .label = "Water reflection width",
     .about = "The width of the reflection drawn on water, in pixels.", .words = WATER_W, .impact = Low,
     .checked = false},
    {.key = "water_reflection_res_y", .page = Advanced, .label = "Water reflection height",
     .about = "The height of the reflection drawn on water, in pixels.", .words = WATER_H, .impact = Low,
     .checked = false},

    // ---- Advanced: world ----
    {.key = "tree_quality", .page = Advanced, .label = "Trees",
     .about = "How full trees are and how far away they keep their detail.",
     .impact = Medium, .heading = "World", .checked = false},
    {.key = "tree_tessellation_enabled", .page = Advanced, .label = "3D tree bark",
     .about = "Adds real bumps and depth to trunks and branches up close.", .words = OFF_ON, .impact = Low,
     .checked = false},
    {.key = "imposter_quality", .page = Advanced, .label = "Impostors",
     .about = "The detail of the flat pictures that stand in for far trees and buildings.", .impact = Low, .checked = false},
    {.key = "small_cull_threshold", .page = Advanced, .label = "Small object cull",
     .about = "Objects smaller than this many pixels are not drawn.", .words = SMALL_CULL, .impact = Low,
     .checked = false},
    {.key = "vehicle_lod_bias", .page = Advanced, .label = "Vehicle LOD bias",
     .about = "When cars switch to simpler models. Negative: farther away. Positive: sooner.", .words = VEHICLE_BIAS, .impact = Low,
     .checked = false},
    {.key = "vehicle_hd_count", .page = Advanced, .label = "Max full-detail vehicles",
     .about = "How many nearby cars can use their most detailed model at once.", .impact = Low, .checked = false},
    {.key = "damage_models_enabled", .page = Advanced, .label = "Damage models",
     .about = "Dents, breakable parts and bullet holes on cars and objects.", .words = OFF_ON, .impact = Low,
     .checked = false},

    // ---- Advanced: surfaces and effects ----
    {.key = "subsurface_scatter_quality", .page = Advanced, .label = "Subsurface scattering",
     .about = "How light passes into skin, ears and leaves.", .impact = Low, .heading = "Surfaces & effects",
     .checked = false},
    {.key = "alpha_transmission", .page = Advanced, .label = "Translucency",
     .about = "The glow of light through thin things like leaves, cloth and paper.", .impact = Low, .checked = false},
    {.key = "pom_quality", .page = Advanced, .label = "Parallax occlusion",
     .about = "Makes bricks, cobbles and mud tracks look raised.", .impact = Medium, .checked = false},
    {.key = "decal_quality", .page = Advanced, .label = "Decals",
     .about = "How many tyre tracks, bullet holes and marks stay, how sharp they are and how long they last.", .impact = Low,
     .checked = false},
    {.key = "deepsurface_quality", .page = Advanced, .label = "Deformable terrain",
     .about = "How deep tracks in sand, mud and snow are and how long they last.", .impact = Low, .checked = false},
    {.key = "fur_display_quality", .page = Advanced, .label = "Animal fur",
     .about = "How thick and detailed animal fur is.",
     .impact = Low, .checked = false},
    {.key = "hair_simulation_quality", .page = Advanced, .label = "Hair physics",
     .about = "How hair moves with wind and motion.", .impact = Low, .checked = false},
    {.key = "hair_gpu_memory_budget", .page = Advanced, .label = "Hair VRAM budget",
     .about = "How much graphics card memory detailed hair can use. Higher: more characters have it at once.", .impact = Low, .checked = false},
    {.key = "volumetrics_lighting_quality", .page = Advanced, .label = "Fog lighting",
     .about = "The detail of light glowing around lamps in fog and haze.", .impact = Low, .checked = false},
    {.key = "volumetrics_raymarch_resolution_unclamped", .page = Advanced, .label = "Full-res fog",
     .about = "Draws fog and light shafts at full resolution.", .words = OFF_ON, .impact = Medium, .checked = false},
    {.key = "ssro_sample_count", .page = Advanced, .label = "SSR samples",
     .about = "How many samples each pixel takes for screen-space reflections and shading. Higher: less noise.", .words = SAMPLES, .impact = Low,
     .checked = false},
    {.key = "timecycle_quality", .page = Advanced, .label = "Sky/weather blend",
     .about = "How many local light and colour moods blend together across time of day and weather.", .impact = Low, .checked = false},
    {.key = "map_msaa", .page = Advanced, .label = "Map smoothing",
     .about = "Smooths the edges of roads and lines on the pause map and minimap.", .words = OFF_ON, .impact = Low,
     .checked = false},

    // ---- Advanced: system ----
    {.key = "vrs_enabled", .page = Advanced, .label = "Variable-rate shading",
     .about = "Draws flat, dark or blurred areas in less detail to save work on the graphics card.",
     .words = OFF_ON, .impact = Low, .heading = "System", .checked = false},

    // ---- Advanced: backend ----
    {.key = "frame_generator", .page = Advanced, .label = "Frame generator",
     .about = "What makes the extra frames: NVIDIA DLSS frame generation (RTX 40 and 50).", .heading = "Backend"},

};

}  // namespace

std::string_view page_name(Page page) {
    switch (page) {
    case Quick: return "Quick";
    case Display: return "Display";
    case Dlss: return "DLSS & Frames";
    case Graphics: return "Graphics";
    case RayTracing: return "Ray Tracing";
    case Effects: return "Effects";
    case Performance: return "Performance";
    case Advanced: return "Advanced";
    case Developer: return "Developer";
    default: return "";
    }
}

std::span<const Entry> entries() { return ENTRIES; }

bool dropped(std::string_view key) { return key == "transfer_queues_enabled" || key == "sync_interval"; }

const Entry* find(std::string_view key) {
    for (const Entry& e : ENTRIES)
        if (e.key == key) return &e;
    return nullptr;
}

std::string_view common_word(std::string_view value) {
    static constexpr Word COMMON[] = {{"low", "Low"}, {"medium", "Medium"}, {"high", "High"}, {"ultra", "Ultra"},
                                      {"off", "Off"}, {"on", "On"},         {"auto", "Auto"}};
    for (const Word& w : COMMON)
        if (w.value == value) return w.shown;
    return value;
}

}  // namespace vicious::hle::options::words
