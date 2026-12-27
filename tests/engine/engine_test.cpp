#include "app/application.h"
#include "core/file.h"
#include "render/camera.h"
#include "render/mesh_pool.h"
#include "render/render_graph.h"

#include <doctest.h>

#include <algorithm>
#include <cstring>
#include <glm/gtc/constants.hpp>

using namespace exo;
using namespace exo::render;

namespace {
const CompiledGraph::Barrier* find(const std::vector<CompiledGraph::Barrier>& list, bool texture, u32 id) {
    for (const auto& b : list)
        if (b.texture == texture && b.resource == id) return &b;
    return nullptr;
}
const PassExecute kNothing = [](PassContext&) {};
} // namespace

TEST_CASE("render graph: unused passes are culled, with everything only they needed") {
    RenderGraph g(nullptr);
    g.begin();
    const auto a = g.createTexture({.name = "a"}), b = g.createTexture({.name = "b"}), out = g.createTexture({.name = "out"});
    g.addPass("make a", PassKind::Compute, [&](PassBuilder& p) { p.use(a, Access::StorageWrite); }, kNothing);
    g.addPass("a to b", PassKind::Compute,
              [&](PassBuilder& p) { p.use(a, Access::SampledCompute); p.use(b, Access::StorageWrite); }, kNothing);
    g.addPass("make out", PassKind::Compute, [&](PassBuilder& p) { p.use(out, Access::StorageWrite); }, kNothing);
    g.addPass("present", PassKind::Transfer,
              [&](PassBuilder& p) { p.use(out, Access::TransferRead); p.sideEffect(); }, kNothing);
    auto c = g.compile();
    REQUIRE(c.ok());
    CHECK(c->culled == std::vector<std::string>{"make a", "a to b"});
    CHECK(c->steps.size() == 2);
}

