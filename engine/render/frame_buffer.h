#pragma once
// A buffer the CPU rewrites every frame: one copy per frame in flight, growing as needed.
#include "gpu/device.h"

#include <algorithm>

namespace exo::render {

class FrameBuffer : NonCopyable {
public:
    FrameBuffer(gpu::Device& device, std::string name) : m_device(device), m_name(std::move(name)) {}
    ~FrameBuffer() {
        for (auto h : m_buffers) m_device.destroy(h);
    }
    // Room for `count` items in the current frame's copy; write them all, the old contents are undefined.
    template <typename T> T* write(u64 count) {
        gpu::BufferHandle& h = m_buffers[m_device.frameSlot()];
        const u64 bytes = std::max<u64>(count, 1) * sizeof(T);
        if (!h || m_device.get(h).desc.size < bytes) {
            m_device.destroy(h);
            h = m_device.createBuffer({std::max<u64>(bytes + bytes / 2, 4096), gpu::MemoryKind::Upload, m_name});
        }
        return static_cast<T*>(m_device.get(h).mapped);
    }
    [[nodiscard]] u64 address() const { return m_device.get(m_buffers[m_device.frameSlot()]).address; }

private:
    gpu::Device& m_device;
    std::string m_name;
    gpu::BufferHandle m_buffers[gpu::kFramesInFlight];
};

} // namespace exo::render
