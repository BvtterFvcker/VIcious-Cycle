// A console without a network cable: the title reaches loopback only.
//
// Every way out of Winsock and WinHTTP a title can import or look up by
// name is vetted here; the rest of both DLLs is the host's own.
//
// * Connects (also by name, by list, ConnectEx from WSAIoctl) and datagram
//   sends to anything but 127.0.0.0/8 and ::1 fail with WSAENETUNREACH.
// * Forward lookups other than localhost and IP literals fail with
//   WSAHOST_NOT_FOUND; reverse lookups of other addresses come back
//   numeric, or fail if a name is required, as with no network.
// * WinHttpConnect to a host that is not loopback fails with
//   ERROR_WINHTTP_CANNOT_CONNECT, so no request (or WebSocket) handle can
//   exist for one. Proxies are off and proxy auto-detection (WPAD, PAC
//   downloads) fails with ERROR_WINHTTP_AUTODETECTION_FAILED.
// * A bind to all interfaces is narrowed to loopback, so nothing on the
//   network can connect in.
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "hle/common.h"
#include "hle/registry.h"

namespace vicious::hle {
namespace {

constexpr std::string_view kTarget = "net";

using Socket = uintptr_t;
using Handle = void*;

constexpr int32_t kSocketError = -1;
constexpr Socket kInvalidSocket = ~Socket(0);
constexpr int32_t kWsaEInval = 10022;
constexpr int32_t kWsaEAddrNotAvail = 10049;
constexpr int32_t kWsaENetUnreach = 10051;
constexpr int32_t kWsaServiceNotFound = 10108;
constexpr int32_t kWsaHostNotFound = 11001;
constexpr uint32_t kWinHttpCannotConnect = 12029;
constexpr uint32_t kWinHttpAutodetectionFailed = 12180;
constexpr uint16_t kAfInet = 2;
constexpr uint16_t kAfInet6 = 23;
constexpr int32_t kNiNumericHost = 0x02;
constexpr int32_t kNiNameReqd = 0x04;
constexpr uint32_t kGetExtensionFunctionPointer = 0xC8000006u;
constexpr uint32_t kGetMultipleExtensionFunctionPointer = 0xC8000024u;
constexpr uint32_t kWinHttpAccessNoProxy = 1;
constexpr uint32_t kWinHttpOptionProxy = 38;

constexpr GUID kConnectExId{0x25a207b9, 0xddf3, 0x4660, {0x8e, 0xe9, 0x76, 0xe5, 0x8c, 0x74, 0x06, 0x3e}};
constexpr GUID kSendMsgId{0xa441e712, 0x754f, 0x43ca, {0x84, 0xa7, 0x0d, 0xee, 0x44, 0xcf, 0x60, 0x6d}};

// The host's own function, looked up once per name.
#define HOST(dll, name, type)                                                \
    ([]() {                                                                  \
        static const auto f = reinterpret_cast<type>(host_function(dll, name)); \
        return f;                                                            \
    }())

// An IPv4 or IPv6 address.
struct Ip {
    bool v6 = false;
    std::array<uint8_t, 16> b{};  // IPv4 in the first four

