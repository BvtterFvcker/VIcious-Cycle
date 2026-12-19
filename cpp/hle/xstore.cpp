// XStore as an offline console answers it: the game's own licence is local
// and active (a full, owned game); the user owns no add-ons but those named
// in VICIOUS_OWNED (durables the user bought on their console account,
// whose licences are then valid); what needs the store service (catalog,
// consumables, purchase and update pages, collection ids, update checks)
// fails with the documented store network error.
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"
#include "hle/runtime.h"
#include "hle/xasync.h"
#include "hle/xgameruntime.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "xstore";

constexpr Guid kProvider{0x0dd112ac, 0x7c24, 0x448c, {0xb9, 0x2b, 0x39, 0x60, 0xfb, 0x5b, 0xd3, 0x0c}};
// As the title (2026) asks for it; every slot it calls takes the public
// API's arguments in the 2020 order.
constexpr Guid kIid2026{0xb09d803c, 0x2414, 0x4a05, {0x82, 0xc6, 0x66, 0xdf, 0xdc, 0x9e, 0x9a, 0x44}};
// The same table extended by durables licensing (0x238, 0x240).
constexpr Guid kDurablesIid{0x2d42fea5, 0xe71d, 0x4b76, {0x97, 0xcd, 0xc5, 0x0a, 0xfb, 0xb3, 0xae, 0x5d}};

// The documented "failed to communicate with the store network".
constexpr HRESULT kNetworkError = int32_t(0x89245301u);
// The documented "could not resolve an identifier for the package".
constexpr HRESULT kNoPackage = int32_t(0x89245208u);

using Handle = const void*;

// Contexts and product queries hold nothing (queries are always empty), so
// their handles are fixed addresses. A licence handle says whether it is
// valid by which address it is.
const uint8_t kContext = 1;
const uint8_t kQuery = 2;
const uint8_t kValid = 3;
const uint8_t kInvalid = 4;

// Identifies our calls on a block: one per result shape.
const uint8_t kFailed = 5;
const uint8_t kQueryCall = 6;
const uint8_t kLicenseCall = 7;
const uint8_t kGameLicense = 8;

HRESULT offline(void* block, std::string_view what) {
    if (enabled(Level::Debug, kTarget)) log(Level::Debug, kTarget, "store call: offline what=" + as_quoted(what));
    return xasync::finished(block, &kFailed, kNetworkError);
}
// The result functions of calls that failed: their status.
HRESULT WINAPI status(const Object*, xasync::AsyncBlock* block) { return xasync::get_status(block, false); }

HRESULT WINAPI create_context(const Object*, const void*, Handle* out) { return put<Handle>(out, &kContext); }
void WINAPI close(const Object*, Handle) {}

HRESULT WINAPI associated_products_async(const Object*, Handle, uint32_t, uint32_t, void* block) {
    return offline(block, "associated products");
}

// The user owns no add-ons: an empty query.
HRESULT WINAPI entitled_products_async(const Object*, Handle, uint32_t, uint32_t, void* block) {
    const Handle query = &kQuery;
    return xasync::finished(block, &kQueryCall, kOk, &query, sizeof query);
}
HRESULT WINAPI query_result(const Object*, void* block, Handle* out) { return xasync::result(block, &kQueryCall, out); }
// Empty, so the callback never runs.
HRESULT WINAPI enumerate_products(const Object*, Handle, void*, const void*) { return kOk; }
bool WINAPI has_more_pages(const Object*, Handle) { return false; }
// There is no next page to ask for.
HRESULT WINAPI next_page_async(const Object*, Handle, void* block) {
    return xasync::finished(block, &kQueryCall, xasync::kIllegalMethodCall);
}

HRESULT license_for(bool owned, void* block) {
    const Handle license = owned ? &kValid : &kInvalid;
    return xasync::finished(block, &kLicenseCall, kOk, &license, sizeof license);
}
// Only the game's own package is installed, so only its licence is valid.
HRESULT WINAPI license_for_package_async(const Object*, Handle, const char* package, void* block) {
    const auto p = text(package);
    return license_for(p && *p == xpackage_identifier(), block);
}

// The store ids of add-ons that count as owned (VICIOUS_OWNED: ids separated
// by commas, as the store names them). Not set: none. Only
// durables named here get a valid licence; nothing is granted by pattern or
// to every id asked.
const std::vector<std::string>& owned_ids() {
    static const std::vector<std::string> ids = [] {
        const std::string raw = env_trimmed("VICIOUS_OWNED").value_or("");
        std::vector<std::string> out;
        size_t from = 0;
        for (;;) {
            const size_t comma = raw.find(',', from);
            std::string id = raw.substr(from, comma == std::string::npos ? std::string::npos : comma - from);
            size_t a = 0, b = id.size();
            while (a < b && (id[a] == ' ' || id[a] == '\t' || id[a] == '\r' || id[a] == '\n')) ++a;
            while (b > a && (id[b - 1] == ' ' || id[b - 1] == '\t' || id[b - 1] == '\r' || id[b - 1] == '\n')) --b;
            id = id.substr(a, b - a);
            for (auto& c : id)
                if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
            if (!id.empty()) out.push_back(std::move(id));
            if (comma == std::string::npos) break;
            from = comma + 1;
        }
        std::string listed = "[";
        for (size_t i = 0; i < out.size(); ++i) listed += (i ? ", " : "") + as_quoted(out[i]);
        listed += "]";
        log(Level::Info, kTarget, "store: add-ons the user owns (VICIOUS_OWNED) owned=" + listed);
        return out;
    }();
    return ids;
}

