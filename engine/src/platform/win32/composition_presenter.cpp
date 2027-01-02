// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)
#include "../composition_presenter.h"
#include "composition_bridge_abi.h"

#include <vibranceUI/core/logger.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <string>
#include <utility>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace
{
std::uint32_t memory_type_index(
    vk::PhysicalDevice physicalDevice,
    std::uint32_t typeBits,
    vk::MemoryPropertyFlags desired)
{
    const vk::PhysicalDeviceMemoryProperties properties =
        physicalDevice.getMemoryProperties();
    for (std::uint32_t index = 0u; index < properties.memoryTypeCount; ++index)
    {
        if ((typeBits & (1u << index)) != 0u &&
            (properties.memoryTypes[index].propertyFlags & desired) == desired)
        {
            return index;
        }
    }
    for (std::uint32_t index = 0u; index < properties.memoryTypeCount; ++index)
    {
        if ((typeBits & (1u << index)) != 0u)
        {
            return index;
        }
    }
    return UINT32_MAX;
}
}

struct CompositionPresenter::Impl
{
    struct SharedImage
    {
        vk::Image image {};
        vk::DeviceMemory memory {};
        bool firstUse = true;
    };

#if defined(_WIN32)
    HMODULE module = nullptr;
    VibranceCompositionHandle bridge = nullptr;
    VibranceCompositionDestroyFn destroy = nullptr;
    VibranceCompositionResizeFn resize = nullptr;
    VibranceCompositionAcquireFn acquire = nullptr;
    VibranceCompositionPresentFn present = nullptr;
    VibranceCompositionUploadFn upload = nullptr;
    VibranceCompositionSetRegionsFn setRegions = nullptr;
    VibranceCompositionSetSharedSourcesFn setSharedSources = nullptr;
    VibranceCompositionLastErrorFn lastError = nullptr;
#endif
    std::string lastRegionError;
    std::string lastPresentError;
    std::vector<SharedImage> images;
    std::uint32_t width = 0u;
    std::uint32_t height = 0u;
    std::uint32_t graphicsQueueFamilyIndex = UINT32_MAX;
    bool gpuInterop = false;
    bool ready = false;

#if defined(_WIN32)
    VibranceCompositionCreateFn create = nullptr;

    bool load_bridge()
    {
        module = load_module();
        if (!module)
        {
            Logger::fetch_logger()->warning(
                "Windows Composition presenter is unavailable: "
                "vibrance_win32_composition.dll was not found.");
            return false;
        }

        const auto abiVersion = load_function<VibranceCompositionAbiVersionFn>(
            module,
            VIBRANCE_COMPOSITION_ABI_VERSION_SYMBOL);
        create = load_function<VibranceCompositionCreateFn>(
            module,
            VIBRANCE_COMPOSITION_CREATE_SYMBOL);
        lastError = load_function<VibranceCompositionLastErrorFn>(
            module,
            VIBRANCE_COMPOSITION_LAST_ERROR_SYMBOL);
        destroy = load_function<VibranceCompositionDestroyFn>(
            module,
            VIBRANCE_COMPOSITION_DESTROY_SYMBOL);
        resize = load_function<VibranceCompositionResizeFn>(
            module, VIBRANCE_COMPOSITION_RESIZE_SYMBOL);
        acquire = load_function<VibranceCompositionAcquireFn>(
            module,
            VIBRANCE_COMPOSITION_ACQUIRE_SYMBOL);
        present = load_function<VibranceCompositionPresentFn>(
            module,
            VIBRANCE_COMPOSITION_PRESENT_SYMBOL);
        upload = load_function<VibranceCompositionUploadFn>(
            module,
            VIBRANCE_COMPOSITION_UPLOAD_SYMBOL);
        setRegions = load_function<VibranceCompositionSetRegionsFn>(
            module,
            VIBRANCE_COMPOSITION_SET_REGIONS_SYMBOL);
        setSharedSources = load_function<VibranceCompositionSetSharedSourcesFn>(
            module, VIBRANCE_COMPOSITION_SET_SHARED_SOURCES_SYMBOL);
        if (!abiVersion || !create || !destroy || !resize || !acquire ||
            !present || !upload || !setRegions ||
            abiVersion() != VIBRANCE_COMPOSITION_ABI_VERSION)
        {
            Logger::fetch_logger()->warning(
                "Windows Composition presenter ABI is missing or incompatible.");
            return false;
        }

        return true;
    }

