// Instance, physical device, logical device, bindless set and frame objects.
#include "core/file.h"
#include "gpu/device.h"
#include "platform/window.h"

#include <SDL3/SDL_vulkan.h>

#include <algorithm>
#include <cstring>

namespace exo::gpu {
namespace {

template <typename T, typename F, typename... Args> std::vector<T> enumerate(F&& f, Args... args) {
    u32 n = 0;
    f(args..., &n, nullptr);
    std::vector<T> v(n);
    f(args..., &n, v.data());
    v.resize(n);
    return v;
}

bool contains(const std::vector<VkExtensionProperties>& list, const char* name) {
    return std::any_of(list.begin(), list.end(),
                       [&](const auto& e) { return std::strcmp(e.extensionName, name) == 0; });
}

std::vector<VkExtensionProperties> deviceExtensions(VkPhysicalDevice pd) {
    return enumerate<VkExtensionProperties>(vkEnumerateDeviceExtensionProperties, pd,
                                            static_cast<const char*>(nullptr));
}

// Everything the renderer relies on unconditionally.
std::string missingFeature(VkPhysicalDevice pd, bool needSwapchain) {
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(pd, &props);
    if (props.apiVersion < VK_API_VERSION_1_3) return "Vulkan 1.3";
    if (needSwapchain && !contains(deviceExtensions(pd), VK_KHR_SWAPCHAIN_EXTENSION_NAME)) return "swapchain";
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    vkGetPhysicalDeviceFeatures2(pd, &f);
    if (!f13.synchronization2) return "synchronization2";
    if (!f13.dynamicRendering) return "dynamicRendering";
    if (!f12.bufferDeviceAddress) return "bufferDeviceAddress";
    if (!f12.timelineSemaphore) return "timelineSemaphore";
    if (!f12.runtimeDescriptorArray || !f12.descriptorBindingPartiallyBound ||
        !f12.shaderSampledImageArrayNonUniformIndexing || !f12.descriptorBindingSampledImageUpdateAfterBind ||
        !f12.descriptorBindingStorageImageUpdateAfterBind || !f12.descriptorBindingUpdateUnusedWhilePending)
        return "descriptor indexing";
    if (!f12.drawIndirectCount) return "drawIndirectCount";
    if (!f12.scalarBlockLayout) return "scalarBlockLayout";
    if (!f.features.multiDrawIndirect || !f.features.drawIndirectFirstInstance) return "multiDrawIndirect";
    if (!f11.shaderDrawParameters) return "shaderDrawParameters";
    if (!f.features.shaderInt64) return "shaderInt64";
    if (!f.features.shaderStorageImageWriteWithoutFormat) return "storage writes without format";
    if (!f.features.samplerAnisotropy) return "samplerAnisotropy";
    if (!f.features.textureCompressionBC) return "BC texture compression";
    if (!f.features.dualSrcBlend) return "dualSrcBlend";
    return {};
}

} // namespace

VKAPI_ATTR VkBool32 VKAPI_CALL Device::onMessage(VkDebugUtilsMessageSeverityFlagBitsEXT severity,
                                                 VkDebugUtilsMessageTypeFlagsEXT,
                                                 const VkDebugUtilsMessengerCallbackDataEXT* data, void* user) {
    if (severity & VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT) {
        ++static_cast<Device*>(user)->m_validationErrors;
        LOG_ERROR("vulkan", "{}", data->pMessage);
    } else {
        LOG_WARN("vulkan", "{}", data->pMessage);
    }
    return VK_FALSE;
}

Status Device::createInstance(const DeviceDesc& desc) {
    if (volkInitialize() != VK_SUCCESS)
        return Error{"No Vulkan driver found. Install the current graphics driver from your GPU's maker."};
    if (vkEnumerateInstanceVersion == nullptr || volkGetInstanceVersion() < VK_API_VERSION_1_3)
        return Error{"This Vulkan loader is older than 1.3. Update the graphics driver."};

    const auto available = enumerate<VkExtensionProperties>(vkEnumerateInstanceExtensionProperties,
                                                            static_cast<const char*>(nullptr));
    std::vector<const char*> extensions, layers;
    if (desc.window) {
        u32 n = 0;
        const char* const* names = SDL_Vulkan_GetInstanceExtensions(&n);
        if (!names) return Error{std::string("SDL_Vulkan_GetInstanceExtensions: ") + SDL_GetError()};
        extensions.assign(names, names + n);
    }
    m_debugUtils = desc.validation && contains(available, VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (m_debugUtils) extensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    if (desc.validation) {
        const char* layer = "VK_LAYER_KHRONOS_validation";
        const auto found = enumerate<VkLayerProperties>(vkEnumerateInstanceLayerProperties);
        if (std::any_of(found.begin(), found.end(), [&](auto& l) { return std::strcmp(l.layerName, layer) == 0; }))
            layers.push_back(layer);
        else
            LOG_WARN("gpu", "validation requested, but {} is not installed", layer);
    }

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "EXODUS";
    app.pEngineName = "Exodus Engine";
    app.apiVersion = VK_API_VERSION_1_3;
    VkDebugUtilsMessengerCreateInfoEXT messenger{VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT};
    messenger.messageSeverity =
        VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
    messenger.messageType =
        VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
    messenger.pfnUserCallback = onMessage;
    messenger.pUserData = this;
    // Synchronisation validation proves the render graph's barriers; the core checks alone do not.
    const VkValidationFeatureEnableEXT enable = VK_VALIDATION_FEATURE_ENABLE_SYNCHRONIZATION_VALIDATION_EXT;
    VkValidationFeaturesEXT features{VK_STRUCTURE_TYPE_VALIDATION_FEATURES_EXT};
    features.enabledValidationFeatureCount = 1;
    features.pEnabledValidationFeatures = &enable;

    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pNext = layers.empty() ? nullptr : &features;
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = static_cast<u32>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    info.enabledLayerCount = static_cast<u32>(layers.size());
    info.ppEnabledLayerNames = layers.data();
    if (const VkResult r = vkCreateInstance(&info, nullptr, &m_instance); r != VK_SUCCESS)
        return Error{std::string("vkCreateInstance: ") + resultName(r)};
    volkLoadInstance(m_instance);
    if (m_debugUtils) VK_CHECK(vkCreateDebugUtilsMessengerEXT(m_instance, &messenger, nullptr, &m_messenger));
    return Ok{};
}

Status Device::selectPhysicalDevice(const DeviceDesc& desc) {
    std::string rejected;
    i32 bestScore = -1;
    for (VkPhysicalDevice pd : enumerate<VkPhysicalDevice>(vkEnumeratePhysicalDevices, m_instance)) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(pd, &props);
        if (const std::string missing = missingFeature(pd, m_window != nullptr); !missing.empty()) {
            rejected += std::format("\n  {}: no {}", props.deviceName, missing);
            continue;
        }
        const auto families = [&] {
            u32 n = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, nullptr);
            std::vector<VkQueueFamilyProperties> v(n);
            vkGetPhysicalDeviceQueueFamilyProperties(pd, &n, v.data());
            return v;
        }();
        i32 graphics = -1;
        bool compute = false, transfer = false;
        for (u32 i = 0; i < families.size(); ++i) {
            const VkQueueFlags q = families[i].queueFlags;
            VkBool32 present = VK_TRUE;
            if (m_surface) vkGetPhysicalDeviceSurfaceSupportKHR(pd, i, m_surface, &present);
            if (graphics < 0 && (q & VK_QUEUE_GRAPHICS_BIT) && (q & VK_QUEUE_COMPUTE_BIT) && present)
                graphics = static_cast<i32>(i);
            if (!(q & VK_QUEUE_GRAPHICS_BIT) && (q & VK_QUEUE_COMPUTE_BIT)) compute = true;
            if (!(q & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) && (q & VK_QUEUE_TRANSFER_BIT)) transfer = true;
        }
        if (graphics < 0) {
            rejected += std::format("\n  {}: no usable queue", props.deviceName);
            continue;
        }
        // Laptops have two GPUs; prefer the discrete one unless the player asked for another.
        i32 score = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU     ? 3
                    : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2
                    : props.deviceType == VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU    ? 1
                                                                                  : 0;
        if (!desc.preferredGpu.empty() && std::string(props.deviceName).find(desc.preferredGpu) != std::string::npos)
            score += 10;
        LOG_INFO("gpu", "found {} (score {})", props.deviceName, score);
        if (score <= bestScore) continue;
        bestScore = score;
        m_physical = pd;
        m_queueFamily = static_cast<u32>(graphics);
        m_caps = {};
        m_caps.name = props.deviceName;
        m_caps.vendorId = props.vendorID;
        m_caps.apiVersion = props.apiVersion;
        m_caps.discrete = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
        m_caps.software = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU;
        m_caps.asyncComputeQueue = compute;
        m_caps.transferQueue = transfer;
        m_caps.timestampPeriodNs =
            families[static_cast<u32>(graphics)].timestampValidBits >= 36 ? props.limits.timestampPeriod : 0.0f;
        m_caps.maxAnisotropy = std::min(16.0f, props.limits.maxSamplerAnisotropy);
    }
    if (bestScore < 0) return Error{"No GPU can run EXODUS." + rejected};
    return Ok{};
}