// A durable's licence is valid if the user owns it (owned_ids). Every id
// asked is said once, with the answer, so the ids a title asks for can be
// read from the log.
HRESULT WINAPI license_for_durables_async(const Object*, Handle, const char* store_id, void* block) {
    const std::string id = text(store_id).value_or("");
    bool owned = false;
    for (const auto& o : owned_ids())
        if (equal_ignoring_ascii_case(o, id)) owned = true;
    static std::mutex lock;
    static std::vector<std::string> said;
    {
        std::lock_guard guard(lock);
        bool seen = false;
        for (const auto& s : said)
            if (equal_ignoring_ascii_case(s, id)) seen = true;
        if (!seen) {
            said.push_back(id);
            log(Level::Info, kTarget,
                "store: durable licence asked store_id=" + id + " owned=" + (owned ? "true" : "false"));
        }
    }
    return license_for(owned, block);
}
HRESULT WINAPI license_result(const Object*, void* block, Handle* out) {
    return xasync::result(block, &kLicenseCall, out);
}
bool WINAPI is_license_valid(const Object*, Handle license) { return license == &kValid; }

// XStoreGameLicense, as the public API lays it out.
struct GameLicense {
    char sku_store_id[18];
    bool is_active;
    bool is_trial_owned_by_this_user;
    bool is_disc_license;
    bool is_trial;
    uint32_t trial_seconds_remaining;
    char trial_unique_id[64];
    int64_t expiration;
};
static_assert(sizeof(GameLicense) == 104);

// A full, active licence for the game's SKU (<store id>/0010, the store's
// first SKU), not a trial, without expiry.
GameLicense game_license(std::string_view store_id) {
    GameLicense l;
    std::memset(&l, 0, sizeof l);  // padding too: the bytes go to the title
    const std::string id = std::string(store_id) + "/0010";
    std::memcpy(l.sku_store_id, id.data(), std::min(id.size(), sizeof l.sku_store_id - 1));
    l.is_active = true;
    return l;
}

HRESULT WINAPI game_license_async(const Object*, Handle, void* block) {
    const GameLicense license = game_license(title().store_id);
    return xasync::finished(block, &kGameLicense, kOk, &license, sizeof license);
}
HRESULT WINAPI game_license_result(const Object*, void* block, GameLicense* out) {
    return xasync::result(block, &kGameLicense, out);
}

HRESULT WINAPI consumable_balance_async(const Object*, Handle, const char*, void* block) {
    return offline(block, "consumable balance");
}
HRESULT WINAPI report_fulfillment_async(const Object*, Handle, const char*, uint32_t, const void*, void* block) {
    return offline(block, "consumable fulfillment");
}
// Collections and purchase ids alike.
HRESULT WINAPI user_id_async(const Object*, Handle, const char*, const char*, void* block) {
    return offline(block, "user store id");
}
HRESULT WINAPI size_status(const Object*, xasync::AsyncBlock* block, size_t*) { return xasync::get_status(block, false); }
HRESULT WINAPI string_status(const Object*, xasync::AsyncBlock* block, size_t, char*) {
    return xasync::get_status(block, false);
}
HRESULT WINAPI count_status(const Object*, xasync::AsyncBlock* block, uint32_t*) {
    return xasync::get_status(block, false);
}
HRESULT WINAPI array_status(const Object*, xasync::AsyncBlock* block, uint32_t, void*) {
    return xasync::get_status(block, false);
}

HRESULT WINAPI purchase_ui_async(const Object*, Handle, const char*, const char*, const char*, void* block) {
    return offline(block, "purchase page");
}
HRESULT WINAPI product_page_ui_async(const Object*, Handle, const char*, void* block) {
    return offline(block, "product page");
}
HRESULT WINAPI redeem_ui_async(const Object*, Handle, const char*, const char* const*, size_t, bool, void* block) {
    return offline(block, "redeem page");
}
HRESULT WINAPI updates_async(const Object*, Handle, void* block) { return offline(block, "update check"); }
// Installing updates or packages by id alike.
HRESULT WINAPI install_async(const Object*, Handle, const char* const*, size_t, void* block) {
    return offline(block, "package download");
}

