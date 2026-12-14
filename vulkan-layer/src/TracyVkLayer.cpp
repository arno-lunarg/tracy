// Vulkan layer sending information about the Vulkan API usage of an application to Tracy. See README.md.

#include <inttypes.h>
#include <mutex>
#include <shared_mutex>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unordered_map>

#include <vulkan/vulkan.h>
#include <vulkan/vk_layer.h>

#include <tracy/TracyC.h>

#if defined _WIN32
#  define LAYER_EXPORT // Exported through the .def file
#else
#  define LAYER_EXPORT __attribute__((visibility("default")))
#endif

namespace
{

struct InstanceData
{
    VkInstance instance;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    PFN_vkDestroyInstance DestroyInstance;
};

struct DeviceData
{
    PFN_vkGetDeviceProcAddr GetDeviceProcAddr;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkCreateGraphicsPipelines CreateGraphicsPipelines;
};

// The first field of a dispatchable handle is a pointer to the loader dispatch table. It is shared by an instance and
// its physical devices, or by a device, its queues and its command buffers.
void* GetDispatchKey( void* dispatchableHandle ) { return *(void**)dispatchableHandle; }

template<typename T>
class DataMap
{
public:
    void Add( void* key, const T& data )
    {
        std::unique_lock<std::shared_mutex> lock( m_lock );
        m_map[key] = data;
    }

    T Get( void* key ) const
    {
        std::shared_lock<std::shared_mutex> lock( m_lock );
        return m_map.at( key );
    }

