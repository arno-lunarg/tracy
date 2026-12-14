// Vulkan functions intercepted to send information to Tracy. To intercept another device function:
//  - add the function of the next layer to DeviceDispatch, and load it in LoadDeviceDispatch(),
//  - implement the intercepted function, which has to call the next layer,
//  - return it in FindDeviceIntercept().

#include "TracyVkIntercepts.hpp"

#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include <tracy/TracyC.h>

namespace
{

VKAPI_ATTR VkResult VKAPI_CALL CreateGraphicsPipelines( VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines )
{
    const auto dispatch = GetDeviceDispatch( device );
    const auto res = dispatch.CreateGraphicsPipelines( device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines );

    // One call can create many pipelines. The ones that failed to be created are reported as null handles.
    if( TracyCIsStarted )
    {
        for( uint32_t i = 0; i < createInfoCount; i++ )
        {
            char msg[64];
            const auto size = snprintf( msg, sizeof( msg ), "tracy vulkan layer test 0x%" PRIx64, (uint64_t)pPipelines[i] );
            TracyCMessage( msg, (size_t)size );
        }
    }
    return res;
}

}

DeviceDispatch LoadDeviceDispatch( VkDevice device, PFN_vkGetDeviceProcAddr getDeviceProcAddr )
{
    DeviceDispatch dispatch;
    dispatch.CreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)getDeviceProcAddr( device, "vkCreateGraphicsPipelines" );
    return dispatch;
}

PFN_vkVoidFunction FindDeviceIntercept( const char* pName )
{
    if( strcmp( pName, "vkCreateGraphicsPipelines" ) == 0 ) return (PFN_vkVoidFunction)CreateGraphicsPipelines;
    return nullptr;
}
