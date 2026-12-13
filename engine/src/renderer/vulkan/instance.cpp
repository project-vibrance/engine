// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/renderer/vulkan/instance.h>
#include <vibranceUI/core/logger.h>
#include <sstream>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include "vulkan_api_policy.h"

#if defined(_WIN32) || (defined(__unix__) && !defined(__APPLE__))
#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <tuple>

namespace
{
    using InstanceKey = std::tuple<std::string, uint32_t, bool, std::vector<std::string>>;
    std::mutex sharedInstancesMutex;
    std::map<InstanceKey, std::weak_ptr<vk::UniqueInstance>> sharedInstances;

    vk::Instance acquire_shared_instance(
        const vk::InstanceCreateInfo& createInfo,
        const std::vector<const char*>& enabledExtensions,
        uint32_t version,
        std::deque<std::function<void(vk::Instance)>>& deletionQueue)
    {
        std::vector<std::string> extensions(enabledExtensions.begin(), enabledExtensions.end());
        std::sort(extensions.begin(), extensions.end());
#ifdef _WIN32
        const char* name = createInfo.pApplicationInfo->pApplicationName;
#else
        const char* name = "";
#endif
        InstanceKey key(name ? name : "", version, createInfo.enabledLayerCount != 0, std::move(extensions));

        std::lock_guard lock(sharedInstancesMutex);
        std::erase_if(sharedInstances, [](const auto& entry) { return entry.second.expired(); });
        auto& entry = sharedInstances[std::move(key)];
        auto shared = entry.lock();
        if (!shared)
        {
            auto attempt = vk::createInstanceUnique(createInfo);
            if (attempt.result != vk::Result::eSuccess)
            {
                return nullptr;
            }
            shared = std::make_shared<vk::UniqueInstance>(std::move(attempt.value));
            entry = shared;
        }

        const auto instance = shared->get();
        deletionQueue.emplace_back([shared = std::move(shared)](vk::Instance) mutable {
            std::lock_guard lock(sharedInstancesMutex);
            shared.reset();
        });
        return instance;
    }
}
#endif

bool supported_by_instance(const char* const* extensionNames, uint32_t extensionCount, const char* const* layerNames, uint32_t layerCount)
{

    Logger* logger = Logger::fetch_logger();
    std::stringstream lineBuilder;

    std::vector<vk::ExtensionProperties> supportedExtensions = vk::enumerateInstanceExtensionProperties().value;

    logger->vulkan("Instance supports the following extensions:");
    logger->print_extensions(supportedExtensions);

    bool found;

    for (uint32_t i = 0; i < extensionCount; i++)
    {
        const char* extension = extensionNames[i];
        found = false;

        for (vk::ExtensionProperties supportedExtension : supportedExtensions)
        {
            if (strcmp(extension, supportedExtension.extensionName) == 0)
            {
                found = true;
                lineBuilder << "Extension \"" << extension << "\" is supported by the system.";
                
                logger->vulkan(lineBuilder.str());
                lineBuilder.str("");

                break;
            }
        }

        if (!found)
        {
            lineBuilder << "Extension \"" << extension << "\" is NOT supported by the system.";

            logger->vulkan(LogLevel::eError, lineBuilder.str());
            lineBuilder.str("");

            return false;
        }
    }

    std::vector<vk::LayerProperties> supportedLayers = vk::enumerateInstanceLayerProperties().value;

    logger->vulkan("Instance supports the following layers:");
    logger->print_layers(supportedLayers);

    for (uint32_t i = 0; i < layerCount; i++)
    {
        const char* layer = layerNames[i];
        found = false;

        for (vk::LayerProperties supportedLayer : supportedLayers)
        {
            if (strcmp(layer, supportedLayer.layerName) == 0)
            {
                found = true;
                lineBuilder << "Layer \"" << layer << "\" is supported by the system.";
                
                logger->vulkan(lineBuilder.str());
                lineBuilder.str("");

                break;
            }
        }

        if (!found)
        {
            lineBuilder << "Layer \"" << layer << "\" is NOT supported by the system.";

            logger->vulkan(LogLevel::eError, lineBuilder.str());
            lineBuilder.str("");

            return false;
        }
    }
    
    return true;
}

