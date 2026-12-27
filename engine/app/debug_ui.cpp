#include "app/debug_ui.h"

#include "platform/window.h"

#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

namespace exo {

DebugUi::DebugUi(gpu::Device& device, Window& window, Format targetFormat) : m_device(device) {
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui_ImplSDL3_InitForVulkan(window.sdl());
    const gpu::Device::Raw raw = device.raw();
    const VkFormat format = gpu::toVk(targetFormat);
    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_3;
    info.Instance = raw.instance;
    info.PhysicalDevice = raw.physicalDevice;
    info.Device = raw.device;
    info.QueueFamily = raw.queueFamily;
    info.Queue = raw.queue;
    info.DescriptorPoolSize = 64;
    info.MinImageCount = gpu::kFramesInFlight;
    info.ImageCount = gpu::kFramesInFlight;
    info.PipelineCache = raw.pipelineCache;
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.PipelineRenderingCreateInfo = {VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO};
    info.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    info.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats = &format;
    info.CheckVkResultFn = [](VkResult r) { EXO_ASSERT(r >= 0, "imgui: {}", gpu::resultName(r)); };
    EXO_ASSERT(ImGui_ImplVulkan_Init(&info), "ImGui_ImplVulkan_Init");
}

DebugUi::~DebugUi() {
    m_device.waitIdle();
    ImGui_ImplVulkan_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
}

void DebugUi::handleEvent(const SDL_Event& e) { ImGui_ImplSDL3_ProcessEvent(&e); }

void DebugUi::beginFrame() {
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGui::NewFrame();
}

void DebugUi::record(gpu::CommandList& cmd) {
    ImGui::Render();
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cmd.vk());
}

bool DebugUi::wantsInput() const { return ImGui::GetIO().WantCaptureMouse || ImGui::GetIO().WantCaptureKeyboard; }

} // namespace exo
