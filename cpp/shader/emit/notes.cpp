// The notes of a translation (notes.h).
#include "shader/emit/notes.h"

namespace vicious::shader::emit {

std::string_view form_name(Taken f) {
    switch (f) {
        case Taken::AsItIs: return "as it is";
        case Taken::OwnHalves: return "each half a wave of its own (exact)";
        case Taken::Folded: return "folded";
        case Taken::LanePairs: return "lane pairs";
        case Taken::WaveWide: return "wave-wide branches";
        case Taken::NoSkips: return "without skips";
        case Taken::ConsoleBranches: return "console branches";
        case Taken::SplitHalves: return "SPLIT, each half its own results";
        case Taken::SplitAnyMask: return "SPLIT, every mask per half";
        case Taken::Threaded: return "threaded edges";
        case Taken::Count: break;
    }
    return "?";
}

Notes& notes() {
    static thread_local Notes n;
    return n;
}

}  // namespace vicious::shader::emit