    // IPv4-mapped IPv6 as IPv4.
    Ip canonical() const {
        static constexpr uint8_t kMapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        if (!v6 || std::memcmp(b.data(), kMapped, 12) != 0) return *this;
        Ip v4;
        std::memcpy(v4.b.data(), b.data() + 12, 4);
        return v4;
    }
    bool loopback() const {
        const Ip c = canonical();
        if (!c.v6) return c.b[0] == 127;
        for (int i = 0; i < 15; ++i)
            if (c.b[i]) return false;
        return c.b[15] == 1;
    }
    bool unspecified() const {
        for (int i = 0; i < (v6 ? 16 : 4); ++i)
            if (b[i]) return false;
        return true;
    }
    std::string text() const {
        char s[64];
        if (!v6) {
            std::snprintf(s, sizeof s, "%u.%u.%u.%u", b[0], b[1], b[2], b[3]);
            return s;
        }
        uint16_t g[8];
        for (int i = 0; i < 8; ++i) g[i] = uint16_t(b[2 * i] << 8 | b[2 * i + 1]);
        // IPv4-mapped: ::ffff:a.b.c.d.
        if (!g[0] && !g[1] && !g[2] && !g[3] && !g[4] && g[5] == 0xffff) {
            std::snprintf(s, sizeof s, "::ffff:%u.%u.%u.%u", b[12], b[13], b[14], b[15]);
            return s;
        }
        // The longest run of zero groups (the first of equals), if two or
        // more, becomes "::".
        int best = -1, best_len = 0;
        for (int i = 0; i < 8;) {
            if (g[i]) {
                ++i;
                continue;
            }
            int j = i;
            while (j < 8 && !g[j]) ++j;
            if (j - i > best_len) best = i, best_len = j - i;
            i = j;
        }
        if (best_len < 2) best = -1;
        std::string out;
        for (int i = 0; i < 8; ++i) {
            if (i == best) {
                out += "::";
                i += best_len - 1;
                continue;
            }
            if (!out.empty() && out.back() != ':') out += ':';
            std::snprintf(s, sizeof s, "%x", g[i]);
            out += s;
        }
        return out;
    }
};

std::optional<std::array<uint8_t, 4>> parse_v4(std::string_view s) {
    std::array<uint8_t, 4> out{};
    size_t part = 0, i = 0;
    while (part < 4) {
        size_t digits = 0;
        unsigned value = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9' && digits < 4) {
            value = value * 10 + unsigned(s[i] - '0');
            ++i, ++digits;
        }
        // One to three digits, no leading zero, at most 255.
        if (digits == 0 || digits > 3 || value > 255 || (digits > 1 && s[i - digits] == '0')) return std::nullopt;
        out[part++] = uint8_t(value);
        if (part < 4) {
            if (i >= s.size() || s[i] != '.') return std::nullopt;
            ++i;
        }
    }
    if (i != s.size()) return std::nullopt;
    return out;
}

std::optional<std::array<uint8_t, 16>> parse_v6(std::string_view s) {
    // Groups before and after "::" (at most one), the last may be IPv4.
    const auto groups = [](std::string_view part, std::vector<uint16_t>& out, bool last) -> bool {
        if (part.empty()) return true;
        size_t from = 0;
        for (;;) {
            const size_t colon = part.find(':', from);
            const std::string_view g = part.substr(from, colon == std::string_view::npos ? part.npos : colon - from);
            if (colon == std::string_view::npos && last && g.find('.') != std::string_view::npos) {
                const auto v4 = parse_v4(g);
                if (!v4) return false;
                out.push_back(uint16_t((*v4)[0] << 8 | (*v4)[1]));
                out.push_back(uint16_t((*v4)[2] << 8 | (*v4)[3]));
                return true;
            }
            if (g.empty() || g.size() > 4) return false;
            unsigned v = 0;
            for (char c : g) {
                int d;
                if (c >= '0' && c <= '9') d = c - '0';
                else if (c >= 'a' && c <= 'f') d = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') d = c - 'A' + 10;
                else return false;
                v = v * 16 + unsigned(d);
            }
            out.push_back(uint16_t(v));
            if (colon == std::string_view::npos) return true;
            from = colon + 1;
        }
    };
    std::vector<uint16_t> head, tail;
    const size_t gap = s.find("::");
    if (gap == std::string_view::npos) {
        if (!groups(s, head, true) || head.size() != 8) return std::nullopt;
    } else {
        if (s.find("::", gap + 1) != std::string_view::npos) return std::nullopt;
        if (!groups(s.substr(0, gap), head, false) || !groups(s.substr(gap + 2), tail, true)) return std::nullopt;
        if (head.size() + tail.size() > 7) return std::nullopt;
        head.resize(8 - tail.size(), 0);
        head.insert(head.end(), tail.begin(), tail.end());
    }
    std::array<uint8_t, 16> out{};
    for (int i = 0; i < 8; ++i) out[2 * i] = uint8_t(head[i] >> 8), out[2 * i + 1] = uint8_t(head[i]);
    return out;
}

// An IP literal as a whole name.
std::optional<Ip> parse_ip(std::string_view s) {
    if (const auto v4 = parse_v4(s)) {
        Ip ip;
        std::memcpy(ip.b.data(), v4->data(), 4);
        return ip;
    }
    if (const auto v6 = parse_v6(s)) {
        Ip ip;
        ip.v6 = true;
        ip.b = *v6;
        return ip;
    }
    return std::nullopt;
}

struct Address {
    Ip ip;
    uint16_t port = 0;
    std::string text() const {
        return ip.v6 ? "[" + ip.text() + "]:" + std::to_string(port) : ip.text() + ":" + std::to_string(port);
    }
};

// An IPv4 or IPv6 sockaddr of `len` bytes.
std::optional<Address> socket_addr(const uint8_t* addr, int32_t len) {
    if (!addr || len < 4) return std::nullopt;
    const uint16_t port = uint16_t(addr[2] << 8 | addr[3]);
    const uint16_t family = uint16_t(addr[0] | addr[1] << 8);
    Address a;
    a.port = port;
    if (family == kAfInet && len >= 16) {
        std::memcpy(a.ip.b.data(), addr + 4, 4);
        return a;
    }
    if (family == kAfInet6 && len >= 28) {
        a.ip.v6 = true;
        std::memcpy(a.ip.b.data(), addr + 8, 16);
        return a;
    }
    return std::nullopt;
}

// A raw address of family `kind` (gethostbyaddr style).
std::optional<Ip> raw_ip(const char* addr, int32_t len, int32_t kind) {
    if (!addr || len < 0) return std::nullopt;
    Ip ip;
    if (kind == kAfInet && len >= 4) {
        std::memcpy(ip.b.data(), addr, 4);
        return ip;
    }
    if (kind == kAfInet6 && len >= 16) {
        ip.v6 = true;
        std::memcpy(ip.b.data(), addr, 16);
        return ip;
    }
    return std::nullopt;
}

// localhost or a loopback literal (bracketed IPv6 too).
bool loopback_name(std::string_view name) {
    size_t a = 0, b = name.size();
    while (a < b && name[a] == '[') ++a;
    while (b > a && name[b - 1] == ']') --b;
    const std::string_view bare = name.substr(a, b - a);
    if (equal_ignoring_ascii_case(bare, "localhost")) return true;
    const auto ip = parse_ip(bare);
    return ip && ip->loopback();
}

template <class T>
std::string shown(const std::optional<T>& addr) {
    return addr ? addr->text() : "not an IP address";
}

// Logs `what` for `destination` the first time (no payload, ever).
void once(std::string_view what, const std::string& destination) {
    static std::mutex lock;
    static std::vector<std::pair<std::string, std::string>> seen;
    std::lock_guard guard(lock);
    for (const auto& [w, d] : seen)
        if (w == what && d == destination) return;
    log(Level::Debug, kTarget, "network: " + std::string(what) + " destination=" + destination);
    seen.emplace_back(std::string(what), destination);
}

void wsa_error(int32_t code) { HOST("ws2_32.dll", "WSASetLastError", void(WINAPI*)(int))(code); }

std::optional<std::string> narrow_opt(const char* s) {
    if (!s) return std::nullopt;
    return narrow(s);
}
std::optional<std::string> wide_opt(const wchar_t* s) {
    if (!s) return std::nullopt;
    return wide(s);
}

// True for a loopback sockaddr; otherwise logs it and sets WSAENETUNREACH.
// Other address families count as off the machine.
bool reachable(std::string_view what, const uint8_t* addr, int32_t len) {
    const auto a = socket_addr(addr, len);
    if (a && a->ip.loopback()) return true;
    once(what, shown(a));
    wsa_error(kWsaENetUnreach);
    return false;
}

// Connecting by name: only to loopback. A name would need a lookup
// (WSAHOST_NOT_FOUND), an address a route (WSAENETUNREACH).
bool reachable_name(const std::optional<std::string>& name) {
    // No name: the host rejects the call itself.
    if (!name || loopback_name(*name)) return true;
    const bool literal = parse_ip(*name).has_value();
    once("connect blocked", *name);
    wsa_error(literal ? kWsaENetUnreach : kWsaHostNotFound);
    return false;
}

// Names answered without asking the network: none, localhost, IP literals
// (connecting to one is vetted separately).
bool resolvable(const std::optional<std::string>& name) {
    if (!name || name->empty() || equal_ignoring_ascii_case(*name, "localhost") || parse_ip(*name)) return true;
    once("name lookup blocked", *name);
    wsa_error(kWsaHostNotFound);
    return false;
}

// Reverse lookups ask DNS unless the address is loopback.
bool reverse_resolvable(const std::optional<Ip>& ip) {
    if (ip && ip->loopback()) return true;
    once("reverse lookup blocked", shown(ip));
    return false;
}

// getnameinfo flags that keep a host name lookup on the machine: the
// numeric form, as without a network, or nothing if a name is required.
std::optional<int32_t> name_info_flags(const uint8_t* sa, int32_t len, bool host_wanted, int32_t flags) {
    if (!host_wanted || flags & kNiNumericHost) return flags;
    const auto a = socket_addr(sa, len);
    if (reverse_resolvable(a ? std::optional<Ip>(a->ip) : std::nullopt)) return flags;
    if (flags & kNiNameReqd) {
        wsa_error(kWsaHostNotFound);
        return std::nullopt;
    }
    return flags | kNiNumericHost;
}

// Connects.

int32_t WINAPI connect(Socket s, const uint8_t* name, int32_t len) {
    if (!reachable("connect blocked", name, len)) return kSocketError;
    return HOST("ws2_32.dll", "connect", int32_t(WINAPI*)(Socket, const uint8_t*, int32_t))(s, name, len);
}

int32_t WINAPI wsa_connect(Socket s, const uint8_t* name, int32_t len, const void* caller_data, void* callee_data,
                           const void* sqos, const void* gqos) {
    if (!reachable("connect blocked", name, len)) return kSocketError;
    using F = int32_t(WINAPI*)(Socket, const uint8_t*, int32_t, const void*, void*, const void*, const void*);
    return HOST("ws2_32.dll", "WSAConnect", F)(s, name, len, caller_data, callee_data, sqos, gqos);
}

int32_t WINAPI wsa_connect_by_name_a(Socket s, const char* node, const char* service, uint32_t* local_len,
                                     void* local, uint32_t* remote_len, void* remote, const void* timeout,
                                     void* reserved) {
    if (!reachable_name(narrow_opt(node))) return 0;
    using F = int32_t(WINAPI*)(Socket, const char*, const char*, uint32_t*, void*, uint32_t*, void*, const void*,
                               void*);
    return HOST("ws2_32.dll", "WSAConnectByNameA", F)(s, node, service, local_len, local, remote_len, remote, timeout,
                                                      reserved);
}

int32_t WINAPI wsa_connect_by_name_w(Socket s, const wchar_t* node, const wchar_t* service, uint32_t* local_len,
                                     void* local, uint32_t* remote_len, void* remote, const void* timeout,
                                     void* reserved) {
    if (!reachable_name(wide_opt(node))) return 0;
    using F = int32_t(WINAPI*)(Socket, const wchar_t*, const wchar_t*, uint32_t*, void*, uint32_t*, void*,
                               const void*, void*);
    return HOST("ws2_32.dll", "WSAConnectByNameW", F)(s, node, service, local_len, local, remote_len, remote, timeout,
                                                      reserved);
}

// SOCKET_ADDRESS; a SOCKET_ADDRESS_LIST is an int32 count, then these
// (pointer aligned).
struct SocketAddress {
    const uint8_t* addr;
    int32_t len;
};

// Every candidate must be loopback.
int32_t WINAPI wsa_connect_by_list(Socket s, const uint8_t* list, uint32_t* local_len, void* local,
                                   uint32_t* remote_len, void* remote, const void* timeout, void* reserved) {
    if (list) {
        int32_t count = 0;
        std::memcpy(&count, list, sizeof count);
        const auto* entries = reinterpret_cast<const SocketAddress*>(list + 8);
        for (int32_t i = 0; i < count; ++i)
            if (!reachable("connect blocked", entries[i].addr, entries[i].len)) return 0;
    }
    using F = int32_t(WINAPI*)(Socket, const uint8_t*, uint32_t*, void*, uint32_t*, void*, const void*, void*);
    return HOST("ws2_32.dll", "WSAConnectByList", F)(s, list, local_len, local, remote_len, remote, timeout, reserved);
}

Socket WINAPI wsa_join_leaf(Socket s, const uint8_t* name, int32_t len, const void* caller_data, void* callee_data,
                            const void* sqos, const void* gqos, uint32_t flags) {
    if (!reachable("connect blocked", name, len)) return kInvalidSocket;
    using F = Socket(WINAPI*)(Socket, const uint8_t*, int32_t, const void*, void*, const void*, const void*, uint32_t);
    return HOST("ws2_32.dll", "WSAJoinLeaf", F)(s, name, len, caller_data, callee_data, sqos, gqos, flags);
}

using Ioctl = int32_t(WINAPI*)(Socket, uint32_t, const void*, uint32_t, void*, uint32_t, uint32_t*, void*,
                               const void*);

// ConnectEx as WSAIoctl hands it out: vetted, then the socket's own.
int32_t WINAPI connect_ex(Socket s, const uint8_t* name, int32_t len, const void* send, uint32_t send_len,
                          uint32_t* sent, void* overlapped) {
    if (!reachable("connect blocked", name, len)) return 0;
    uintptr_t real = 0;
    uint32_t size = 0;
    const GUID id = kConnectExId;
    const int32_t found = HOST("ws2_32.dll", "WSAIoctl", Ioctl)(s, kGetExtensionFunctionPointer, &id, 16, &real, 8,
                                                                &size, nullptr, nullptr);
    if (found != 0 || real == 0) return 0;
    using F = int32_t(WINAPI*)(Socket, const uint8_t*, int32_t, const void*, uint32_t, uint32_t*, void*);
    return reinterpret_cast<F>(real)(s, name, len, send, send_len, sent, overlapped);
}

int32_t WINAPI wsa_send_msg(Socket s, const void* message, uint32_t flags, uint32_t* sent, void* overlapped,
                            const void* completion);

// The ConnectEx and WSASendMsg pointers it hands out are ours; the
// multi-pointer query (Registered I/O, whose RIOSendEx takes any address)
// is refused as by an old system. Other controls pass through.
int32_t WINAPI wsa_ioctl(Socket s, uint32_t code, const void* input, uint32_t input_len, void* output,
                         uint32_t output_len, uint32_t* returned, void* overlapped, const void* completion) {
    if (code == kGetMultipleExtensionFunctionPointer) {
        wsa_error(kWsaEInval);
        return kSocketError;
    }
    const int32_t result = HOST("ws2_32.dll", "WSAIoctl", Ioctl)(s, code, input, input_len, output, output_len,
                                                                 returned, overlapped, completion);
    if (result == 0 && code == kGetExtensionFunctionPointer && input_len >= 16) {
        // The host just read a GUID from `input` and wrote a pointer to
        // `output`.
        GUID id;
        std::memcpy(&id, input, sizeof id);
        uintptr_t ours;
        if (std::memcmp(&id, &kConnectExId, sizeof id) == 0)
            ours = reinterpret_cast<uintptr_t>(&connect_ex);
        else if (std::memcmp(&id, &kSendMsgId, sizeof id) == 0)
            ours = reinterpret_cast<uintptr_t>(&wsa_send_msg);
        else
            return result;
        std::memcpy(output, &ours, sizeof ours);
    }
    return result;
}

// Datagram sends.

// A connection-oriented socket, whose sends go to the peer connect vetted.
bool stream(Socket s) {
    constexpr int32_t kSolSocket = 0xffff, kSoType = 0x1008, kSockStream = 1;
    int32_t kind = 0, len = 4;
    using F = int32_t(WINAPI*)(Socket, int32_t, int32_t, int32_t*, int32_t*);
    return HOST("ws2_32.dll", "getsockopt", F)(s, kSolSocket, kSoType, &kind, &len) == 0 && kind == kSockStream;
}

// Without an address it sends to the connected peer, which connect vetted;
// so does a stream socket whatever `to` says (Winsock ignores it there).
int32_t WINAPI send_to(Socket s, const uint8_t* buf, int32_t len, int32_t flags, const uint8_t* to, int32_t to_len) {
    if (to && !stream(s) && !reachable("datagram blocked", to, to_len)) return kSocketError;
    using F = int32_t(WINAPI*)(Socket, const uint8_t*, int32_t, int32_t, const uint8_t*, int32_t);
    return HOST("ws2_32.dll", "sendto", F)(s, buf, len, flags, to, to_len);
}

int32_t WINAPI wsa_send_to(Socket s, const void* buffers, uint32_t count, uint32_t* sent, uint32_t flags,
                           const uint8_t* to, int32_t to_len, void* overlapped, const void* completion) {
    if (to && !stream(s) && !reachable("datagram blocked", to, to_len)) return kSocketError;
    using F = int32_t(WINAPI*)(Socket, const void*, uint32_t, uint32_t*, uint32_t, const uint8_t*, int32_t, void*,
                               const void*);
    return HOST("ws2_32.dll", "WSASendTo", F)(s, buffers, count, sent, flags, to, to_len, overlapped, completion);
}

// The start of a WSAMSG: the destination.
struct MessageName {
    const uint8_t* name;
    int32_t len;
};

int32_t WINAPI wsa_send_msg(Socket s, const void* message, uint32_t flags, uint32_t* sent, void* overlapped,
                            const void* completion) {
    if (const auto* m = static_cast<const MessageName*>(message); m && m->name &&
                                                                  !reachable("datagram blocked", m->name, m->len))
        return kSocketError;
    using F = int32_t(WINAPI*)(Socket, const void*, uint32_t, uint32_t*, void*, const void*);
    return HOST("ws2_32.dll", "WSASendMsg", F)(s, message, flags, sent, overlapped, completion);
}

// All interfaces become loopback, the only one an unplugged console has;
// any other address is not ours (WSAEADDRNOTAVAIL).
// shortcut: [::] becomes [::1], so a dual-stack listener no longer hears
// 127.0.0.1; bind both families if a title relies on that.
int32_t WINAPI bind(Socket s, const uint8_t* name, int32_t len) {
    const auto host_bind = HOST("ws2_32.dll", "bind", int32_t(WINAPI*)(Socket, const uint8_t*, int32_t));
    const auto a = socket_addr(name, len);
    if (a && a->ip.loopback()) return host_bind(s, name, len);
    if (a && a->ip.unspecified()) {
        once("bind narrowed to loopback", a->text());
        std::vector<uint8_t> local(name, name + len);
        if (a->ip.v6)
            local[23] = 1;
        else
            local[4] = 127, local[5] = 0, local[6] = 0, local[7] = 1;
        return host_bind(s, local.data(), len);
    }
    once("bind blocked", shown(a));
    wsa_error(kWsaEAddrNotAvail);
    return kSocketError;
}

// Forward lookups.

int32_t WINAPI get_addr_info(const char* node, const char* service, const void* hints, void** result) {
    if (!resolvable(narrow_opt(node))) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const char*, const char*, const void*, void**);
    return HOST("ws2_32.dll", "getaddrinfo", F)(node, service, hints, result);
}