    static HMODULE load_module()
    {
        wchar_t enginePath[MAX_PATH] {};
        HMODULE engineModule = nullptr;
        const auto address = reinterpret_cast<LPCWSTR>(
            reinterpret_cast<const void*>(&system_backdrop_platform_supported));
        if (GetModuleHandleExW(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                address,
                &engineModule) != FALSE &&
            GetModuleFileNameW(engineModule, enginePath, MAX_PATH) > 0u)
        {
            wchar_t* separator = std::wcsrchr(enginePath, L'\\');
            if (separator)
            {
                *(separator + 1) = L'\0';
                const wchar_t fileName[] = L"vibrance_win32_composition.dll";
                if (std::wcslen(enginePath) + std::size(fileName) < MAX_PATH)
                {
                    std::wcscat(enginePath, fileName);
                    if (HMODULE result = LoadLibraryExW(
                            enginePath,
                            nullptr,
                            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                                LOAD_LIBRARY_SEARCH_DEFAULT_DIRS))
                    {
                        return result;
                    }
                }
            }
        }
        return LoadLibraryW(L"vibrance_win32_composition.dll");
    }

    template <typename Function>
    static Function load_function(HMODULE moduleHandle, const char* symbol)
    {
        return reinterpret_cast<Function>(GetProcAddress(moduleHandle, symbol));
    }
#endif

