// The DSP's convolution (reverb.cpp), for the test as well.
#pragma once

#include <cstddef>
#include <memory>
#include <vector>

namespace vicious::hle::audio {

// CPU convolution of mono 1024-frame blocks with a partitioned
// frequency-domain impulse response.
class Convolver {
public:
    // Frames in one block.
    static constexpr size_t kBlock = 1024;
    // From the title's impulse response (`len` floats); none if it holds no
    // whole partition of response. `level` times the convolution comes out
    // (0: as VICIOUS_REVERB_LEVEL has it).
    static std::unique_ptr<Convolver> make(const float* ir, size_t len, float level = 0.0f);
    // One block of `kBlock` samples in, `kBlock` out.
    void process(const float* input, const float gains[2], float* output);

private:
    // Which half of its transform a partition's response sits in. A block's
    // input fills the first half (the second is zeros), so a block's
    // convolution is two blocks long: one half is this block's output, the
    // other belongs to the next one's and is added there.
    enum class Half {
        Late,    // the response delayed by a block: the second half is this block's
        Early,   // the first half is this block's
        Neither  // not clear: the second half alone
    };
    Convolver() = default;
    Half half_of_response() const;
    // The response's partitions, kBlock bins each.
    std::vector<float> ir_re_, ir_im_;
    // The last `partitions_` input spectra (bins 0..1024), the newest at pos_.
    std::vector<float> ring_re_, ring_im_;
    // Which of both are all zeros.
    std::vector<uint8_t> ir_silent_, ring_silent_;
    size_t pos_ = 0;
    size_t partitions_ = 0;
    std::vector<float> work_re_, work_im_, acc_re_, acc_im_, out_;
    // What the last block's convolution left for this one.
    Half half_ = Half::Neither;
    std::vector<float> spill_;
    float level_ = 1.0f;
};

}  // namespace vicious::hle::audio