Status Device::createLogicalDevice() {
    const auto available = deviceExtensions(m_physical);
    std::vector<const char*> extensions;
    const auto enableIf = [&](const char* name) {
        if (!contains(available, name)) return false;
        extensions.push_back(name);
        return true;
    };
    if (m_window) extensions.push_back(VK_KHR_SWAPCHAIN_EXTENSION_NAME);
    m_caps.memoryBudget = enableIf(VK_EXT_MEMORY_BUDGET_EXTENSION_NAME);

    // Query the optional features, then pass the same structures back to enable them.
    VkPhysicalDeviceAccelerationStructureFeaturesKHR as{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR};
    VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR};
    VkPhysicalDeviceRayTracingPipelineFeaturesKHR rt{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_TRACING_PIPELINE_FEATURES_KHR};
    VkPhysicalDeviceMeshShaderFeaturesEXT ms{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT};
    void* chain = nullptr;
    const auto link = [&](auto& s) {
        s.pNext = chain;
        chain = &s;
    };
    const bool hasAs = contains(available, VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME) &&
                       contains(available, VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
    const bool hasRq = hasAs && contains(available, VK_KHR_RAY_QUERY_EXTENSION_NAME);
    const bool hasRt = hasAs && contains(available, VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
    const bool hasMs = contains(available, VK_EXT_MESH_SHADER_EXTENSION_NAME);
    if (hasAs) link(as);
    if (hasRq) link(rq);
    if (hasRt) link(rt);
    if (hasMs) link(ms);
    VkPhysicalDeviceFeatures2 query{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, chain};
    vkGetPhysicalDeviceFeatures2(m_physical, &query);
    if (hasAs) {
        enableIf(VK_KHR_ACCELERATION_STRUCTURE_EXTENSION_NAME);
        enableIf(VK_KHR_DEFERRED_HOST_OPERATIONS_EXTENSION_NAME);
        as.accelerationStructureCaptureReplay = VK_FALSE;
        as.accelerationStructureHostCommands = VK_FALSE;
        as.accelerationStructureIndirectBuild = VK_FALSE;
    }
    if (hasRq) enableIf(VK_KHR_RAY_QUERY_EXTENSION_NAME);
    if (hasRt) {
        enableIf(VK_KHR_RAY_TRACING_PIPELINE_EXTENSION_NAME);
        rt.rayTracingPipelineShaderGroupHandleCaptureReplay = VK_FALSE;
        rt.rayTracingPipelineShaderGroupHandleCaptureReplayMixed = VK_FALSE;
    }
    if (hasMs) {
        enableIf(VK_EXT_MESH_SHADER_EXTENSION_NAME);
        ms.multiviewMeshShader = VK_FALSE;                  // these three need features we do not enable
        ms.primitiveFragmentShadingRateMeshShader = VK_FALSE;
        ms.meshShaderQueries = VK_FALSE;
    }
    m_caps.rayQuery = hasRq && as.accelerationStructure && rq.rayQuery;
    m_caps.rayTracingPipeline = hasRt && as.accelerationStructure && rt.rayTracingPipeline;
    m_caps.meshShader = hasMs && ms.meshShader && ms.taskShader;
    m_caps.wireframe = query.features.fillModeNonSolid;
    m_caps.depthClamp = query.features.depthClamp;

    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, chain};
    f13.synchronization2 = f13.dynamicRendering = VK_TRUE;
    f13.shaderDemoteToHelperInvocation = VK_TRUE; // what `discard` compiles to; every 1.3 device has it
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    f12.bufferDeviceAddress = f12.timelineSemaphore = f12.drawIndirectCount = f12.scalarBlockLayout = VK_TRUE;
    f12.descriptorIndexing = f12.runtimeDescriptorArray = f12.descriptorBindingPartiallyBound = VK_TRUE;
    f12.shaderSampledImageArrayNonUniformIndexing = VK_TRUE;
    f12.descriptorBindingSampledImageUpdateAfterBind = f12.descriptorBindingStorageImageUpdateAfterBind = VK_TRUE;
    f12.descriptorBindingUpdateUnusedWhilePending = VK_TRUE;
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    f11.shaderDrawParameters = VK_TRUE;
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    f.features.multiDrawIndirect = f.features.drawIndirectFirstInstance = VK_TRUE;
    f.features.dualSrcBlend = VK_TRUE;
    f.features.shaderInt64 = f.features.samplerAnisotropy = f.features.textureCompressionBC = VK_TRUE;
    f.features.fillModeNonSolid = query.features.fillModeNonSolid;
    f.features.depthClamp = query.features.depthClamp;
    f.features.independentBlend = query.features.independentBlend;
    f.features.shaderStorageImageWriteWithoutFormat = VK_TRUE;

    const f32 priority = 1.0f;
    VkDeviceQueueCreateInfo queue{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queue.queueFamilyIndex = m_queueFamily;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;
    VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f};
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = static_cast<u32>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    if (const VkResult r = vkCreateDevice(m_physical, &info, nullptr, &m_device); r != VK_SUCCESS)
        return Error{std::string("vkCreateDevice: ") + resultName(r)};
    volkLoadDevice(m_device);
    vkGetDeviceQueue(m_device, m_queueFamily, 0, &m_queue);

    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vkGetPhysicalDeviceProperties2(m_physical, &props);
    m_caps.driver = std::string(driver.driverName) + " " + driver.driverInfo;

    VmaVulkanFunctions functions{};
    functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
    functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
    VmaAllocatorCreateInfo allocator{};
    allocator.flags = VMA_ALLOCATOR_CREATE_BUFFER_DEVICE_ADDRESS_BIT;
    if (m_caps.memoryBudget) allocator.flags |= VMA_ALLOCATOR_CREATE_EXT_MEMORY_BUDGET_BIT;
    allocator.instance = m_instance;
    allocator.physicalDevice = m_physical;
    allocator.device = m_device;
    allocator.vulkanApiVersion = VK_API_VERSION_1_3;
    allocator.pVulkanFunctions = &functions;
    VK_CHECK(vmaCreateAllocator(&allocator, &m_allocator));

    const VkPhysicalDeviceMemoryProperties* memory = nullptr;
    vmaGetMemoryProperties(m_allocator, &memory);
    for (u32 i = 0; i < memory->memoryHeapCount; ++i)
        if (memory->memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            m_caps.deviceLocalBytes += memory->memoryHeaps[i].size;

    LOG_INFO("gpu", "using {} ({}), {} MiB{}", m_caps.name, m_caps.driver, m_caps.deviceLocalBytes >> 20,
             m_caps.software ? " [SOFTWARE RENDERER: timings mean nothing]" : "");
    LOG_INFO("gpu", "ray query {}, ray pipeline {}, mesh shader {}, async compute {}, transfer queue {}",
             m_caps.rayQuery, m_caps.rayTracingPipeline, m_caps.meshShader, m_caps.asyncComputeQueue,
             m_caps.transferQueue);
    return Ok{};
}

void Device::createBindless() {
    const VkDescriptorSetLayoutBinding bindings[] = {
        {0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kMaxSampled, VK_SHADER_STAGE_ALL, nullptr},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, kMaxStorage, VK_SHADER_STAGE_ALL, nullptr},
        {2, VK_DESCRIPTOR_TYPE_SAMPLER, static_cast<u32>(Sampler::Count), VK_SHADER_STAGE_ALL, nullptr},
    };
    const VkDescriptorBindingFlags growing = VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT |
                                             VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT |
                                             VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT;
    const VkDescriptorBindingFlags flags[] = {growing, growing, 0};
    VkDescriptorSetLayoutBindingFlagsCreateInfo flagInfo{
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO, nullptr, 3, flags};
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, &flagInfo};
    layout.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    layout.bindingCount = 3;
    layout.pBindings = bindings;
    VK_CHECK(vkCreateDescriptorSetLayout(m_device, &layout, nullptr, &m_setLayout));

    VkDescriptorPoolSize sizes[3];
    for (int i = 0; i < 3; ++i) sizes[i] = {bindings[i].descriptorType, bindings[i].descriptorCount};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pool.maxSets = 1;
    pool.poolSizeCount = 3;
    pool.pPoolSizes = sizes;
    VK_CHECK(vkCreateDescriptorPool(m_device, &pool, nullptr, &m_descriptorPool));
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = m_descriptorPool;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &m_setLayout;
    VK_CHECK(vkAllocateDescriptorSets(m_device, &alloc, &m_set));

    const VkPushConstantRange push{VK_SHADER_STAGE_ALL, 0, kPushConstantBytes};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = 1;
    pl.pSetLayouts = &m_setLayout;
    pl.pushConstantRangeCount = 1;
    pl.pPushConstantRanges = &push;
    VK_CHECK(vkCreatePipelineLayout(m_device, &pl, nullptr, &m_pipelineLayout));

    for (u32 i = 0; i < static_cast<u32>(Sampler::Count); ++i) {
        const auto kind = static_cast<Sampler>(i);
        const bool linear = kind != Sampler::NearestClamp;
        VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        s.magFilter = s.minFilter = linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
        s.mipmapMode = linear ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST;
        s.addressModeU = s.addressModeV = s.addressModeW = kind == Sampler::LinearRepeat
                                                               ? VK_SAMPLER_ADDRESS_MODE_REPEAT
                                                               : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        s.maxLod = VK_LOD_CLAMP_NONE;
        if (kind == Sampler::LinearRepeat) {
            s.anisotropyEnable = VK_TRUE;
            s.maxAnisotropy = m_caps.maxAnisotropy;
        }
        if (kind == Sampler::ShadowCompare) {
            s.compareEnable = VK_TRUE;
            s.compareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
            s.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
        }
        VkSampler sampler;
        VK_CHECK(vkCreateSampler(m_device, &s, nullptr, &sampler));
        m_samplers.push_back(sampler);
        const VkDescriptorImageInfo image{sampler, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = m_set;
        write.dstBinding = 2;
        write.dstArrayElement = i;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLER;
        write.pImageInfo = &image;
        vkUpdateDescriptorSets(m_device, 1, &write, 0, nullptr);
    }

    std::vector<u8> cacheData;
    if (!m_pipelineCachePath.empty())
        if (auto file = readFile(m_pipelineCachePath)) cacheData = std::move(*file);
    VkPipelineCacheCreateInfo cache{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
    cache.initialDataSize = cacheData.size(); // the driver ignores data from another GPU or driver version
    cache.pInitialData = cacheData.data();
    VK_CHECK(vkCreatePipelineCache(m_device, &cache, nullptr, &m_pipelineCache));
}

void Device::createFrames() {
    VkSemaphoreTypeCreateInfo type{VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO};
    type.semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE;
    VkSemaphoreCreateInfo timeline{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type};
    VK_CHECK(vkCreateSemaphore(m_device, &timeline, nullptr, &m_timeline));
    for (Frame& f : m_frames) {
        VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pool.flags = VK_COMMAND_POOL_CREATE_TRANSIENT_BIT;
        pool.queueFamilyIndex = m_queueFamily;
        VK_CHECK(vkCreateCommandPool(m_device, &pool, nullptr, &f.pool));
        VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        alloc.commandPool = f.pool;
        alloc.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        alloc.commandBufferCount = 2;
        VkCommandBuffer buffers[2];
        VK_CHECK(vkAllocateCommandBuffers(m_device, &alloc, buffers));
        f.uploads = buffers[0];
        f.main = buffers[1];
        f.list = CommandList(*this, f.main);
        VkSemaphoreCreateInfo binary{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK_CHECK(vkCreateSemaphore(m_device, &binary, nullptr, &f.acquired));
        if (m_caps.timestampPeriodNs > 0) {
            VkQueryPoolCreateInfo q{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
            q.queryType = VK_QUERY_TYPE_TIMESTAMP;
            q.queryCount = kMaxTimings * 2;
            VK_CHECK(vkCreateQueryPool(m_device, &q, nullptr, &f.queries));
        }
    }
}

Result<std::unique_ptr<Device>> Device::create(const DeviceDesc& desc) {
    std::unique_ptr<Device> d(new Device);
    d->m_window = desc.window;
    d->m_vsync = desc.vsync;
    d->m_shaderDirectory = desc.shaderDirectory;
    d->m_pipelineCachePath = desc.pipelineCachePath;
    if (Status s = d->createInstance(desc); !s) return Error{s.error()};
    if (desc.window && !SDL_Vulkan_CreateSurface(desc.window->sdl(), d->m_instance, nullptr, &d->m_surface))
        return Error{std::string("SDL_Vulkan_CreateSurface: ") + SDL_GetError()};
    if (Status s = d->selectPhysicalDevice(desc); !s) return Error{s.error()};
    if (Status s = d->createLogicalDevice(); !s) return Error{s.error()};
    d->createBindless();
    d->createFrames();
    if (desc.window)
        if (Status s = d->createSwapchain(); !s) return Error{s.error()};
    return d;
}

Device::~Device() {
    if (m_device) {
        vkDeviceWaitIdle(m_device);
        m_buffers.forEach([&](BufferHandle, Buffer& b) { vmaDestroyBuffer(m_allocator, b.buffer, b.allocation); });
        m_textures.forEach([&](TextureHandle, Texture& t) {
            vkDestroyImageView(m_device, t.view, nullptr);
            vmaDestroyImage(m_allocator, t.image, t.allocation);
        });
        for (Pending& p : m_pending) p.destroy();
        m_pipelines.forEach([&](PipelineHandle, Pipeline& p) { vkDestroyPipeline(m_device, p.pipeline, nullptr); });
        destroySwapchain();
        if (m_swapchain) vkDestroySwapchainKHR(m_device, m_swapchain, nullptr);
        if (m_pipelineCache && !m_pipelineCachePath.empty()) {
            size_t size = 0;
            vkGetPipelineCacheData(m_device, m_pipelineCache, &size, nullptr);
            std::vector<u8> data(size);
            if (vkGetPipelineCacheData(m_device, m_pipelineCache, &size, data.data()) == VK_SUCCESS)
                if (Status s = writeFileAtomic(m_pipelineCachePath, std::span<const u8>(data)); !s)
                    LOG_WARN("gpu", "{}", s.error());
        }
        vkDestroyPipelineCache(m_device, m_pipelineCache, nullptr);
        for (VkSampler s : m_samplers) vkDestroySampler(m_device, s, nullptr);
        vkDestroyPipelineLayout(m_device, m_pipelineLayout, nullptr);
        vkDestroyDescriptorPool(m_device, m_descriptorPool, nullptr);
        vkDestroyDescriptorSetLayout(m_device, m_setLayout, nullptr);
        for (Frame& f : m_frames) {
            vkDestroyQueryPool(m_device, f.queries, nullptr);
            vkDestroySemaphore(m_device, f.acquired, nullptr);
            vkDestroyCommandPool(m_device, f.pool, nullptr);
        }
        vkDestroySemaphore(m_device, m_timeline, nullptr);
        if (m_allocator) vmaDestroyAllocator(m_allocator);
        vkDestroyDevice(m_device, nullptr);
    }
    if (m_surface) vkDestroySurfaceKHR(m_instance, m_surface, nullptr);
    if (m_messenger) vkDestroyDebugUtilsMessengerEXT(m_instance, m_messenger, nullptr);
    if (m_instance) vkDestroyInstance(m_instance, nullptr);
}

Device::Raw Device::raw() const {
    return {m_instance, m_physical, m_device, m_queue, m_queueFamily, m_allocator, m_pipelineLayout, m_set,
            m_pipelineCache};
}

void Device::setName(VkObjectType type, u64 object, const std::string& name) const {
    if (!m_debugUtils || name.empty()) return;
    VkDebugUtilsObjectNameInfoEXT info{VK_STRUCTURE_TYPE_DEBUG_UTILS_OBJECT_NAME_INFO_EXT};
    info.objectType = type;
    info.objectHandle = object;
    info.pObjectName = name.c_str();
    vkSetDebugUtilsObjectNameEXT(m_device, &info);
}

} // namespace exo::gpu