    void destroy_vulkan_images(vk::Device device)
    {
        if (!device)
        {
            images.clear();
            return;
        }
        for (SharedImage& shared : images)
        {
            if (shared.image)
            {
                device.destroyImage(shared.image);
            }
            if (shared.memory)
            {
                device.freeMemory(shared.memory);
            }
        }
        images.clear();
    }

#if defined(_WIN32)
    bool import_image(
        vk::PhysicalDevice physicalDevice,
        vk::Device logicalDevice,
        HANDLE sharedHandle,
        SharedImage& destination)
    {
        vk::ExternalMemoryImageCreateInfo externalInfo = {};
        externalInfo.handleTypes =
            vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;

        vk::ImageCreateInfo imageInfo = {};
        imageInfo.pNext = &externalInfo;
        imageInfo.imageType = vk::ImageType::e2D;
        imageInfo.format = vk::Format::eB8G8R8A8Unorm;
        imageInfo.extent = vk::Extent3D(width, height, 1u);
        imageInfo.mipLevels = 1u;
        imageInfo.arrayLayers = 1u;
        imageInfo.samples = vk::SampleCountFlagBits::e1;
        imageInfo.tiling = vk::ImageTiling::eOptimal;
        imageInfo.usage = vk::ImageUsageFlagBits::eTransferDst |
            vk::ImageUsageFlagBits::eTransferSrc;
        imageInfo.sharingMode = vk::SharingMode::eExclusive;
        imageInfo.initialLayout = vk::ImageLayout::eUndefined;

        auto imageResult = logicalDevice.createImage(imageInfo);
        if (imageResult.result != vk::Result::eSuccess)
        {
            return false;
        }
        destination.image = imageResult.value;

        const vk::MemoryRequirements requirements =
            logicalDevice.getImageMemoryRequirements(destination.image);
        const auto getHandleProperties = reinterpret_cast<
            PFN_vkGetMemoryWin32HandlePropertiesKHR>(
                vkGetDeviceProcAddr(
                    static_cast<VkDevice>(logicalDevice),
                    "vkGetMemoryWin32HandlePropertiesKHR"));
        VkMemoryWin32HandlePropertiesKHR handleProperties {
            VK_STRUCTURE_TYPE_MEMORY_WIN32_HANDLE_PROPERTIES_KHR,
            nullptr,
            0u
        };
        if (!getHandleProperties ||
            getHandleProperties(
                static_cast<VkDevice>(logicalDevice),
                VK_EXTERNAL_MEMORY_HANDLE_TYPE_D3D11_TEXTURE_BIT,
                sharedHandle,
                &handleProperties) != VK_SUCCESS)
        {
            logicalDevice.destroyImage(destination.image);
            destination.image = nullptr;
            return false;
        }




        const std::uint32_t compatibleMemoryTypes =
            requirements.memoryTypeBits &
            handleProperties.memoryTypeBits;
        const std::uint32_t typeIndex = memory_type_index(
            physicalDevice,
            compatibleMemoryTypes,
            vk::MemoryPropertyFlagBits::eDeviceLocal);
        if (typeIndex == UINT32_MAX)
        {
            logicalDevice.destroyImage(destination.image);
            destination.image = nullptr;
            return false;
        }

        vk::MemoryDedicatedAllocateInfo dedicatedInfo = {};
        dedicatedInfo.image = destination.image;

        vk::ImportMemoryWin32HandleInfoKHR importInfo = {};
        importInfo.pNext = &dedicatedInfo;
        importInfo.handleType =
            vk::ExternalMemoryHandleTypeFlagBits::eD3D11Texture;
        importInfo.handle = sharedHandle;

        vk::MemoryAllocateInfo allocationInfo = {};
        allocationInfo.pNext = &importInfo;
        allocationInfo.allocationSize = requirements.size;
        allocationInfo.memoryTypeIndex = typeIndex;
        auto memoryResult = logicalDevice.allocateMemory(allocationInfo);
        if (memoryResult.result != vk::Result::eSuccess)
        {
            logicalDevice.destroyImage(destination.image);
            destination.image = nullptr;
            return false;
        }
        destination.memory = memoryResult.value;

        const vk::Result bindResult = logicalDevice.bindImageMemory(
            destination.image,
            destination.memory,
            0u);
        if (bindResult != vk::Result::eSuccess)
        {
            logicalDevice.destroyImage(destination.image);
            logicalDevice.freeMemory(destination.memory);
            destination = {};
            return false;
        }
        return true;
    }
#endif
};

CompositionPresenter::CompositionPresenter() :
    impl(std::make_unique<Impl>())
{
}

CompositionPresenter::~CompositionPresenter()
{
    shutdown({});
}

