#pragma once
// Runs one compute shader headlessly and returns what it wrote, so shader code can be compared with CPU code.
//
//   ComputeFixture gpu;
//   const auto out = gpu.run<f32>("tests/noise.comp", std::span<const vec4>(points), points.size(), groups);
//
// The shader's push constants must be { input address (uint64), output address (uint64), item count (uint) }.
#include "core/file.h"
#include "gpu/device.h"
#include "render/render_graph.h"

#include <doctest.h>

#include <cstring>
#include <memory>
#include <span>
#include <vector>

namespace exo::test {

class ComputeFixture {
public:
    ComputeFixture() {
        gpu::DeviceDesc desc;
        desc.validation = true;
        desc.shaderDirectory = executableDirectory() + "/shaders";
        auto created = gpu::Device::create(desc);
        REQUIRE_MESSAGE(created.ok(), created.error());
        device = std::move(*created);
    }
    ~ComputeFixture() { CHECK(device->validationErrors() == 0); }

    template <typename Out, typename In>
    std::vector<Out> run(const std::string& shader, std::span<const In> input, size_t outputs, u32 groups) {
        using namespace render;
        auto pipeline = device->createComputePipeline(shader);
        REQUIRE_MESSAGE(pipeline.ok(), pipeline.error());
        const u64 bytes = outputs * sizeof(Out);
        const auto in = device->createBuffer({input.size_bytes(), gpu::MemoryKind::Gpu, "test input"});
        const auto result = device->createBuffer({bytes, gpu::MemoryKind::Readback, "test readback"});
        gpu::CommandList* cmd = device->beginFrame();
        REQUIRE(cmd);
        device->upload<In>(in, 0, input);

        struct Push {
            u64 input, output;
            u32 count;
        };
        RenderGraph graph(device.get());
        graph.begin();
        const auto out = graph.createBuffer({bytes, gpu::MemoryKind::Gpu, "test output"});
        const auto readback = graph.importBuffer("test readback", result);
        graph.addPass(
            "test", PassKind::Compute, [&](PassBuilder& p) { p.use(out, Access::StorageWrite); },
            [&](PassContext& c) {
                c.cmd.bind(*pipeline);
                c.cmd.push(Push{device->get(in).address, c.address(out), static_cast<u32>(input.size())});
                c.cmd.dispatch(groups);
            });
        graph.addPass(
            "read back", PassKind::Transfer,
            [&](PassBuilder& p) {
                p.use(out, Access::TransferRead);
                p.use(readback, Access::TransferWrite);
            },
            [&](PassContext& c) { c.cmd.copy(c.buffer(out), c.buffer(readback), 0, 0, bytes); });
        graph.execute(*cmd);
        device->endFrame();
        device->waitIdle();

        std::vector<Out> values(outputs);
        std::memcpy(values.data(), device->get(result).mapped, bytes);
        device->destroy(in);
        device->destroy(result);
        return values;
    }

    std::unique_ptr<gpu::Device> device;
};

} // namespace exo::test
