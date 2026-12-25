// The device table's slots the other modules answer: the queues, the
// command lists and their allocators, the pipelines, the resources and
// heaps, the queries, and the descriptor heaps (descriptor_exports.cpp). The
// device (cpp\gpu\device.cpp) asks for them first and sets its own slots
// over the table after.
#include <cstddef>
#include <cstdint>

#include "bridge/gpu.h"
#include "bridge/gpudescriptor.h"
#include "bridge/gpulist.h"
#include "bridge/gpupipeline.h"
#include "bridge/gpuqueue.h"
#include "bridge/gpuresource.h"
#include "bridge/gputitlelist.h"
#include "core/calltimes.h"

namespace {

struct Slot {
    size_t at;
    const void* method;
};

namespace ct = vicious::core::calltimes;

template <typename F>
const void* method(F* f) {
    return reinterpret_cast<const void*>(f);
}

}  // namespace

extern "C" void vicious_gpu_device_methods(const void** table, size_t n) {
    const Slot slots[] = {
        {8, method(&vicious_gpu_queue_create)},                         // 0x40
        {9, method(&vicious_gpu_list_create_allocator)},                // 0x48
        {10, method(ct::timed<&vicious_gpu_pipeline_create_graphics, ct::Group::Pipelines>)},            // 0x50
        {11, method(ct::timed<&vicious_gpu_pipeline_create_compute, ct::Group::Pipelines>)},             // 0x58
        {12, method(&vicious_gpu_list_create_list)},                    // 0x60
        {25, method(&vicious_gpu_resource_allocation_info)},            // 0xc8
        {26, method(&vicious_gpu_resource_custom_heap_properties)},     // 0xd0
        {27, method(ct::method<&vicious_gpu_resource_create_committed, ct::Group::Resources>())},           // 0xd8
        {28, method(ct::method<&vicious_gpu_resource_create_heap, ct::Group::Resources>())},                // 0xe0
        {29, method(ct::method<&vicious_gpu_resource_create_placed, ct::Group::Resources>())},              // 0xe8
        {38, method(&vicious_gpu_resource_copyable_footprints)},        // 0x130
        {39, method(&vicious_gpu_query_create)},                        // 0x138
        {48, method(&vicious_gpu_queue_create_x)},                      // 0x180
        {62, method(ct::timed<&vicious_gpu_pipeline_create_compute_x, ct::Group::Pipelines>)},           // 0x1f0
        {69, method(&vicious_gpu_object_ignore)},                       // 0x228 debug error filter
        {73, method(&vicious_gpu_list_create_list_x)},                  // 0x248
        // 0x250 `RegisterPagePoolX` and 0x258 its unregistering: the title's
        // streaming pager calls them, and it does not run (cpp\gpu\memory\
        // pager.cpp); a call is said by the slot's report.
        // CreateCommittedResourceX: its description is PC's plus DCC
        // options, which we have no use for (the AMD upscaler's, on
        // Series S).
        {76, method(ct::method<&vicious_gpu_resource_create_committed, ct::Group::Resources>())},           // 0x260
        {86, method(ct::timed<&vicious_gpu_pipeline_create_stream, ct::Group::Pipelines>)},              // 0x2b0
        {108, method(&vicious_gpu_resource_allocation_info2)},          // 0x360
        {127, method(ct::method<&vicious_gpu_resource_create_committed3, ct::Group::Resources>())},         // 0x3f8
        {133, method(ct::method<&vicious_gpu_resource_create_at_address, ct::Group::Resources>())},         // 0x428
    };
    for (const Slot& s : slots)
        if (s.at < n) table[s.at] = s.method;
    // The descriptor methods are the view heaps' own.
    vicious_gpu_descriptor_device_methods(table, n);
}