bool CompositionPresenter::initialise(
    void* nativeWindow,
    vk::PhysicalDevice physicalDevice,
    vk::Device logicalDevice,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t bufferCount,
    std::uint32_t graphicsQueueFamilyIndex,
    bool transparentFramebuffer,
    bool enableVulkanInterop)
{
#if !defined(_WIN32)
    (void)nativeWindow;
    (void)physicalDevice;
    (void)logicalDevice;
    (void)width;
    (void)height;
    (void)bufferCount;
    (void)graphicsQueueFamilyIndex;
    (void)transparentFramebuffer;
    (void)enableVulkanInterop;
    return false;
#else
    if (!nativeWindow || !physicalDevice || !logicalDevice ||
        width == 0u || height == 0u)
    {
        return false;
    }

    shutdown(logicalDevice);
    if (!impl->load_bridge())
    {
        shutdown(logicalDevice);
        return false;
    }

    vk::PhysicalDeviceIDProperties idProperties = {};
    vk::PhysicalDeviceProperties2 properties = {};
    properties.pNext = &idProperties;
    physicalDevice.getProperties2(&properties);
    if (!idProperties.deviceLUIDValid && enableVulkanInterop)
    {
        Logger::fetch_logger()->warning(
            "Windows Composition presenter could not match the Vulkan GPU to DXGI.");
        shutdown(logicalDevice);
        return false;
    }

    LUID adapterLuid {};
    if (idProperties.deviceLUIDValid)
    {
        std::memcpy(&adapterLuid, idProperties.deviceLUID, VK_LUID_SIZE);
    }
    const std::uint32_t safeBufferCount = std::clamp(
        bufferCount,
        2u,
        VIBRANCE_COMPOSITION_MAX_BUFFERS);
    VibranceCompositionCreateInfo createInfo = {};
    createInfo.width = width;
    createInfo.height = height;
    createInfo.bufferCount = safeBufferCount;
    createInfo.adapterLuidLow = adapterLuid.LowPart;
    createInfo.adapterLuidHigh = adapterLuid.HighPart;
    if (transparentFramebuffer)
    {
        createInfo.flags |=
            VIBRANCE_COMPOSITION_CREATE_TRANSPARENT_FRAMEBUFFER;
    }
    if (!enableVulkanInterop)
    {
        createInfo.flags |= VIBRANCE_COMPOSITION_CREATE_CPU_UPLOAD;
    }
    createInfo.window = nativeWindow;

    std::vector<VibranceCompositionBuffer> buffers(safeBufferCount);
    for (std::uint32_t index = 0u; index < safeBufferCount; ++index)
    {
        buffers[index].index = index;
    }
    impl->bridge = impl->create(
        &createInfo,
        buffers.data(),
        static_cast<std::uint32_t>(buffers.size()));
    if (!impl->bridge)
    {
        const char* detail = impl->lastError ? impl->lastError() : nullptr;
        Logger::fetch_logger()->warning(
            "Windows Composition/D3D11 presenter initialisation failed; using native Vulkan presentation.");
        if (detail && detail[0] != '\0')
        {
            Logger::fetch_logger()->warning(
                std::string("Windows Composition bridge detail: ") + detail);
        }
        shutdown(logicalDevice);
        return false;
    }

    impl->width = width;
    impl->height = height;
    impl->graphicsQueueFamilyIndex = graphicsQueueFamilyIndex;
    impl->gpuInterop = enableVulkanInterop;
    impl->images.resize(safeBufferCount);
    if (enableVulkanInterop)
    {
        for (std::uint32_t index = 0u; index < safeBufferCount; ++index)
        {
            if (!buffers[index].sharedHandle ||
                !impl->import_image(
                    physicalDevice,
                    logicalDevice,
                    static_cast<HANDLE>(buffers[index].sharedHandle),
                    impl->images[index]))
            {
                Logger::fetch_logger()->warning(
                    "Vulkan could not import a D3D11 Composition buffer; using native presentation.");
                shutdown(logicalDevice);
                return false;
            }
        }
    }

    impl->ready = true;
    Logger::fetch_logger()->info(enableVulkanInterop ?
        "Windows Composition presenter enabled: Vulkan renderer -> D3D11 shared-texture bridge -> OS compositor." :
        "Windows Composition presenter enabled: Vulkan renderer -> host upload -> D3D11 -> OS compositor.");
    return true;
#endif
}

bool CompositionPresenter::set_shared_sources(std::span<void* const> handles)
{
    return available() && impl->setSharedSources &&
        impl->setSharedSources(impl->bridge, handles.data(), static_cast<std::uint32_t>(handles.size())) != 0u;
}