int32_t WINAPI get_addr_info_w(const wchar_t* node, const wchar_t* service, const void* hints, void** result) {
    if (!resolvable(wide_opt(node))) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const wchar_t*, const wchar_t*, const void*, void**);
    return HOST("ws2_32.dll", "GetAddrInfoW", F)(node, service, hints, result);
}

int32_t WINAPI get_addr_info_ex_a(const char* name, const char* service, uint32_t ns, const void* provider,
                                  const void* hints, void** result, const void* timeout, void* overlapped,
                                  const void* completion, Handle* handle) {
    if (!resolvable(narrow_opt(name))) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const char*, const char*, uint32_t, const void*, const void*, void**, const void*,
                               void*, const void*, Handle*);
    return HOST("ws2_32.dll", "GetAddrInfoExA", F)(name, service, ns, provider, hints, result, timeout, overlapped,
                                                   completion, handle);
}

int32_t WINAPI get_addr_info_ex_w(const wchar_t* name, const wchar_t* service, uint32_t ns, const void* provider,
                                  const void* hints, void** result, const void* timeout, void* overlapped,
                                  const void* completion, Handle* handle) {
    if (!resolvable(wide_opt(name))) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const wchar_t*, const wchar_t*, uint32_t, const void*, const void*, void**,
                               const void*, void*, const void*, Handle*);
    return HOST("ws2_32.dll", "GetAddrInfoExW", F)(name, service, ns, provider, hints, result, timeout, overlapped,
                                                   completion, handle);
}

