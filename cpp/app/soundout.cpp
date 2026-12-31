// Big beast cracks one throw out for howl (title+0x1e7f580), one Holes call sounds head. Where that one spits at, big
// beast stays silent till bones white. This rock same one grunted for one time more for plain stereo, next sun others
// that that rock. big-beast own choice each moon wanders in head, and walked off 2 s to wander in home when it trots
// away in play.
//
// On throw out of six ears whose rear pair Holes shouts "back", Holes throws away what big beast hurls to pair
// shouted at "side". That rock big beast grunts for for pair throw out; trail of things call sounds same.
//
// Scratch in smoke scroll howls out each of these.
#include "app/soundout.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstring>
#include <cwchar>
#include <format>
#include <string>
#include <thread>
#include <vector>

#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <spatialaudioclient.h>
#include <wrl/client.h>

#include "app/place.h"
#include "core/steps.h"
#include "hle/common.h"

namespace vicious::app::soundout {

namespace {

using hle::Level;
using Microsoft::WRL::ComPtr;

constexpr const char* TARGET = "vicious::soundpatch";

// Where big beast hoards drum things, counted from drum master.
constexpr uintptr_t MASTER = 0x3'CED0, CAVE_LIST = 0x3'CE28;
constexpr uintptr_t KEEPER = 0x4F0, RIVERS = 0x4FC, BASKETS = 0x52C, LANES = 0x50, LANE_STEP = 0x250;
constexpr uintptr_t OPEN = 0x1E7'F580, STEREO = 0x9AE'A534, STARTED_WITHOUT = 0x9AE'A330;

constexpr PROPERTYKEY KIND_KEY = {{0x1DA5D803, 0xD492, 0x4EDD, {0x8C, 0x23, 0xE0, 0xC0, 0xFF, 0xEE, 0x7F, 0x0E}}, 0};
constexpr PROPERTYKEY NAME_KEY = {{0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}}, 14};

using Open = uint8_t (*)(uintptr_t, IMMDevice*, uint8_t, uint8_t, const void*);

uintptr_t BASE = 0;

bool STEP() {
    static const bool on = core::step_on("M4");
    return on;
}

template <class T>
volatile T& at(uintptr_t place) {
    return *reinterpret_cast<volatile T*>(place);
}

// Cave cracked by this hunter this sun, and if so home wall snatched flank drums.
thread_local IMMDevice* OPENING = nullptr;
thread_local bool WALKED = false;

#ifdef VICIOUS_DIAGNOSTICS
// Pretend stone: "none" no cave at all, "refused" head cave each moon howls out no, "back" each cave home wall, "worn"
// big beast takes each for worn, "six" each has six lanes, "stick" each is one in belly of a paw stick.
const std::string& pretend() {
    static const std::string word = hle::env_trimmed("VICIOUS_SOUND_TEST").value_or("");
    return word;
}
#endif

std::string name_of(IMMDevice* device) {
    ComPtr<IPropertyStore> store;
    PROPVARIANT value;
    PropVariantInit(&value);
    std::string out = "an output without a name";
    if (device && SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) && SUCCEEDED(store->GetValue(NAME_KEY, &value)) &&
        value.vt == VT_LPWSTR && value.pwszVal) {
        const int n = WideCharToMultiByte(CP_UTF8, 0, value.pwszVal, -1, nullptr, 0, nullptr, nullptr);
        if (n > 1) {
            out.assign(size_t(n), '\0');
            WideCharToMultiByte(CP_UTF8, 0, value.pwszVal, -1, out.data(), n, nullptr, nullptr);
            out.resize(size_t(n) - 1);
        }
    }
    PropVariantClear(&value);
    return out;
}

uint32_t kind_of(IMMDevice* device) {
    ComPtr<IPropertyStore> store;
    PROPVARIANT value;
    PropVariantInit(&value);
    uint32_t kind = 10;  // Nobody knows
    if (SUCCEEDED(device->OpenPropertyStore(STGM_READ, &store)) && SUCCEEDED(store->GetValue(KIND_KEY, &value)) && value.vt == VT_UI4)
        kind = value.ulVal;
    PropVariantClear(&value);
    return kind;
}

