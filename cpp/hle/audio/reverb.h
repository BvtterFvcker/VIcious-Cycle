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
    // whole partition of response.
    static std::unique_ptr<Convolver> make(const float* ir, size_t len);
    // One block of `kBlock` samples in, `kBlock` out.
    void process(const float* input, const float gains[2], float* output);

private:
    Convolver() = default;
    // The response's partitions, kBlock bins each.
    std::vector<float> ir_re_, ir_im_;
    // The last `partitions_` input spectra (bins 0..1024), the newest at pos_.
    std::vector<float> ring_re_, ring_im_;
    size_t pos_ = 0;
    size_t partitions_ = 0;
    std::vector<float> work_re_, work_im_, acc_re_, acc_im_, out_;
};

}  // namespace vicious::hle::audio