void* WINAPI get_host_by_name(const char* name) {
    if (!resolvable(narrow_opt(name))) return nullptr;
    return HOST("ws2_32.dll", "gethostbyname", void*(WINAPI*)(const char*))(name);
}

Handle WINAPI wsa_async_get_host_by_name(Handle window, uint32_t message, const char* name, char* buf,
                                         int32_t buf_len) {
    if (!resolvable(narrow_opt(name))) return nullptr;
    using F = Handle(WINAPI*)(Handle, uint32_t, const char*, char*, int32_t);
    return HOST("ws2_32.dll", "WSAAsyncGetHostByName", F)(window, message, name, buf, buf_len);
}

// Name-space queries (DNS, also network lists and Bluetooth) are refused as
// a console without a network answers them.
// shortcut: local name spaces are refused too; pass those through if a
// title needs one.
int32_t WINAPI wsa_lookup_service_begin(const void*, uint32_t, Handle*) {
    once("name-space query blocked", "any");
    wsa_error(kWsaServiceNotFound);
    return kSocketError;
}

// Reverse lookups.

void* WINAPI get_host_by_addr(const char* addr, int32_t len, int32_t kind) {
    if (!reverse_resolvable(raw_ip(addr, len, kind))) {
        wsa_error(kWsaHostNotFound);
        return nullptr;
    }
    return HOST("ws2_32.dll", "gethostbyaddr", void*(WINAPI*)(const char*, int32_t, int32_t))(addr, len, kind);
}