bool CompositionPresenter::initialise_cpu(void* nativeWindow, std::uint32_t adapterLow,
    std::int32_t adapterHigh, std::uint32_t width, std::uint32_t height,
    std::uint32_t bufferCount, bool transparentFramebuffer)
{
    shutdown({});
    if (!nativeWindow || !width || !height || !impl->load_bridge()) return false;
    const auto count = std::clamp(bufferCount, 2u, VIBRANCE_COMPOSITION_MAX_BUFFERS);
    const auto flags = VIBRANCE_COMPOSITION_CREATE_CPU_UPLOAD |
        (transparentFramebuffer ? VIBRANCE_COMPOSITION_CREATE_TRANSPARENT_FRAMEBUFFER : 0u);
    const VibranceCompositionCreateInfo info {
        sizeof(VibranceCompositionCreateInfo), width, height, count, adapterLow, adapterHigh, flags, nativeWindow };
    std::vector<VibranceCompositionBuffer> buffers(count);
    impl->bridge = impl->create(&info, buffers.data(), count);
    if (!impl->bridge)
    {
        const char* detail = impl->lastError ? impl->lastError() : nullptr;
        if (detail && detail[0])
            Logger::fetch_logger()->warning(std::string("Windows Composition bridge: ") + detail);
        shutdown({});
        return false;
    }
    impl->images.resize(count);
    impl->width = width;
    impl->height = height;
    impl->ready = true;
    return true;
}

bool CompositionPresenter::resize(vk::PhysicalDevice physicalDevice,
    vk::Device logicalDevice, std::uint32_t width, std::uint32_t height)
{
    if (!available() || !width || !height || (impl->gpuInterop && (!physicalDevice || !logicalDevice)))
        return false;
    if (logicalDevice && logicalDevice.waitIdle() != vk::Result::eSuccess) return false;
    std::vector<VibranceCompositionBuffer> buffers(impl->images.size());
    if (!impl->resize(impl->bridge, width, height, buffers.data(),
            static_cast<std::uint32_t>(buffers.size())))
        return false;
    impl->destroy_vulkan_images(logicalDevice);
    impl->width = width;
    impl->height = height;
    impl->images.resize(buffers.size());
    if (impl->gpuInterop)
    {
        for (std::size_t index = 0; index < buffers.size(); ++index)
        {
            if (!buffers[index].sharedHandle || !impl->import_image(physicalDevice,
                    logicalDevice, static_cast<HANDLE>(buffers[index].sharedHandle),
                    impl->images[index]))
            {
                impl->ready = false;
                return false;
            }
        }
    }
    impl->lastRegionError.clear();
    impl->lastPresentError.clear();
    return true;
}

void CompositionPresenter::shutdown(vk::Device logicalDevice)
{
    if (!impl)
    {
        return;
    }
    if (logicalDevice)
    {
        (void)logicalDevice.waitIdle();
    }
    impl->ready = false;
    impl->destroy_vulkan_images(logicalDevice);
#if defined(_WIN32)
    if (impl->bridge && impl->destroy)
    {
        impl->destroy(impl->bridge);
    }
    impl->bridge = nullptr;
    impl->destroy = nullptr;
    impl->resize = nullptr;
    impl->acquire = nullptr;
    impl->present = nullptr;
    impl->upload = nullptr;
    impl->setRegions = nullptr;
    impl->setSharedSources = nullptr;
    impl->lastError = nullptr;
    impl->lastRegionError.clear();
    impl->gpuInterop = false;
    if (impl->module)
    {
        FreeLibrary(impl->module);
    }
    impl->module = nullptr;
#endif
}

bool CompositionPresenter::available() const
{
    return impl && impl->ready;
}

bool CompositionPresenter::gpu_interop() const
{
    return available() && impl->gpuInterop;
}

std::uint32_t CompositionPresenter::buffer_count() const
{
    return impl ? static_cast<std::uint32_t>(impl->images.size()) : 0u;
}

vk::Image CompositionPresenter::image(std::uint32_t index) const
{
    if (!available() || index >= impl->images.size())
    {
        return {};
    }
    return impl->images[index].image;
}

vk::DeviceMemory CompositionPresenter::memory(
    std::uint32_t index) const
{
    if (!available() || index >= impl->images.size())
    {
        return {};
    }
    return impl->images[index].memory;
}

bool CompositionPresenter::first_use(std::uint32_t index) const
{
    return available() && index < impl->images.size() &&
        impl->images[index].firstUse;
}

void CompositionPresenter::mark_used(std::uint32_t index)
{
    if (available() && index < impl->images.size())
    {
        impl->images[index].firstUse = false;
    }
}

