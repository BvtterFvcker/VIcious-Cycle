// The console's audio decoder (xapu.dll): Opus packets in, float PCM out,
// through libopus (third_party\opus).
//
// A title connects once for one kind of processing, gets a block of memory
// for its packets and output, and then queues per-stream commands (activate,
// process, reset, deactivate) and dequeues one result per command. We decode
// each command when it is queued, so its result is ready at once; the order
// of results is the order of commands.
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "hle/audio/audio.h"
#include "hle/common.h"
#include "opus.h"

namespace vicious::hle::audio {
namespace {

constexpr std::string_view kTarget = "apu";

constexpr int32_t S_OK_ = 0;
constexpr int32_t kInvalidArg = int32_t(0x80070057u);
constexpr int32_t kNotImpl = int32_t(0x80004001u);
constexpr int32_t kOutOfMemory = int32_t(0x8007000Eu);
constexpr int32_t kQueueFull = int32_t(0x8AC81000u);
// No result yet, which titles poll for.
constexpr int32_t kPendingResults = int32_t(0x8AC81001u);
constexpr int32_t kInvalidCommand = int32_t(0x8AC81002u);
constexpr int32_t kInvalidStream = int32_t(0x8AC81003u);
constexpr int32_t kAlreadyActive = int32_t(0x8AC81005u);
constexpr int32_t kBadPacket = int32_t(0x8AC81008u);

// Processing kinds; only plain decoding is implemented.
constexpr uint32_t kDecodeOpus = 1;

constexpr uint32_t kActivate = 1;
constexpr uint32_t kDeactivate = 2;
constexpr uint32_t kProcess = 3;
constexpr uint32_t kNotify = 4;
constexpr uint32_t kReset = 5;

// Command option: signal the connection's event when the result is ready.
constexpr uint32_t kSignal = 1;
// Connect options.
constexpr uint32_t kDeinterleavedOutput = 4;
constexpr uint32_t kResultEvent = 8;

// The longest Opus packet duration at 48 kHz (120 ms).
constexpr size_t kMaxFrames = 5760;

struct ConnectInput {
    uint32_t process;
    uint32_t streams;
    uint32_t commands_per_stream;
    uint32_t memory;
    uint32_t frames_per_output;
    uint32_t options;
};

struct ConnectOutput {
    void* memory;
    HANDLE result_event;
};

#pragma pack(push, 1)
// What every command starts with, and what its result echoes.
struct CommandId {
    uint32_t kind;
    uint32_t stream;
    uint32_t sequence;
    uint32_t options;
    uint64_t context;
};

struct Activate {
    CommandId id;
    uint32_t channels;
    uint32_t init_length;
    const void* init;
    float start_pitch;
    uint32_t processing_length;
    void* processing;
};

struct Process {
    CommandId id;
    float pitch_ramp;
    float target_pitch;
    uint32_t first_frame;
    uint32_t frame_count;
    uint32_t input_length;
    const uint8_t* input;
    uint32_t output_length;
    uint8_t* output;
};

struct ApuResult {
    CommandId id;
    uint32_t state;
    uint64_t state_data;
    uint64_t usec;
    int32_t error;
    uint32_t frames;
    uint32_t output_length;
    uint8_t* output;
    float pitch;
    uint32_t input_length;
    const uint8_t* input;
};
#pragma pack(pop)
static_assert(sizeof(CommandId) == 24 && sizeof(ApuResult) == 80);

// One stream's libopus decoder, in memory of its own.
struct OpusStream {
    std::unique_ptr<uint8_t[]> memory;
    int channels = 0;
    OpusDecoder* get() { return reinterpret_cast<OpusDecoder*>(memory.get()); }
};

std::unique_ptr<OpusStream> new_stream(int channels) {
    const int size = opus_decoder_get_size(channels);
    if (size <= 0) return nullptr;
    auto s = std::make_unique<OpusStream>();
    s->memory = std::make_unique<uint8_t[]>(size_t(size));
    s->channels = channels;
    if (opus_decoder_init(s->get(), 48'000, channels) != OPUS_OK) return nullptr;
    return s;
}

// Results not yet dequeued, in one buffer made at connect time.
class Results {
public:
    explicit Results(size_t room) : buf_(std::max<size_t>(room, 1)) {}
    bool empty() const { return len_ == 0; }
    size_t size() const { return len_; }
    void push(const ApuResult& r) {
        if (len_ == buf_.size()) grow();
        buf_[(head_ + len_) % buf_.size()] = r;
        ++len_;
    }
    ApuResult pop() {
        const ApuResult r = buf_[head_];
        head_ = (head_ + 1) % buf_.size();
        --len_;
        return r;
    }

private:
    void grow() {
        std::vector<ApuResult> next(buf_.size() * 2);
        for (size_t i = 0; i < len_; ++i) next[i] = buf_[(head_ + i) % buf_.size()];
        buf_.swap(next);
        head_ = 0;
    }
    std::vector<ApuResult> buf_;
    size_t head_ = 0, len_ = 0;
};

// Commands run on the title's audio thread, which has a block to fill every
// few milliseconds: nothing on their way allocates or frees. The process
// heap's lock is every thread's, and a long session fragments it until an
// allocation per packet makes the audio thread miss its blocks (crackle
// after 20-30 minutes). So decoding goes through one scratch buffer, and a
// deactivated stream's decoder is kept for the next activation of its
// channels.
struct State {
    std::vector<std::unique_ptr<OpusStream>> streams;
    // Deactivated decoders, for the next activations.
    std::vector<std::unique_ptr<OpusStream>> spare;
    // Decoded frames of the packet at hand (kMaxFrames stereo).
    std::vector<float> scratch;
    // Results not yet dequeued, per stream.
    std::vector<uint32_t> queued;
    Results results;
    uint32_t commands = 0;
    uint32_t dequeued = 0;
    explicit State(size_t room) : results(room) {}
};

struct Connection {
    uint8_t* memory;
    HANDLE event;
    uint32_t options;
    uint32_t per_stream;
    std::mutex lock;
    State state;
    Connection(uint8_t* m, HANDLE e, uint32_t o, uint32_t p, size_t room)
        : memory(m), event(e), options(o), per_stream(p), state(room) {}
};

// TEMPORARY (phone audio): the first few of each kind of Opus command that
// gives the title no sound, which the title is otherwise told only by a
// result's error or length.
void odd(const char* what, size_t stream, const std::string& detail) {
    static std::mutex lock;
    static std::vector<std::pair<const char*, uint32_t>> said;
    uint32_t count;
    {
        std::lock_guard g(lock);
        auto it = std::find_if(said.begin(), said.end(), [&](const auto& p) { return std::strcmp(p.first, what) == 0; });
        if (it == said.end()) {
            said.emplace_back(what, 0);
            it = std::prev(said.end());
        }
        count = ++it->second;
    }
    if (count <= 20 || (count & (count - 1)) == 0)
        log(Level::Debug, kTarget,
            std::string(what) + ": " + detail + " stream=" + std::to_string(stream) + " count=" + std::to_string(count));
}

int32_t WINAPI XApuConnect(const ConnectInput* input, ConnectOutput* output, Connection** handle) {
    if (!input || !output || !handle) return kInvalidArg;
    if (input->streams < 1 || input->streams > 500 || input->commands_per_stream < 1 ||
        input->commands_per_stream > 16 || input->memory == 0)
        return kInvalidArg;
    if (input->process != kDecodeOpus) {
        // shortcut: rate conversion (decode-convert, PCM convert) is not
        // implemented; add a resampler if a title connects for it.
        log(Level::Warn, kTarget,
            "audio decoder: processing kind not implemented process=" + std::to_string(input->process));
        return kNotImpl;
    }
    if (input->frames_per_output != 0) return kInvalidArg;
    auto* memory = static_cast<uint8_t*>(_aligned_malloc(input->memory, 16));
    if (!memory) return kOutOfMemory;
    std::memset(memory, 0, input->memory);
    // A plain auto-reset event, no name.
    const HANDLE event = (input->options & kResultEvent) != 0 ? CreateEventW(nullptr, FALSE, FALSE, nullptr) : nullptr;
    const size_t streams = input->streams;
    log(Level::Debug, kTarget,
        "audio decoder: connected streams=" + std::to_string(streams) + " memory=" + std::to_string(input->memory) +
            " options=" + std::to_string(input->options));
    // Room for every command the streams may have queued.
    auto* connection =
        new Connection(memory, event, input->options, input->commands_per_stream, streams * input->commands_per_stream);
    State& s = connection->state;
    s.streams.resize(streams);
    s.spare.reserve(streams);
    s.scratch.assign(kMaxFrames * 2, 0.0f);
    s.queued.assign(streams, 0);
    output->memory = memory;
    output->result_event = event;
    *handle = connection;
    return S_OK_;
}

int32_t WINAPI XApuDisconnect(Connection* handle) {
    if (!handle) return kInvalidArg;
    if (handle->event) CloseHandle(handle->event);
    _aligned_free(handle->memory);
    delete handle;
    return S_OK_;
}

// Decodes one packet into the command's output buffer, keeping the frames
// from first_frame on, at most frame_count of them.
void process(OpusStream& decoder, std::vector<float>& scratch, uint32_t options, const Process& command,
             ApuResult& result) {
    const size_t channels = size_t(decoder.channels);
    const uint8_t* input = command.input;
    const uint32_t input_length = command.input_length;
    uint8_t* output = command.output;
    const uint32_t output_length = command.output_length;
    result.input = input;
    result.input_length = input_length;
    result.output = output;
    if (!input || !output || input_length == 0) {
        result.error = kInvalidArg;
        return;
    }
    float* pcm = scratch.data();
    const int n = opus_decode_float(decoder.get(), input, opus_int32(input_length), pcm, int(kMaxFrames), 0);
    if (n < 0) {
        odd("Opus stream: packet did not decode", command.id.stream,
            "bytes=" + std::to_string(input_length) + " " + opus_strerror(n));
        result.error = kBadPacket;
        return;
    }
    const size_t decoded = size_t(n);
    const size_t first = std::min<size_t>(command.first_frame, decoded);
    const size_t frames =
        std::min({decoded - first, size_t(command.frame_count), size_t(output_length) / (4 * channels)});
    const float* kept = pcm + first * channels;
    auto* out = reinterpret_cast<float*>(output);
    if ((options & kDeinterleavedOutput) != 0 && channels == 2) {
        for (size_t i = 0; i < frames; ++i) {
            out[i] = kept[2 * i];
            out[frames + i] = kept[2 * i + 1];
        }
    } else {
        std::memcpy(out, kept, frames * channels * sizeof(float));
    }
    result.frames = uint32_t(frames);
    result.output_length = uint32_t(frames * channels * 4);
    if (frames == 0)
        odd("Opus stream: packet gave no frames", command.id.stream,
            "decoded=" + std::to_string(decoded) + " first_frame=" + std::to_string(command.first_frame) +
                " frame_count=" + std::to_string(command.frame_count) +
                " output_bytes=" + std::to_string(output_length));
}

int32_t WINAPI XApuEnqueueCommand(Connection* handle, const CommandId* command, uint32_t* total) {
    if (!handle || !command) return kInvalidArg;
    CommandId id;
    std::memcpy(&id, command, sizeof id);
    Connection& connection = *handle;
    std::lock_guard guard(connection.lock);
    State& state = connection.state;
    const size_t stream = id.stream;
    if (stream >= state.streams.size()) return kInvalidStream;
    if (state.queued[stream] >= connection.per_stream) return kQueueFull;
    ApuResult result{};
    result.id = id;
    result.error = S_OK_;
    result.pitch = 1.0f;
    auto& decoder = state.streams[stream];
    switch (id.kind) {
    case kActivate: {
        Activate a;
        std::memcpy(&a, command, sizeof a);
        const uint32_t channels = a.channels;
        if (enabled(Level::Trace, kTarget))
            log(Level::Trace, kTarget,
                "Opus stream: activated stream=" + std::to_string(stream) + " channels=" + std::to_string(channels));
        auto kept = std::find_if(state.spare.rbegin(), state.spare.rend(),
                                 [&](const auto& d) { return uint32_t(d->channels) == channels; });
        if (decoder) {
            result.error = kAlreadyActive;
        } else if (kept != state.spare.rend()) {
            // Taken as swap_remove takes it: the last one moves into its place.
            auto at = std::next(kept).base();
            decoder = std::move(*at);
            *at = std::move(state.spare.back());
            state.spare.pop_back();
            opus_decoder_ctl(decoder->get(), OPUS_RESET_STATE);
            result.error = S_OK_;
        } else if (channels >= 1 && channels <= 2) {
            decoder = new_stream(int(channels));
            result.error = decoder ? S_OK_ : kInvalidArg;
        } else {
            odd("Opus stream: activation refused", stream, "channels=" + std::to_string(channels));
            result.error = kInvalidArg;
        }
        break;
    }
    case kDeactivate:
        if (decoder) state.spare.push_back(std::move(decoder));
        break;
    case kReset:
        if (decoder) opus_decoder_ctl(decoder->get(), OPUS_RESET_STATE);
        break;
    case kNotify:
        break;
    case kProcess: {
        Process p;
        std::memcpy(&p, command, sizeof p);
        if (decoder) {
            process(*decoder, state.scratch, connection.options, p, result);
        } else {
            odd("Opus stream: packet for a stream not active", stream, "");
            result.error = kInvalidStream;
        }
        break;
    }
    default:
        return kInvalidCommand;
    }
    state.queued[stream] += 1;
    state.commands += 1;
    state.results.push(result);
    if (total) *total = state.commands;
    if ((id.options & kSignal) != 0 && connection.event) SetEvent(connection.event);
    return S_OK_;
}

int32_t WINAPI XApuDequeueResult(Connection* handle, ApuResult* out) {
    if (!handle || !out) return kInvalidArg;
    std::lock_guard guard(handle->lock);
    State& state = handle->state;
    if (state.results.empty()) return kPendingResults;
    const ApuResult result = state.results.pop();
    state.queued[result.id.stream] -= 1;
    state.dequeued += 1;
    std::memcpy(out, &result, sizeof result);
    return S_OK_;
}

uint32_t WINAPI XApuGetResultCount(Connection* handle, uint32_t* total) {
    if (!handle) return 0;
    std::lock_guard guard(handle->lock);
    if (total) *total = handle->state.dequeued;
    return uint32_t(handle->state.results.size());
}

}  // namespace

const Module& opus_module() {
    static const Module m{"apu",
                          {"xapu.dll"},
                          {exported("XApuConnect", XApuConnect), exported("XApuDisconnect", XApuDisconnect),
                           exported("XApuEnqueueCommand", XApuEnqueueCommand),
                           exported("XApuDequeueResult", XApuDequeueResult),
                           exported("XApuGetResultCount", XApuGetResultCount)}};
    return m;
}

}  // namespace vicious::hle::audio