TEST_CASE("render graph: write then read inserts a precise barrier") {
    RenderGraph g(nullptr);
    g.begin();
    const auto hdr = g.createTexture({.name = "hdr"});
    g.addPass("draw", PassKind::Graphics, [&](PassBuilder& p) { p.color(hdr, LoadOp::Clear); }, kNothing);
    g.addPass("read 1", PassKind::Compute, [&](PassBuilder& p) { p.use(hdr, Access::SampledCompute); p.sideEffect(); }, kNothing);
    g.addPass("read 2", PassKind::Compute, [&](PassBuilder& p) { p.use(hdr, Access::SampledCompute); p.sideEffect(); }, kNothing);
    g.addPass("draw again", PassKind::Graphics, [&](PassBuilder& p) { p.color(hdr, LoadOp::Load); p.sideEffect(); }, kNothing);
    auto c = g.compile();
    REQUIRE(c.ok());
    const auto* read = find(c->steps[1].barriers, true, hdr.id);
    REQUIRE(read);
    CHECK(read->srcStages == VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT);
    CHECK((read->srcAccess & VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT) != 0);
    CHECK(read->dstStages == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
    CHECK(read->oldLayout == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    CHECK(read->newLayout == VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    CHECK(c->steps[2].barriers.empty()); // the same read again needs nothing
    const auto* write = find(c->steps[3].barriers, true, hdr.id);
    REQUIRE(write);
    CHECK(write->srcStages == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT); // waits for the readers
}

TEST_CASE("render graph: a buffer read by two different stages is made visible to both") {
    RenderGraph g(nullptr);
    g.begin();
    const auto args = g.createBuffer({64, gpu::MemoryKind::Gpu, "args"});
    g.addPass("cull", PassKind::Compute, [&](PassBuilder& p) { p.use(args, Access::StorageWrite); }, kNothing);
    g.addPass("draw", PassKind::Compute, [&](PassBuilder& p) { p.use(args, Access::IndirectRead); p.sideEffect(); }, kNothing);
    g.addPass("copy", PassKind::Transfer, [&](PassBuilder& p) { p.use(args, Access::TransferRead); p.sideEffect(); }, kNothing);
    auto c = g.compile();
    REQUIRE(c.ok());
    for (int step : {1, 2}) {
        const auto* b = find(c->steps[static_cast<size_t>(step)].barriers, false, args.id);
        REQUIRE(b);
        CHECK(b->srcStages == VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT);
        CHECK(b->srcAccess == VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    }
}

TEST_CASE("render graph: mistakes are reported by name") {
    RenderGraph g(nullptr);
    g.begin();
    const auto t = g.createTexture({.name = "ghost"});
    g.addPass("reader", PassKind::Compute, [&](PassBuilder& p) { p.use(t, Access::SampledCompute); p.sideEffect(); }, kNothing);
    CHECK(g.compile().error() == "pass 'reader' reads 'ghost' before anything wrote it");
    g.begin();
    const auto u = g.createTexture({.name = "twice"});
    g.addPass("both", PassKind::Compute,
              [&](PassBuilder& p) { p.use(u, Access::StorageWrite); p.use(u, Access::SampledCompute); p.sideEffect(); }, kNothing);
    CHECK_FALSE(g.compile().ok());
}

TEST_CASE("camera: reversed depth is 1 at the near plane and still ordered at 1 AU") {
    const mat4 p = infiniteReversedProjection(1.0f, 1.6f, 0.1f);
    const auto depth = [&](f32 distance) {
        const vec4 c = p * vec4(0, 0, -distance, 1);
        return c.z / c.w;
    };
    CHECK(depth(0.1f) == doctest::Approx(1.0f));
    CHECK(depth(1e6f) > depth(1.00001e6f)); // 10 m apart at 1,000 km
    CHECK(depth(1.4e11f) > depth(1.5e11f));
    CHECK(depth(1.5e11f) > 0.0f);
}

TEST_CASE("camera: frustum planes accept what is visible and reject the rest") {
    const dquat turn = glm::angleAxis(glm::half_pi<f64>(), dvec3(0, 1, 0)); // now looks along -X
    const mat4 vp = infiniteReversedProjection(1.0f, 1.0f, 0.1f) * cameraRelativeView(turn);
    vec4 planes[5];
    frustumPlanes(vp, planes);
    const auto inside = [&](vec3 p) {
        return std::all_of(planes, planes + 5, [&](vec4 q) { return glm::dot(vec3(q), p) + q.w >= 0.0f; });
    };
    CHECK(inside({-10, 0, 0}));
    CHECK(inside({-1e9f, 0, 0}));
    CHECK_FALSE(inside({10, 0, 0}));
    CHECK_FALSE(inside({0, 0, -10}));
    CHECK_FALSE(inside({-10, 9, 0}));
    CHECK_FALSE(inside({-0.05f, 0, 0}));
}

TEST_CASE("meshes: octahedral packing and outward winding") {
    for (vec3 n : {vec3(1, 0, 0), vec3(0, -1, 0), vec3(0, 0, -1), glm::normalize(vec3(-1, 2, -3)), glm::normalize(vec3(4, -1, 1))}) {
        CHECK(glm::distance(unpackOctahedral(packOctahedral(n)), n) < 1e-4f);
        CHECK(glm::distance(unpackOctahedral(packTangent(n, true)), n) < 2e-4f);
    }
    for (const MeshData& m : {makeSphere(2.0f, 12, 24), makeBox(vec3(1, 2, 3))})
        for (size_t i = 0; i < m.indices.size(); i += 3) {
            const vec3 a = m.vertices[m.indices[i]].position, b = m.vertices[m.indices[i + 1]].position,
                       c = m.vertices[m.indices[i + 2]].position;
            REQUIRE(glm::dot(glm::cross(b - a, c - a), a + b + c) > 0.0f);
        }
}

TEST_CASE("input: actions, edges, dead zone, suppression and focus loss") {
    Input in;
    CHECK(in.bind("go", "key:W"));
    CHECK(in.bind("go", "key:S*-1"));
    CHECK(in.bind("fast", "key:Left Shift"));
    CHECK(in.bind("turn", "axis:0"));
    CHECK_FALSE(in.bind("go", "key:NoSuchKey"));
    CHECK_FALSE(in.bind("go", "axis:99"));
    const u32 w = 26, s = 22; // SDL scancodes
    in.beginFrame();
    in.setKey(w, true);
    in.setKey(w, false); // press and release within one frame still counts
    CHECK(in.pressed("go"));
    CHECK(in.value("go") == 0.0f);
    in.beginFrame();
    in.setKey(s, true);
    CHECK(in.value("go") == -1.0f);
    CHECK(in.down("go"));
    in.setPadAxis(0, 0.05f);
    CHECK(in.value("turn") == 0.0f);
    in.setPadAxis(0, -1.0f);
    CHECK(in.value("turn") == doctest::Approx(-1.0f));
    in.bind("debug.test", "key:F1");
    in.setKey(58, true); // F1
    in.setSuppressed(true);
    CHECK(in.value("go") == 0.0f);
    CHECK(in.pressed("debug.test")); // or the overlay could not be closed from the keyboard
    in.setSuppressed(false);
    in.releaseAll();
    CHECK(in.value("go") == 0.0f);

    auto c = Config::parse("[bindings]\ngo = key:E, key:Q*-0.5\n");
    in.loadBindings(*c);
    in.setKey(w, true);
    CHECK(in.value("go") == 0.0f); // the configured binding replaced W
}

TEST_CASE("shaders: a file that was cut short is refused") {
    auto file = readFile(executableDirectory() + "/shaders/tonemap.comp.spv");
    REQUIRE(file.ok());
    std::vector<u32> words(file->size() / 4);
    std::memcpy(words.data(), file->data(), words.size() * 4);
    CHECK(gpu::isCompleteSpirv(words));
    u32 accepted = 0;
    for (size_t n = 0; n < words.size(); ++n) accepted += gpu::isCompleteSpirv(std::span(words).first(n));
    CHECK(accepted <= 8); // only a cut right behind one of its few functions goes unnoticed
}

TEST_CASE("launch options") {
    const auto parse = [](std::vector<std::string> args) {
        args.insert(args.begin(), "exodus");
        std::vector<char*> argv;
        for (auto& a : args) argv.push_back(a.data());
        return LaunchOptions::parse(static_cast<int>(argv.size()), argv.data());
    };
    auto o = parse({"--headless", "--size", "640x400", "--frames", "3", "--fixed-delta", "0.5"});
    REQUIRE(o.ok());
    CHECK(o->size == uvec2(640, 400));
    CHECK(o->fixedDelta == 0.5);
    CHECK_FALSE(parse({"--headless"}).ok());
    CHECK_FALSE(parse({"--size", "640"}).ok());
    CHECK_FALSE(parse({"--frames", "-1"}).ok());
    CHECK_FALSE(parse({"--frames"}).ok());
    CHECK_FALSE(parse({"--what"}).ok());
}
