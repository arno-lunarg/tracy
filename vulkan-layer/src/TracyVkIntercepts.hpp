#ifndef __TRACYVKINTERCEPTS_HPP__
#define __TRACYVKINTERCEPTS_HPP__

#include <vulkan/vulkan.h>

// Interface between the intercepted functions (TracyVkIntercepts.cpp) and the rest of the layer (TracyVkLayer.cpp).

// Functions of the next element of the layer chain, one for each intercepted function.
struct DeviceDispatch
{
    PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
};

// Implemented by the intercepts, used by the layer.
DeviceDispatch LoadDeviceDispatch( VkDevice device, PFN_vkGetDeviceProcAddr getDeviceProcAddr );
PFN_vkVoidFunction FindDeviceIntercept( const char* pName );

// Implemented by the layer, used by the intercepts. The handle can be a VkDevice, a VkQueue or a VkCommandBuffer.
DeviceDispatch GetDeviceDispatch( void* dispatchableHandle );

#endif