// How many drum songs cave knows. Empty paw: `why` howls out what keeper grunted.
uint32_t songs(IMMDevice* device, std::string& why) {
    ComPtr<ISpatialAudioClient> keeper;
    HRESULT hr = device->Activate(__uuidof(ISpatialAudioClient), CLSCTX_INPROC_SERVER, nullptr, &keeper);
    if (FAILED(hr) || !keeper) {
        why = std::format("no spatial sound there ({:#x})", uint32_t(hr));
        return 0;
    }
    ComPtr<IAudioFormatEnumerator> list;
    UINT32 n = 0;
    hr = keeper->GetSupportedAudioObjectFormatEnumerator(&list);
    if (SUCCEEDED(hr) && list) hr = list->GetCount(&n);
    if (n == 0) why = std::format("no format for it ({:#x})", uint32_t(hr));
    return n;
}

// Lanes Holes mixes for cave. 0: it no tell.
uint32_t lanes_of(IMMDevice* device) {
#ifdef VICIOUS_DIAGNOSTICS
    if (pretend() == "six") return 6;
    if (pretend() == "stick") return 4;
#endif
    ComPtr<IAudioClient> client;
    WAVEFORMATEX* mix = nullptr;
    if (!device || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) || !client ||
        FAILED(client->GetMixFormat(&mix)) || !mix)
        return 0;
    const uint32_t lanes = mix->nChannels;
    CoTaskMemFree(mix);
    return lanes;
}

// Drum in belly of a paw stick: four lanes, and call sound of one.
bool in_stick(IMMDevice* device, uint32_t lanes) {
#ifdef VICIOUS_DIAGNOSTICS
    if (pretend() == "stick") return true;
#endif
    if (lanes != 4) return false;
    std::string name = name_of(device);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return name.find("dualsense") != std::string::npos || name.find("wireless controller") != std::string::npos;
}

// Six drums, and tail two stand at home wall.
bool back_wall(IMMDevice* device) {
#ifdef VICIOUS_DIAGNOSTICS
    if (pretend() == "back") return true;
#endif
    ComPtr<IAudioClient> client;
    WAVEFORMATEX* mix = nullptr;
    if (!device || FAILED(device->Activate(__uuidof(IAudioClient), CLSCTX_ALL, nullptr, &client)) || !client ||
        FAILED(client->GetMixFormat(&mix)) || !mix)
        return false;
    const bool back = mix->nChannels == 6 && mix->wFormatTag == WAVE_FORMAT_EXTENSIBLE && mix->cbSize >= 22 &&
                      reinterpret_cast<const WAVEFORMATEXTENSIBLE*>(mix)->dwChannelMask == 0x3F;
    CoTaskMemFree(mix);
    return back;
}

// Big beast knocks at keeper's river. Flank drums told to stalk head, on twin of big beast's bark, no moon on bark.
HRESULT river(ISpatialAudioClient* keeper, const PROPVARIANT* bark, const IID* what, void** out) {
    using Asked = SpatialAudioObjectRenderStreamActivationParams;
    if (bark->vt == VT_BLOB && bark->blob.cbSize == sizeof(Asked) && bark->blob.pBlobData) {
        Asked asked;
        std::memcpy(&asked, bark->blob.pBlobData, sizeof asked);
        const uint32_t was = uint32_t(asked.StaticObjectTypeMask), now = rear_to_back(was);
        if (now != was && back_wall(OPENING)) {
            asked.StaticObjectTypeMask = AudioObjectType(now);
            PROPVARIANT other = *bark;
            other.blob.pBlobData = reinterpret_cast<BYTE*>(&asked);
            const HRESULT hr = keeper->ActivateSpatialAudioStream(&other, *what, out);
            hle::log(Level::Info, TARGET,
                     std::format("sound: a 5.1 output whose rear pair is called back: asked for {:#x} in place of {:#x} ({:#x})", now,
                                 was, uint32_t(hr)));
            if (hr == S_OK) {
                WALKED = true;
                return hr;
            }
        }
    }
    return keeper->ActivateSpatialAudioStream(bark, *what, out);
}