// The game's own store id maps to its installation; nothing else is
// installed.
HRESULT WINAPI package_identifier(const Object*, const char* store_id, size_t size, char* buffer) {
    const Title t = title();
    const auto id = text(store_id);
    if (id && !t.store_id.empty() && *id == t.store_id)
        return put_string(xpackage_identifier(), size, buffer, nullptr);
    return kNoPackage;
}

// Licences never change offline, so these callbacks never run.
HRESULT WINAPI register_callback(const Object*, Handle, const void*, void*, const void*, uint64_t* out) {
    return put(out, token());
}
bool WINAPI unregister_callback(const Object*, Handle, uint64_t, bool) { return true; }

template <class F>
const void* m(F* f) {
    return reinterpret_cast<const void*>(f);
}

const void* const kMethods[] = {
    m(&missing_at<0>),
    m(&add_ref),
    m(&add_ref),
    m(&create_context),              // 0x18
    m(&close),                       // 0x20
    m(&associated_products_async),   // 0x28
    m(&query_result),                // 0x30
    m(&missing_at<7>),               // 0x38 products by id
    m(&missing_at<8>),               // 0x40
    m(&entitled_products_async),     // 0x48
    m(&query_result),                // 0x50
    m(&missing_at<11>),              // 0x58 product for the game
    m(&missing_at<12>),              // 0x60
    m(&missing_at<13>),              // 0x68 product for a package
    m(&missing_at<14>),              // 0x70
    m(&enumerate_products),          // 0x78
    m(&has_more_pages),              // 0x80
    m(&next_page_async),             // 0x88
    m(&query_result),                // 0x90
    m(&close),                       // 0x98 a product query
    m(&license_for_package_async),   // 0xa0
    m(&license_result),              // 0xa8
    m(&is_license_valid),            // 0xb0
    m(&close),                       // 0xb8 a licence
    m(&missing_at<24>),              // 0xc0 can acquire for store id
    m(&missing_at<25>),              // 0xc8
    m(&missing_at<26>),              // 0xd0 can acquire for package
    m(&missing_at<27>),              // 0xd8
    m(&game_license_async),          // 0xe0
    m(&game_license_result),         // 0xe8
    m(&missing_at<30>),              // 0xf0 add-on licences
    m(&missing_at<31>),              // 0xf8
    m(&missing_at<32>),              // 0x100
    m(&consumable_balance_async),    // 0x108
    m(&status),                      // 0x110
    m(&report_fulfillment_async),    // 0x118
    m(&missing_at<36>),              // 0x120
    m(&user_id_async),               // 0x128 collections id
    m(&size_status),                 // 0x130
    m(&string_status),               // 0x138
    m(&user_id_async),               // 0x140 purchase id
    m(&size_status),                 // 0x148
    m(&string_status),               // 0x150
    m(&missing_at<43>),              // 0x158 licence token
    m(&missing_at<44>),              // 0x160
    m(&missing_at<45>),              // 0x168
    m(&missing_at<46>),              // 0x170
    m(&missing_at<47>),              // 0x178
    m(&missing_at<48>),              // 0x180
    m(&purchase_ui_async),           // 0x188
    m(&missing_at<50>),              // 0x190
    m(&missing_at<51>),              // 0x198 rate and review
    m(&missing_at<52>),              // 0x1a0
    m(&redeem_ui_async),             // 0x1a8
    m(&missing_at<54>),              // 0x1b0
    m(&updates_async),               // 0x1b8
    m(&count_status),                // 0x1c0
    m(&array_status),                // 0x1c8
    m(&missing_at<58>),              // 0x1d0 download updates
    m(&missing_at<59>),              // 0x1d8
    m(&install_async),               // 0x1e0 updates
    m(&status),                      // 0x1e8
    m(&install_async),               // 0x1f0 packages by store id
    m(&count_status),                // 0x1f8
    m(&array_status),                // 0x200
    m(&package_identifier),          // 0x208
    m(&register_callback),           // 0x210 game licence changed
    m(&unregister_callback),         // 0x218
    m(&register_callback),           // 0x220 package licence lost
    m(&unregister_callback),         // 0x228
    m(&missing_at<70>),              // 0x230
    m(&license_for_durables_async),  // 0x238
    m(&license_result),              // 0x240
    m(&missing_at<73>),              // 0x248 associated products page
    m(&missing_at<74>),              // 0x250
    m(&product_page_ui_async),       // 0x258
};
static_assert(sizeof kMethods / sizeof *kMethods == 76);
const Object kObject{kMethods, "store"};

}  // namespace

std::vector<vicious_hle_interface> xstore_interfaces() {
    return {{kProvider, kIid2026, &kObject}, {kProvider, kDurablesIid, &kObject}};
}

namespace store_test {
// The game licence's bytes for a store id, for the differential test.
std::vector<uint8_t> game_license_bytes(std::string_view store_id) {
    const GameLicense l = game_license(store_id);
    const auto* p = reinterpret_cast<const uint8_t*>(&l);
    return {p, p + sizeof l};
}
}  // namespace store_test

}  // namespace vicious::hle
