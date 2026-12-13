#include "gpu/Lavapipe.h"

#include <vulkan/vulkan.h>

extern "C" VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL vk_icdGetInstanceProcAddr(VkInstance instance, const char* name);

namespace RBX::Gpu {

Driver lavapipe()
{
	return reinterpret_cast<Driver>(&vk_icdGetInstanceProcAddr);
}

} // namespace RBX::Gpu