Handle WINAPI wsa_async_get_host_by_addr(Handle window, uint32_t message, const char* addr, int32_t len,
                                         int32_t kind, char* buf, int32_t buf_len) {
    if (!reverse_resolvable(raw_ip(addr, len, kind))) {
        wsa_error(kWsaHostNotFound);
        return nullptr;
    }
    using F = Handle(WINAPI*)(Handle, uint32_t, const char*, int32_t, int32_t, char*, int32_t);
    return HOST("ws2_32.dll", "WSAAsyncGetHostByAddr", F)(window, message, addr, len, kind, buf, buf_len);
}

int32_t WINAPI get_name_info(const uint8_t* sa, int32_t sa_len, char* host, uint32_t host_len, char* serv,
                             uint32_t serv_len, int32_t flags) {
    const auto f = name_info_flags(sa, sa_len, host != nullptr, flags);
    if (!f) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const uint8_t*, int32_t, char*, uint32_t, char*, uint32_t, int32_t);
    return HOST("ws2_32.dll", "getnameinfo", F)(sa, sa_len, host, host_len, serv, serv_len, *f);
}

int32_t WINAPI get_name_info_w(const uint8_t* sa, int32_t sa_len, wchar_t* host, uint32_t host_len, wchar_t* serv,
                               uint32_t serv_len, int32_t flags) {
    const auto f = name_info_flags(sa, sa_len, host != nullptr, flags);
    if (!f) return kWsaHostNotFound;
    using F = int32_t(WINAPI*)(const uint8_t*, int32_t, wchar_t*, uint32_t, wchar_t*, uint32_t, int32_t);
    return HOST("ws2_32.dll", "GetNameInfoW", F)(sa, sa_len, host, host_len, serv, serv_len, *f);
}

