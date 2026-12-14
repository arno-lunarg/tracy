# Tracy Vulkan layer

`VK_LAYER_TRACY_profiler` is an explicit Vulkan layer which sends information about the Vulkan API usage of an
application to Tracy, without having to modify the application.

This is a proof of concept. Every intercepted `vkCreateGraphicsPipelines` call sends one message per pipeline:

```
tracy vulkan layer test 0x254af5000d0
```

The value is the handle returned by the next element of the layer chain, or `0x0` if the pipeline could not be created.

This directory is a standalone project. Nothing in the rest of the Tracy repository depends on it or was changed for it.

## Building

The Vulkan SDK and CMake 3.23 are needed. Only tested on Windows so far.

```
cmake -S vulkan-layer -B vulkan-layer/build
cmake --build vulkan-layer/build --config RelWithDebInfo
```

The layer, its manifest and `TracyClient.dll` are all written to `vulkan-layer/build/layer/RelWithDebInfo`.

## Using it together with the validation layers

Both layers must use the same `TracyClient.dll`. By default the validation layers (VVL) link Tracy statically, and the
process then contains two independent profilers, each listening on its own port: VVL zones are only visible in the first
one, and messages of this layer only in the second one.

To get everything in a single trace, add these options to the usual Tracy-enabled VVL configuration:

```
-D TRACY_STATIC=OFF -D FETCHCONTENT_SOURCE_DIR_TRACY=<path to this repository>
```

- `TRACY_STATIC=OFF` makes VVL use `TracyClient.dll`.
- `FETCHCONTENT_SOURCE_DIR_TRACY` makes VVL use the Tracy sources of this repository, so that both client libraries are
  the same version. Rebuild both projects when these sources are updated.

Then copy `TracyClient.dll` next to `VkLayer_khronos_validation.dll`. Without it VVL may fail to load, and the loader only
tells so when `VK_LOADER_DEBUG=error` is set: the application just runs without validation.

```powershell
Copy-Item vulkan-layer\build\layer\RelWithDebInfo\TracyClient.dll <VVL build>\layers\RelWithDebInfo
```

Having two copies of the library on disk is fine. Windows resolves the second one to the module which is already loaded,
so there is still only one profiler in the process.

Finally, enable both layers, VVL being **first**, i.e. the closest to the application:

```powershell
$env:VK_ADD_LAYER_PATH = "<VVL build>\layers\RelWithDebInfo;<this repository>\vulkan-layer\build\layer\RelWithDebInfo"
$env:VK_INSTANCE_LAYERS = "VK_LAYER_KHRONOS_validation;VK_LAYER_TRACY_profiler"
```

The order matters because VVL wraps handles: this layer only sees the handles of the driver if it is below VVL. Layers
listed in `VK_INSTANCE_LAYERS` are above the ones enabled by the application itself, so list both of them even if the
application already enables VVL.

Being below VVL also means that pipelines VVL creates for its own use (e.g. GPU-AV) are reported, and that calls VVL does
not pass down are not.

`VK_LOADER_DEBUG=layer` prints which layers are loaded, from where, and in which order.

## Profiler lifetime

The client is built with `TRACY_MANUAL_LIFETIME`, as it is in VVL. If VVL is present, it starts and stops the profiler.
Otherwise this layer starts it in the first `vkCreateInstance` and stops it in the last `vkDestroyInstance`.

The client options which change its ABI (`TRACY_ENABLE`, `TRACY_MANUAL_LIFETIME`, `TRACY_ON_DEMAND`, `TRACY_FIBERS`...,
see `public/client/TracyMangle.hpp`) must be identical in both builds.
