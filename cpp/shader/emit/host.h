// Host D3D12 checks for emitted shaders: pipeline creation (the offline
// translate tool's check that the device takes each translation).
#pragma once

#include <d3d12.h>
#include <wrl/client.h>

#include <string>
#include <utility>
#include <vector>

#include "shader/emit/emit.h"

namespace vicious::shader::emit::host {

using Microsoft::WRL::ComPtr;

// Every call gives its result, or the reason it failed in `error`.
struct Pipeline {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso;
};

class Host {
public:
    ComPtr<ID3D12Device> device;

    // The default adapter, or WARP with VICIOUS_WARP=1. False with `error`.
    static bool make(Host& out, std::string& error);

    // The root signature translated shaders expect: user data per stage at
    // b0, immediate samplers per stage at s<n>, heaps directly indexed.
    bool root_signature(const HostShader& vs, const HostShader& ps, ComPtr<ID3D12RootSignature>& out,
                        std::string& error) const;
    // The root signature for these stages: user data of stage k is root
    // parameter k, root views follow.
    bool root_signature_for(const std::vector<std::pair<const HostShader*, D3D12_SHADER_VISIBILITY>>& stages,
                            ComPtr<ID3D12RootSignature>& out, std::string& error) const;
    // A compute pipeline; user data is root parameter 0.
    bool compute_pipeline(const HostShader& cs, Pipeline& out, std::string& error) const;
    bool compute_pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& cs,
                               ComPtr<ID3D12PipelineState>& out, std::string& error) const;
    // A graphics pipeline from a vertex and a pixel shader, with float or
    // integer 32-bit targets as the pixel shader writes them.
    bool pipeline(const HostShader& vs, const HostShader& ps, Pipeline& out, std::string& error) const;
    // A graphics pipeline with the given root signature; vertex inputs packed
    // in register order.
    bool pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& vs, const std::vector<uint8_t>& ps,
                       ComPtr<ID3D12PipelineState>& out, std::string& error) const;
    // A mesh pipeline from a mesh and a pixel shader (user data of the mesh
    // stage is root parameter 0, the pixel stage's 1).
    bool mesh_pipeline(const HostShader& ms, const HostShader& ps, Pipeline& out, std::string& error) const;
    // A mesh pipeline with the given root signature: the pipeline-state
    // stream form, with the targets pipeline_with would use.
    bool mesh_pipeline_with(ID3D12RootSignature* root, const std::vector<uint8_t>& ms,
                            const std::vector<uint8_t>& ps, ComPtr<ID3D12PipelineState>& out,
                            std::string& error) const;

private:
    // The error with the debug layer's messages since the last call, if the
    // layer is on (VICIOUS_D3D12_DEBUG).
    std::string explained(HRESULT hr) const;
};

// A vertex shader that feeds `ps`'s inputs (zeros) and a position.
bool stub_vs(const HostShader& ps, HostShader& out, std::string& error);
// A pixel shader that reads nothing and writes target 0.
HostShader stub_ps();

}  // namespace vicious::shader::emit::host
