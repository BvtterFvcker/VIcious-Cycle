// Two pebbles in one skin.
// (On old cave hunter carries small pebbles two and two in one skin. Here each pebble got a skin of its own, as big as
// for a rock, and hut by the river holds few hunters with so many skins. So skins stay tied as they came: mesh program
// hands them on whole, pixel program takes those of three corners, unties, weighs.)
#include <algorithm>

#include "shader/emit/emit.h"
#include "shader/emit/lower.h"

namespace vicious::shader::emit {

namespace {

constexpr const char* SKIN = "SKIN";

// Skins of one side, by row; none where some pebble of those rows lies outside of all of them.
std::vector<Skin> all_of(const native::StageIo& io, const std::vector<SigElement>& elements, bool eats) {
    std::vector<Pack> packs;
    if (eats) packs = input_packs(io, elements);
    else
        for (const auto& [row, of] : half_outputs(io, elements))
            if (of.first) packs.emplace_back(row, of.second);
    std::vector<Skin> out;
    std::vector<bool> inside(elements.size(), false);
    for (const auto& [row, of] : packed_layout(elements, packs)) {
        if (of.empty()) continue;
        Skin skin;
        skin.row = row;
        for (const auto& [dword, r, col, cols] : of) {
            size_t id = 0;
            while (id < elements.size() && !(elements[id].row == std::optional<uint32_t>{r} && elements[id].col == col)) ++id;
            if (id == elements.size() || elements[id].kind != 0 || elements[id].comp != 9 || !elements[id].half) return {};
            inside[id] = true;
            skin.dwords = std::max<uint8_t>(skin.dwords, uint8_t(dword + (cols + 1) / 2));
            skin.holds.push_back(signature_name(elements[id]));
            // (Same pebbles under other knots are another skin: whoever unties it by his own finds stones for berries.)
            skin.knots += std::to_string(dword) + signature_name(elements[id]) + std::to_string(cols) + " ";
        }
        out.push_back(std::move(skin));
    }
    for (size_t id = 0; id < elements.size(); ++id)
        for (const Skin& skin : out)
            if (!inside[id] && elements[id].row == std::optional<uint32_t>{skin.row}) return {};
    std::sort(out.begin(), out.end(), [](const Skin& a, const Skin& b) { return a.row < b.row; });
    return out;
}

}  // namespace

std::vector<Skin> skins(std::span<const uint8_t> container) {
    const auto c = dxbc::Container::parse(container);
    const auto native = translated_program(c);
    const bool eats = std::holds_alternative<native::PsIo>(native.io);
    if (!eats && !std::holds_alternative<native::MeshIo>(native.io)) return {};
    return all_of(native.io, sig_part(c, eats ? dxbc::ISG1 : dxbc::OSG1), eats);
}

std::string tied(const std::vector<Skin>& skins) {
    std::string out;
    for (const Skin& skin : skins) out += (out.empty() ? std::string{SKINS, ','} : std::string()) + std::to_string(skin.row) + ",";
    return out;
}

void carry_skins(const native::StageIo& io, std::vector<SigElement>& elements, bool eats, const std::string& without) {
    const std::string rows = without.substr(without.find(SKINS) + 1);
    for (const Skin& skin : all_of(io, elements, eats)) {
        if (rows.find("," + std::to_string(skin.row) + ",") == std::string::npos) continue;
        for (SigElement& e : elements)
            if (std::find(skin.holds.begin(), skin.holds.end(), signature_name(e)) != skin.holds.end()) e.gone = true;
        SigElement e;
        e.name = SKIN;
        e.index = skin.row;
        e.comp = 5;
        e.interp = 1;
        e.row = skin.row;
        e.cols = skin.dwords;
        elements.push_back(std::move(e));
    }
}

std::optional<size_t> skin_at(const std::vector<SigElement>& elements, uint8_t row) {
    for (size_t id = elements.size(); id-- > 0;)
        if (elements[id].name == SKIN && elements[id].index == row) return id;
    return std::nullopt;
}

}  // namespace vicious::shader::emit