// WinHTTP.

// The one door to a server: requests, uploads and WebSockets all hang off
// the handle this returns.
Handle WINAPI win_http_connect(Handle session, const wchar_t* server, uint16_t port, uint32_t reserved) {
    if (server) {
        const std::string name = wide(server);
        if (!loopback_name(name)) {
            once("HTTP connection blocked", name + ":" + std::to_string(port));
            SetLastError(kWinHttpCannotConnect);
            return nullptr;
        }
    }
    using F = Handle(WINAPI*)(Handle, const wchar_t*, uint16_t, uint32_t);
    return HOST("winhttp.dll", "WinHttpConnect", F)(session, server, port, reserved);
}

// Sessions never use a proxy: only loopback is reachable, and a proxy
// (named, or found by auto-detection) would carry it off the machine.
Handle WINAPI win_http_open(const wchar_t* agent, uint32_t access, const wchar_t*, const wchar_t*, uint32_t flags) {
    if (access != kWinHttpAccessNoProxy) once("HTTP proxy ignored", "access type " + std::to_string(access));
    using F = Handle(WINAPI*)(const wchar_t*, uint32_t, const wchar_t*, const wchar_t*, uint32_t);
    return HOST("winhttp.dll", "WinHttpOpen", F)(agent, kWinHttpAccessNoProxy, nullptr, nullptr, flags);
}

