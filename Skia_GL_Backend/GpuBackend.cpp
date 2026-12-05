#include "GpuBackend.h"

#include <spdlog/spdlog.h>

std::unique_ptr<GpuBackend> createGpuBackend(GpuBackendType type) {
    switch (type) {
        case GpuBackendType::kGL:
            return createGLBackend();
        case GpuBackendType::kVulkan:
            return createVulkanBackend();
    }
    spdlog::error("unknown gpu backend type: {}", static_cast<int>(type));
    return nullptr;
}