bool CompositionPresenter::acquire(std::uint32_t index)
{
#if defined(_WIN32)
    return available() && index < impl->images.size() &&
        impl->acquire(impl->bridge, index) != 0u;
#else
    (void)index;
    return false;
#endif
}

CompositionPresenter::PresentResult CompositionPresenter::present(
    std::uint32_t index,
    bool synchronize,
    glm::uvec4 contentRect,
    glm::uvec4 damageRect)
{
#if defined(_WIN32)
    if (!available() || index >= impl->images.size())
    {
        return PresentResult::eFailed;
    }
    VibranceCompositionPresentInfo presentInfo = {};
    presentInfo.flags = synchronize ?
        VIBRANCE_COMPOSITION_PRESENT_SYNCHRONIZE : 0u;
    presentInfo.contentX = contentRect.x;
    presentInfo.contentY = contentRect.y;
    presentInfo.contentWidth = contentRect.z;
    presentInfo.contentHeight = contentRect.w;
    presentInfo.damageX = damageRect.x;
    presentInfo.damageY = damageRect.y;
    presentInfo.damageWidth = damageRect.z;
    presentInfo.damageHeight = damageRect.w;
    switch (impl->present(impl->bridge, index, &presentInfo))
    {
        case VIBRANCE_COMPOSITION_PRESENTED:
            impl->lastPresentError.clear();
            return PresentResult::ePresented;
        case VIBRANCE_COMPOSITION_PRESENT_DEFERRED:
            return PresentResult::eDeferred;
        default:
        {
            const char* detail = impl->lastError ? impl->lastError() : nullptr;
            const std::string message = detail && detail[0] != '\0' ?
                detail : "unknown Windows Composition presentation error";
            if (message != impl->lastPresentError)
            {
                Logger::fetch_logger()->warning(
                    std::string("Windows Composition present detail: ") +
                    message);
                impl->lastPresentError = message;
            }
            return PresentResult::eFailed;
        }
    }
#else
    (void)index;
    (void)synchronize;
    (void)contentRect;
    (void)damageRect;
    return PresentResult::eFailed;
#endif
}

bool CompositionPresenter::upload(
    std::uint32_t index,
    const void* rgba,
    std::uint32_t width,
    std::uint32_t height,
    std::uint32_t rowPitch,
    glm::uvec4 sourceDamageRect)
{
#if defined(_WIN32)
    if (!available() || impl->gpuInterop || index >= impl->images.size() ||
        !impl->upload)
    {
        return false;
    }
    VibranceCompositionUploadInfo uploadInfo = {};
    uploadInfo.pixels = rgba;
    uploadInfo.width = width;
    uploadInfo.height = height;
    uploadInfo.rowPitch = rowPitch;
    uploadInfo.damageX = sourceDamageRect.x;
    uploadInfo.damageY = sourceDamageRect.y;
    uploadInfo.damageWidth = sourceDamageRect.z;
    uploadInfo.damageHeight = sourceDamageRect.w;
    if (impl->upload(impl->bridge, index, &uploadInfo) != 0u)
    {
        return true;
    }
    const char* detail = impl->lastError ? impl->lastError() : nullptr;
    if (detail && detail[0] != '\0')
    {
        Logger::fetch_logger()->warning(
            std::string("Windows Composition upload detail: ") + detail);
    }
    return false;
#else
    (void)index;
    (void)rgba;
    (void)width;
    (void)height;
    (void)rowPitch;
    (void)sourceDamageRect;
    return false;
#endif
}