// See win_http_open: a proxy set later is accepted and not used.
int32_t WINAPI win_http_set_option(Handle handle, uint32_t option, const void* buffer, uint32_t len) {
    if (option == kWinHttpOptionProxy) {
        once("HTTP proxy ignored", "WINHTTP_OPTION_PROXY");
        return 1;
    }
    using F = int32_t(WINAPI*)(Handle, uint32_t, const void*, uint32_t);
    return HOST("winhttp.dll", "WinHttpSetOption", F)(handle, option, buffer, len);
}

// Proxy auto-detection asks the network (DHCP, DNS, a PAC download).
uint32_t no_auto_proxy() {
    once("HTTP proxy auto-detection blocked", "WPAD/PAC");
    return kWinHttpAutodetectionFailed;
}

int32_t WINAPI win_http_detect_auto_proxy_config_url(uint32_t, wchar_t**) {
    SetLastError(no_auto_proxy());
    return 0;
}
int32_t WINAPI win_http_get_proxy_for_url(Handle, const wchar_t*, const void*, void*) {
    SetLastError(no_auto_proxy());
    return 0;
}
uint32_t WINAPI win_http_get_proxy_for_url_ex(Handle, const wchar_t*, const void*, uintptr_t) {
    return no_auto_proxy();
}
uint32_t WINAPI win_http_get_proxy_for_url_ex2(Handle, const wchar_t*, const void*, uint32_t, const uint8_t*,
                                               uintptr_t) {
    return no_auto_proxy();
}
uint32_t WINAPI win_http_get_proxy_settings_ex(Handle, int32_t, const void*, uintptr_t) { return no_auto_proxy(); }

