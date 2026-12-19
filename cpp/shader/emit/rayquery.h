// The synthetic instructions of the ray-query sites (sites.h) as inline DXIL
// ray queries (AllocateRayQuery, TraceRayInline, Proceed, CommittedStatus),
// and the counting of the sites with a candidate body (diagnostics builds).
#pragma once

#include <array>

#include "shader/emit/module.h"

namespace vicious::shader::emit::rayquery {

// The query of a site with a candidate body, from its trace at E to its
// committed hit at X' (sites::Kind::Trace).
struct OpenQuery {
    V rq;
    // Whether the lane traced (in E's guard, with a valid ray).
    V traced;
    // The ray as traced, as dwords: origin, direction, t min, t max.
    std::array<V, 8> ray{};
};

}  // namespace vicious::shader::emit::rayquery