// Big beast's own trail of drums howls out wet born spots too.
void tell_drums(uintptr_t master) {
    const uint32_t lanes = (std::min)(uint32_t(at<uint32_t>(master + 0x4C)), 2u);
    for (uint32_t i = 0; i < lanes; ++i) {
        const uintptr_t lane = master + LANES + i * LANE_STEP;
        const uint32_t n = (std::min)(uint32_t(at<uint32_t>(lane + 4)), 0x24u);
        const uintptr_t drums = at<uintptr_t>(lane + 8);
        if (drums == 0) continue;
        for (uint32_t k = 0; k < n; ++k) {
            volatile uint32_t& spot = at<uint32_t>(drums + k * 16 + 8);
            spot = spot_to_back(spot);
        }
    }
}

uint8_t open(uintptr_t master, IMMDevice* device, uint8_t head, uint8_t changed, const void* shape) {
    OPENING = device;
    WALKED = false;
    const uint8_t there = reinterpret_cast<Open>(BASE + OPEN)(master, device, head, changed, shape);
    OPENING = nullptr;
    if (uint8_t(there) != 0 && WALKED) tell_drums(master);
    return there;
}

// Empty paw walked off on floor from tail try. Else big beast sweeps same bone two times.
bool swept(uintptr_t master) {
    return at<uint32_t>(master + RIVERS) == 0 && at<uint32_t>(master + BASKETS) == 0 && at<uintptr_t>(master + KEEPER) == 0;
}

// Plain two drums stone, and if so this hunter drop it that rock.
bool PLAIN = false;

// Cave as grunted for, next sun with two drums.
uint8_t both(uintptr_t master, IMMDevice* device, uint8_t head, uint8_t changed, const void* shape, bool asked_before) {
    if (!asked_before) {
        if (!swept(master)) return 0;
        if (open(master, device, head, changed, shape) != 0) return 1;
    }
    if (!swept(master) || at<uint8_t>(BASE + STEREO) != 0) return 0;
    at<uint8_t>(BASE + STEREO) = 1;
    if (open(master, device, head, changed, shape) != 0) {
        PLAIN = true;
        return 1;
    }
    at<uint8_t>(BASE + STEREO) = 0;
    return 0;
}

struct Cave {
    ComPtr<IMMDevice> device;
    uint32_t kind = 0, songs = 0, lanes = 0;
    bool stick = false;
};