#undef HOST

}  // namespace

const Module& net_module() {
    static const Module m{
        "net",
        {"ws2_32.dll", "winhttp.dll"},
        {
            exported("connect", connect),
            exported("WSAConnect", wsa_connect),
            exported("WSAConnectByNameA", wsa_connect_by_name_a),
            exported("WSAConnectByNameW", wsa_connect_by_name_w),
            exported("WSAConnectByList", wsa_connect_by_list),
            exported("WSAJoinLeaf", wsa_join_leaf),
            exported("WSAIoctl", wsa_ioctl),
            exported("sendto", send_to),
            exported("WSASendTo", wsa_send_to),
            exported("WSASendMsg", wsa_send_msg),
            exported("bind", bind),
            exported("getaddrinfo", get_addr_info),
            exported("GetAddrInfoW", get_addr_info_w),
            exported("GetAddrInfoExA", get_addr_info_ex_a),
            exported("GetAddrInfoExW", get_addr_info_ex_w),
            exported("gethostbyname", get_host_by_name),
            exported("WSAAsyncGetHostByName", wsa_async_get_host_by_name),
            exported("WSALookupServiceBeginA", wsa_lookup_service_begin),
            exported("WSALookupServiceBeginW", wsa_lookup_service_begin),
            exported("gethostbyaddr", get_host_by_addr),
            exported("WSAAsyncGetHostByAddr", wsa_async_get_host_by_addr),
            exported("getnameinfo", get_name_info),
            exported("GetNameInfoW", get_name_info_w),
            exported("WinHttpConnect", win_http_connect),
            exported("WinHttpOpen", win_http_open),
            exported("WinHttpSetOption", win_http_set_option),
            exported("WinHttpDetectAutoProxyConfigUrl", win_http_detect_auto_proxy_config_url),
            exported("WinHttpGetProxyForUrl", win_http_get_proxy_for_url),
            exported("WinHttpGetProxyForUrlEx", win_http_get_proxy_for_url_ex),
            exported("WinHttpGetProxyForUrlEx2", win_http_get_proxy_for_url_ex2),
            exported("WinHttpGetProxySettingsEx", win_http_get_proxy_settings_ex),
            // Winsock imports by ordinal; the Winsock 1.1 numbers are fixed.
            exported("#2", bind),
            exported("#4", connect),
            exported("#20", send_to),
            exported("#51", get_host_by_addr),
            exported("#52", get_host_by_name),
            exported("#102", wsa_async_get_host_by_addr),
            exported("#103", wsa_async_get_host_by_name),
        },
    };
    return m;
}

namespace net_test {
// For the differential test: a name's answers (loopback, an IP literal) and
// a sockaddr's (shown, loopback, unspecified).
bool is_loopback_name(std::string_view name) { return loopback_name(name); }
bool is_ip_literal(std::string_view name) { return parse_ip(name).has_value(); }
std::string address(const std::vector<uint8_t>& sa) {
    const auto a = socket_addr(sa.data(), int32_t(sa.size()));
    if (!a) return shown(a);
    return a->text() + (a->ip.loopback() ? " loopback" : "") + (a->ip.unspecified() ? " unspecified" : "");
}
}  // namespace net_test

}  // namespace vicious::hle
