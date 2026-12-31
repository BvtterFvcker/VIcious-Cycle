// (One basket walks many trails. Where trails meet, somebody asks which hand it came from. This one puts that asking at every
// meeting where it is wanted, nowhere else. `ends`: who fills basket anew where his trail ends; `starts`: who has it already
// where his trail begins.)
#pragma once

#include <unordered_map>
#include <utility>
#include <vector>

#include "shader/emit/module.h"
#include "shader/ir/ir.h"

namespace vicious::shader::emit {

struct Carry {
    Module& m;
    const std::vector<std::vector<size_t>>& preds;
    Ty ty;
    std::unordered_map<size_t, V> ends, starts;
    V at_end(size_t b) {
        if (const auto it = ends.find(b); it != ends.end()) return it->second;
        return at_start(b);
    }
    V at_start(size_t b) {
        // (A straight trail is walked in a line, not call in call: long programs.)
        std::vector<size_t> line;
        std::optional<V> got;
        for (size_t x = b; !got;) {
            if (const auto it = starts.find(x); it != starts.end()) { got = it->second; break; }
            if (preds[x].empty()) throw ir::Panic{"copied join: a value from nowhere"};
            line.push_back(x);
            if (preds[x].size() > 1) break;
            x = preds[x][0];
            if (const auto it = ends.find(x); it != ends.end()) got = it->second;
        }
        if (!got) {
            const size_t x = line.back();
            const uint32_t i = uint32_t(m.insts_.size());
            m.insts_.push_back({ty, Op{Op::Phi}});
            m.blocks_[x].phis.push_back(i);
            got = V::inst(i);
            starts[x] = *got;
            std::vector<std::pair<V, size_t>> in;
            for (size_t p : preds[x]) in.emplace_back(at_end(p), p);
            m.insts_[i].op.incoming = std::move(in);
        }
        for (size_t x : line) starts[x] = *got;
        return *got;
    }
};

}  // namespace vicious::shader::emit