bool CompositionPresenter::set_regions(
    const std::vector<SystemBackdropRegion>& regions)
{
#if !defined(_WIN32)
    (void)regions;
    return false;
#else
    if (!available())
    {
        return false;
    }
    std::vector<VibranceCompositionRegion> nativeRegions;
    nativeRegions.reserve(regions.size());
    for (const SystemBackdropRegion& region : regions)
    {
        if ((region.material != GlassMaterial::eSystemGlass &&
             region.material != GlassMaterial::eLiquid) ||
            region.width <= 0.0f || region.height <= 0.0f)
        {
            continue;
        }
        VibranceCompositionRegion native = {};
        native.identity = region.identity;
        native.material = static_cast<std::uint32_t>(region.material);
        native.liquidBackend = static_cast<std::uint32_t>(region.liquidBackend);
        native.provider = static_cast<std::uint32_t>(region.provider);
        native.shape = static_cast<std::uint32_t>(region.shape);
        native.x = region.x;
        native.y = region.y;
        native.width = region.width;
        native.height = region.height;
        native.cornerRadius = region.cornerRadius;
        native.topLeftRadius = region.topLeftRadius;
        native.topRightRadius = region.topRightRadius;
        native.bottomRightRadius = region.bottomRightRadius;
        native.bottomLeftRadius = region.bottomLeftRadius;
        native.squircleAmount = region.squircleAmount;
        native.squirclePower = region.squirclePower;
        native.notchAmount = region.notchAmount;
        native.notchDepth = region.notchDepth;
        native.liquidRefraction = region.liquidRefraction;
        native.liquidBlur = region.liquidBlur;
        native.liquidRim = region.liquidRim;
        native.liquidDispersion = region.liquidDispersion;
        native.liquidTintRed = region.liquidTint.red;
        native.liquidTintGreen = region.liquidTint.green;
        native.liquidTintBlue = region.liquidTint.blue;
        native.liquidTintAlpha = region.liquidTint.alpha;
        static_assert(sizeof(SystemBackdropRegion::Contour) ==
            sizeof(VibranceCompositionContour));
        native.contourCount = std::min(region.contourCount, 3u);
        native.hasExclusion = region.hasExclusion ? 1u : 0u;
        const auto capByte = [](float value) { return static_cast<std::uint32_t>(
            std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
        native.paintCapGradient = region.paintCapGradient ? (1u |
            (capByte(region.capColour[0]) << 8u) | (capByte(region.capColour[1]) << 16u) |
            (capByte(region.capColour[2]) << 24u)) : 0u;
        if (region.liquidPreserveBackdropColour) native.paintCapGradient |= 2u;
        if (region.contentCapGradient) native.paintCapGradient |= 4u;
        native.flags = (region.clipRawBackdropToShape ? 1u : 0u) |
            (region.liquidRimAnimated ? 0u : 2u);
        std::copy(region.capGradient.begin(), region.capGradient.end(), native.capGradient);


        std::memcpy(native.contours, region.contours.data(), sizeof(native.contours));
        std::memcpy(&native.exclusion, &region.exclusion, sizeof(native.exclusion));
        std::copy(region.viewportRect.begin(), region.viewportRect.end(), native.viewportRect);
        std::copy(region.viewportFade.begin(), region.viewportFade.end(), native.viewportFade);
        native.verticalStart = region.verticalStart;
        native.opacity = region.opacity;
        native.blurRadius = region.blurRadius;
        native.saturation = region.saturation;
        native.tintRed = region.tint.red;
        native.tintGreen = region.tint.green;
        native.tintBlue = region.tint.blue;
        native.tintAlpha = region.tint.alpha;
        nativeRegions.push_back(native);
    }
    const bool applied = impl->setRegions(
        impl->bridge,
        nativeRegions.empty() ? nullptr : nativeRegions.data(),
        static_cast<std::uint32_t>(nativeRegions.size())) != 0u;
    if (applied)
    {
        impl->lastRegionError.clear();
        return true;
    }
    const char* detail = impl->lastError ? impl->lastError() : nullptr;
    const std::string message = detail && detail[0] != '\0'
        ? std::string(detail)
        : std::string("unknown Windows Composition error");
    if (message != impl->lastRegionError)
    {
        Logger::fetch_logger()->warning(
            std::string("Windows Composition backdrop detail: ") + message);
        impl->lastRegionError = message;
    }
    return false;
#endif
}

#endif