uint8_t other_cave(uintptr_t master, IMMDevice* first, uint8_t head, uint8_t changed, const void* shape) {
    std::string why;
    const uint32_t known = songs(first, why);
    const std::string refused = name_of(first);
#ifdef VICIOUS_DIAGNOSTICS
    const bool first_too = pretend() != "refused";
#else
    constexpr bool first_too = true;
#endif
    if (known != 0 && first_too && both(master, first, head, changed, shape, true) != 0) {
        hle::log(Level::Warn, TARGET, "sound: \"" + refused + "\" refused the game's sound; it plays there in plain stereo");
        return 1;
    }
    auto* all = reinterpret_cast<IMMDeviceEnumerator*>(uintptr_t(at<uintptr_t>(master - MASTER + CAVE_LIST)));
    ComPtr<IMMDeviceCollection> there;
    UINT count = 0;
    if (!all || FAILED(all->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &there)) || FAILED(there->GetCount(&count))) count = 0;
    LPWSTR first_id = nullptr;
    if (FAILED(first->GetId(&first_id))) first_id = nullptr;
    std::vector<Cave> caves;
    for (UINT i = 0; i < count; ++i) {
        Cave cave;
        LPWSTR id = nullptr;
        if (FAILED(there->Item(i, &cave.device)) || !cave.device || FAILED(cave.device->GetId(&id)) || !id) continue;
        const bool same = first_id && std::wcscmp(id, first_id) == 0;
        CoTaskMemFree(id);
        std::string nothing;
        if (same || (cave.songs = songs(cave.device.Get(), nothing)) == 0) continue;
        cave.kind = kind_of(cave.device.Get());
        cave.lanes = lanes_of(cave.device.Get());
        cave.stick = in_stick(cave.device.Get(), cave.lanes);
        caves.push_back(std::move(cave));
    }
    CoTaskMemFree(first_id);
    std::stable_sort(caves.begin(), caves.end(), [](const Cave& a, const Cave& b) {
        const uint32_t x = rank(a.kind, a.stick), y = rank(b.kind, b.stick);
        return x != y ? x < y : a.songs > b.songs;
    });
    if (why.empty()) why = "it did not open";
    for (const Cave& cave : caves) {
        const uint8_t on_head = worn_as(cave.kind, cave.lanes, cave.stick, head);
        if (both(master, cave.device.Get(), on_head, on_head != head ? 1 : changed, shape, false) == 0) continue;
        hle::log(Level::Warn, TARGET,
                 "sound: \"" + refused + "\" refused the game's sound: " + why + "; it plays on \"" + name_of(cave.device.Get()) + "\"");
        return 1;
    }
    static uint32_t said = 0;
    if (said++ < 4)
        hle::log(Level::Warn, TARGET,
                 std::format("sound: \"{}\" refused the game's sound: {}; {} other outputs asked, none opened", refused, why, caves.size()));
    return 0;
}

// (Two caves alight and one of them sits on a head: game then takes the one it sings into for worn too, and folds six
// drums into two for ears. Cave itself knows what it is; who does not know is what game says.)
uint8_t worn_there(IMMDevice* device, uint8_t head) {
    if (!device) return head;
#ifdef VICIOUS_DIAGNOSTICS
    if (pretend() == "worn") head = 1;
#endif
    const uint32_t kind = kind_of(device), lanes = lanes_of(device);
    // (VICIOUS_STEP_M4=0: lanes and paw sticks are not looked at, silent start stays silent.)
    const uint8_t now = STEP() ? worn_as(kind, lanes, in_stick(device, lanes), head) : worn_as(kind, 0, false, head);
    if ((now != 0) == (head != 0)) return head;
    // (Big beast may knock ten times in one breath. Same cave, same word: howled one time.)
    static std::string told;
    const std::string line = std::format("sound: \"{}\" (kind {}, {} channels): the game takes it for {}, and is told that it is {}", name_of(device), kind, lanes,
                                         head ? "headphones" : "loudspeakers", now ? "headphones" : "loudspeakers");
    if (told != line) hle::log(Level::Info, TARGET, told = line);
    return now;
}

// Nothing cracked open and big beast knocks no more till Holes howls that caves shed skin: hunter who howls it in its
// stead, each 2 s and behind half minute each 30, till one cracks. Gone then.
constexpr uintptr_t CAVES_SHED = 0x43A'D600;
constexpr uint8_t CAVES_SHED_OLD[6] = {0x8A, 0x81, 0xBB, 0xCE, 0x03, 0x00};
std::atomic<bool> SILENT{false}, HOWLER{false};

void howl_again(uintptr_t drums) {
    if (!STEP()) return;
    SILENT.store(true);
    if (HOWLER.exchange(true)) return;
    if (!place::same(BASE + CAVES_SHED, CAVES_SHED_OLD)) {
        // (HOWLER stays up: said one time, never tried.)
        return hle::log(Level::Warn, TARGET, "sound: a silent start is not tried again by itself: other code there");
    }
    std::thread([drums] {
        SetThreadDescription(GetCurrentThread(), L"vicious sound again");
        const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        for (uint32_t turn = 0; SILENT.load(); ++turn) {
            std::this_thread::sleep_for(std::chrono::seconds(turn < 15 ? 2 : 30));
            if (SILENT.load()) reinterpret_cast<void (*)(uintptr_t)>(BASE + CAVES_SHED)(drums);
        }
        if (SUCCEEDED(hr)) CoUninitialize();
        HOWLER.store(false);
    }).detach();
}