vk::Instance make_instance(
    const char* applicationName,
    uint32_t requestedExtensionCount,
    const char* const* requestedExtensions,
    std::deque<std::function<void(vk::Instance)>>& deletionQueue,
    uint32_t* negotiatedApiVersion
)
{
    Logger* logger = Logger::fetch_logger();
    if (negotiatedApiVersion) *negotiatedApiVersion = 0u;
    
    logger->vulkan("Creating an instance...");

    const auto loaderVersion = vk::enumerateInstanceVersion();
    if (loaderVersion.result != vk::Result::eSuccess)
    {
        logger->error("Could not query the Vulkan loader version.");
        return nullptr;
    }
    logger->report_version_number(loaderVersion.value);
    uint32_t version = vibrance::vulkan::negotiated_instance_api_version(loaderVersion.value);
    if (!version)
    {
        logger->error("The Vulkan loader does not support the renderer's minimum Vulkan 1.2 API.");
        return nullptr;
    }
    const char* forceVulkan12 = std::getenv("VIBRANCE_FORCE_VULKAN_12");
    if (forceVulkan12 && std::strcmp(forceVulkan12, "1") == 0)
    {


        version = vk::ApiVersion12;
        logger->info("Vulkan 1.2 renderer compatibility was forced for diagnostics.");
    }

    vk::ApplicationInfo appInfo = vk::ApplicationInfo(applicationName, version, "vibranceUI", version, version);

    std::vector<const char*> enabledExtensions;
    enabledExtensions.reserve(requestedExtensionCount + 2);
    for (uint32_t i = 0; i < requestedExtensionCount; ++i)
    {
        enabledExtensions.push_back(requestedExtensions[i]);
    }

    std::vector<vk::ExtensionProperties> supportedExtensions = vk::enumerateInstanceExtensionProperties().value;
    auto supportsExtension = [&](const char* extensionName) {
        for (const vk::ExtensionProperties& extension : supportedExtensions)
        {
            if (strcmp(extensionName, extension.extensionName) == 0)
            {
                return true;
            }
        }
        return false;
    };
    auto isEnabledExtension = [&](const char* extensionName) {
        for (const char* enabledExtension : enabledExtensions)
        {
            if (strcmp(extensionName, enabledExtension) == 0)
            {
                return true;
            }
        }
        return false;
    };

#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
    bool enablePortabilityEnumeration = false;

    if (supportsExtension(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
    {
        if (!isEnabledExtension(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME))
        {
            enabledExtensions.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        }
        enablePortabilityEnumeration = true;
    }
#endif

    if (logger->is_vulkan_validation_enabled()) enabledExtensions.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);

    logger->vulkan("Application requests the following Vulkan instance extensions:");
    logger->print_list(enabledExtensions.data(), static_cast<uint32_t>(enabledExtensions.size()));


    std::vector<const char*> enabledLayers;
    if (logger->is_vulkan_validation_enabled()) enabledLayers.push_back("VK_LAYER_KHRONOS_validation");
    
    logger->vulkan("Application requests the following Vulkan layers:");
    logger->print_list(enabledLayers.data(), static_cast<uint32_t>(enabledLayers.size()));

    if (!supported_by_instance(
        enabledExtensions.data(), static_cast<uint32_t>(enabledExtensions.size()),
        enabledLayers.data(), static_cast<uint32_t>(enabledLayers.size())
    )) return nullptr;

    vk::InstanceCreateFlags createFlags;
#ifdef VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME
    if (enablePortabilityEnumeration)
    {
        createFlags |= vk::InstanceCreateFlagBits::eEnumeratePortabilityKHR;
    }
#endif

    vk::InstanceCreateInfo createInfo = vk::InstanceCreateInfo(
        createFlags, &appInfo,
        static_cast<uint32_t>(enabledLayers.size()), enabledLayers.data(),
        static_cast<uint32_t>(enabledExtensions.size()), enabledExtensions.data()
    );

#if defined(_WIN32) || (defined(__unix__) && !defined(__APPLE__))
    if (isEnabledExtension("VK_KHR_win32_surface") || isEnabledExtension("VK_KHR_wayland_surface"))
    {
        const auto instance = acquire_shared_instance(createInfo, enabledExtensions, version, deletionQueue);
        if (!instance)
        {
            logger->vulkan(LogLevel::eError, "Unable to create instance.");
            return nullptr;
        }
        if (negotiatedApiVersion) *negotiatedApiVersion = version;
        return instance;
    }
#endif

    vk::ResultValue<vk::Instance> instanceAttempt = vk::createInstance(createInfo);
    if (instanceAttempt.result != vk::Result::eSuccess)
    {
        logger->vulkan(LogLevel::eError, "Unable to create instance.");
        return nullptr;
    }

    vk::Instance instance = instanceAttempt.value;
    if (negotiatedApiVersion) *negotiatedApiVersion = version;

    deletionQueue.push_back([logger](vk::Instance instance){
        instance.destroy();
        logger->vulkan("Destroyed instance successfully.");
    });

    return instance;
}