    T Remove( void* key )
    {
        std::unique_lock<std::shared_mutex> lock( m_lock );
        const auto it = m_map.find( key );
        const T data = it->second;
        m_map.erase( it );
        return data;
    }

private:
    mutable std::shared_mutex m_lock;
    std::unordered_map<void*, T> m_map;
};

DataMap<InstanceData> s_instances;
DataMap<DeviceData> s_devices;

// The Tracy client may be shared with another layer which also manages its lifetime. The validation layers start it when
// they are loaded, i.e. before any vkCreateInstance is executed, and stop it at the end of vkDestroyInstance. Leave it
// alone in such case, and only handle it when nobody else does.
std::mutex s_profilerLock;
uint32_t s_profilerRefCount = 0;
bool s_profilerOwned = false;

void AcquireProfiler()
{
    std::lock_guard<std::mutex> lock( s_profilerLock );
    if( s_profilerRefCount++ == 0 && !TracyCIsStarted )
    {
        ___tracy_startup_profiler();
        s_profilerOwned = true;
    }
}

void ReleaseProfiler()
{
    std::lock_guard<std::mutex> lock( s_profilerLock );
    if( --s_profilerRefCount == 0 && s_profilerOwned )
    {
        s_profilerOwned = false;
        ___tracy_shutdown_profiler();
    }
}

// Find the structure the loader uses to pass the next element of the layer chain.
template<typename T>
T* FindLayerLink( const void* pNext, VkStructureType sType )
{
    for( auto it = (const VkBaseInStructure*)pNext; it; it = it->pNext )
    {
        if( it->sType != sType ) continue;
        auto info = (T*)it;
        if( info->function == VK_LAYER_LINK_INFO ) return info;
    }
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL CreateInstance( const VkInstanceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkInstance* pInstance )
{
    auto link = FindLayerLink<VkLayerInstanceCreateInfo>( pCreateInfo->pNext, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO );
    if( !link ) return VK_ERROR_INITIALIZATION_FAILED;

    const auto getInstanceProcAddr = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    const auto createInstance = (PFN_vkCreateInstance)getInstanceProcAddr( VK_NULL_HANDLE, "vkCreateInstance" );
    if( !createInstance ) return VK_ERROR_INITIALIZATION_FAILED;

    // Advance the chain for the next layer.
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    const auto res = createInstance( pCreateInfo, pAllocator, pInstance );
    if( res != VK_SUCCESS ) return res;

    InstanceData data;
    data.instance = *pInstance;
    data.GetInstanceProcAddr = getInstanceProcAddr;
    data.DestroyInstance = (PFN_vkDestroyInstance)getInstanceProcAddr( *pInstance, "vkDestroyInstance" );
    s_instances.Add( GetDispatchKey( *pInstance ), data );

    AcquireProfiler();
    return res;
}

VKAPI_ATTR void VKAPI_CALL DestroyInstance( VkInstance instance, const VkAllocationCallbacks* pAllocator )
{
    if( instance == VK_NULL_HANDLE ) return;
    const auto data = s_instances.Remove( GetDispatchKey( instance ) );
    data.DestroyInstance( instance, pAllocator );
    ReleaseProfiler();
}

VKAPI_ATTR VkResult VKAPI_CALL CreateDevice( VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDevice* pDevice )
{
    auto link = FindLayerLink<VkLayerDeviceCreateInfo>( pCreateInfo->pNext, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO );
    if( !link ) return VK_ERROR_INITIALIZATION_FAILED;

    const auto instance = s_instances.Get( GetDispatchKey( physicalDevice ) ).instance;
    const auto getInstanceProcAddr = link->u.pLayerInfo->pfnNextGetInstanceProcAddr;
    const auto getDeviceProcAddr = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
    const auto createDevice = (PFN_vkCreateDevice)getInstanceProcAddr( instance, "vkCreateDevice" );
    if( !createDevice ) return VK_ERROR_INITIALIZATION_FAILED;

    // Advance the chain for the next layer.
    link->u.pLayerInfo = link->u.pLayerInfo->pNext;
    const auto res = createDevice( physicalDevice, pCreateInfo, pAllocator, pDevice );
    if( res != VK_SUCCESS ) return res;

    DeviceData data;
    data.GetDeviceProcAddr = getDeviceProcAddr;
    data.DestroyDevice = (PFN_vkDestroyDevice)getDeviceProcAddr( *pDevice, "vkDestroyDevice" );
    data.CreateGraphicsPipelines = (PFN_vkCreateGraphicsPipelines)getDeviceProcAddr( *pDevice, "vkCreateGraphicsPipelines" );
    s_devices.Add( GetDispatchKey( *pDevice ), data );
    return res;
}

VKAPI_ATTR void VKAPI_CALL DestroyDevice( VkDevice device, const VkAllocationCallbacks* pAllocator )
{
    if( device == VK_NULL_HANDLE ) return;
    const auto data = s_devices.Remove( GetDispatchKey( device ) );
    data.DestroyDevice( device, pAllocator );
}

VKAPI_ATTR VkResult VKAPI_CALL CreateGraphicsPipelines( VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines )
{
    const auto data = s_devices.Get( GetDispatchKey( device ) );
    const auto res = data.CreateGraphicsPipelines( device, pipelineCache, createInfoCount, pCreateInfos, pAllocator, pPipelines );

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

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr( VkInstance instance, const char* pName );
VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr( VkDevice device, const char* pName );

struct Intercept
{
    const char* name;
    PFN_vkVoidFunction function;
};

const Intercept InstanceIntercepts[] = {
    { "vkGetInstanceProcAddr", (PFN_vkVoidFunction)GetInstanceProcAddr },
    { "vkCreateInstance", (PFN_vkVoidFunction)CreateInstance },
    { "vkDestroyInstance", (PFN_vkVoidFunction)DestroyInstance },
    { "vkCreateDevice", (PFN_vkVoidFunction)CreateDevice },
};

const Intercept DeviceIntercepts[] = {
    { "vkGetDeviceProcAddr", (PFN_vkVoidFunction)GetDeviceProcAddr },
    { "vkDestroyDevice", (PFN_vkVoidFunction)DestroyDevice },
    { "vkCreateGraphicsPipelines", (PFN_vkVoidFunction)CreateGraphicsPipelines },
};

template<size_t N>
PFN_vkVoidFunction FindIntercept( const Intercept ( &intercepts )[N], const char* pName )
{
    for( const auto& v : intercepts )
    {
        if( strcmp( v.name, pName ) == 0 ) return v.function;
    }
    return nullptr;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetInstanceProcAddr( VkInstance instance, const char* pName )
{
    if( const auto function = FindIntercept( InstanceIntercepts, pName ) ) return function;
    if( const auto function = FindIntercept( DeviceIntercepts, pName ) ) return function;
    if( instance == VK_NULL_HANDLE ) return nullptr;
    return s_instances.Get( GetDispatchKey( instance ) ).GetInstanceProcAddr( instance, pName );
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL GetDeviceProcAddr( VkDevice device, const char* pName )
{
    if( const auto function = FindIntercept( DeviceIntercepts, pName ) ) return function;
    return s_devices.Get( GetDispatchKey( device ) ).GetDeviceProcAddr( device, pName );
}

}

// The only symbol the loader looks up by name, everything else is reached through the functions returned here.
extern "C" LAYER_EXPORT VKAPI_ATTR VkResult VKAPI_CALL vkNegotiateLoaderLayerInterfaceVersion( VkNegotiateLayerInterface* pVersionStruct )
{
    constexpr uint32_t LayerInterfaceVersion = 2;
    if( pVersionStruct->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT ) return VK_ERROR_INITIALIZATION_FAILED;
    if( pVersionStruct->loaderLayerInterfaceVersion < LayerInterfaceVersion ) return VK_ERROR_INITIALIZATION_FAILED;

    pVersionStruct->loaderLayerInterfaceVersion = LayerInterfaceVersion;
    pVersionStruct->pfnGetInstanceProcAddr = GetInstanceProcAddr;
    pVersionStruct->pfnGetDeviceProcAddr = GetDeviceProcAddr;
    pVersionStruct->pfnGetPhysicalDeviceProcAddr = nullptr;
    return VK_SUCCESS;
}