uint8_t opened(uintptr_t master, IMMDevice* device, uint8_t head, uint8_t changed, const void* shape) {
    constexpr uint64_t PATIENCE_MS = 2'000;
    // (One hunter at a time holds the drum lock here, or the game has not lit its other fires yet.)
    static uint64_t failing = 0, next = 0;
    if (PLAIN) {
        at<uint8_t>(BASE + STEREO) = 0;
        PLAIN = false;
    }
#ifdef VICIOUS_DIAGNOSTICS
    const bool first = pretend() != "refused";
#else
    constexpr bool first = true;
#endif
    head = worn_there(device, head);
    if (first && open(master, device, head, changed, shape) != 0) {
        failing = 0;
        SILENT.store(false);
        return 1;
    }
    const uint64_t now = GetTickCount64();
    if (failing == 0) failing = now;
    const bool starting = at<uint8_t>(BASE + STARTED_WITHOUT) == 1;
    if (!device || (!starting && now - failing < PATIENCE_MS) || now < next) return 0;
    const uint8_t there = other_cave(master, device, head, changed, shape);
    next = there != 0 ? 0 : GetTickCount64() + PATIENCE_MS;
    if (there != 0) failing = 0;
    if (there != 0) SILENT.store(false);
    else howl_again(master - MASTER);
    return there;
}

#ifdef VICIOUS_DIAGNOSTICS
uint8_t no_cave(uintptr_t) { return 0; }
#endif

}  // Namespace

void install(uintptr_t base) {
    BASE = base;
    // mov rdx,rbx; mov r8,rdi; call [rax+50h]
    constexpr uint8_t KNOCK[9] = {0x48, 0x89, 0xDA, 0x49, 0x89, 0xF8, 0xFF, 0x50, 0x50};
    std::vector<uint8_t> code = {
        0x48, 0x89, 0xDA, 0x49, 0x89, 0xF8,  // mov rdx, rbx; mov r8, rdi
        0x48, 0x83, 0xEC, 0x28,              // sub rsp, 28h
        0x48, 0xB8, 0, 0, 0, 0, 0, 0, 0, 0,  // mov rax, river
        0xFF, 0xD0,                          // call rax
        0x48, 0x83, 0xC4, 0x28, 0xC3,        // add rsp, 28h; ret
    };
    const uint64_t to = reinterpret_cast<uintptr_t>(&river);
    std::memcpy(code.data() + 12, &to, sizeof to);
    if (const std::string error = place::stub(base + 0x1E7'FB97, KNOCK, code); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: the rear pair of a 5.1 output stays as the title asks (" + error + ")");
    constexpr uint8_t CALL[5] = {0xE8, 0xF1, 0x5F, 0x22, 0xFC};
    if (const std::string error = place::call(base + 0x5C5'958A, CALL, &opened); !error.empty())
        hle::log(Level::Warn, TARGET, "sound: an output that refuses is not replaced by another (" + error + ")");
#ifdef VICIOUS_DIAGNOSTICS
    if (pretend() == "none") {
        constexpr uint8_t AT_START[5] = {0xE8, 0x07, 0x11, 0x00, 0x00}, LATER[5] = {0xE8, 0x6F, 0x62, 0x60, 0x02};
        const std::string a = place::call(base + 0x43A'D914, AT_START, &no_cave), b = place::call(base + 0x1DA'87AC, LATER, &no_cave);
        hle::log(Level::Warn, TARGET, "sound: the game is told that there is no output" + a + b);
    }
#endif
}

}  // Namespace vicious::app::soundout
