#ifndef GPU_WEBGPU_H
#define GPU_WEBGPU_H

#include "gpu/Device.h"

namespace RBX::Gpu {

void requestDevice(void (*completed)());

} // namespace RBX::Gpu

#endif // GPU_WEBGPU_H
