// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#define VULKAN_HPP_NO_EXCEPTIONS
#include <vulkan/vulkan.hpp>
#include <deque>
#include <functional>
#include <vector>
#include <vibranceUI/renderer/common/present_mode.h>

struct SurfaceDetails
{

    bool valid = false;

    vk::SurfaceCapabilitiesKHR capabilities;

    std::vector<vk::SurfaceFormatKHR> formats;

    std::vector<vk::PresentModeKHR> presentModes;
};

class Swapchain
{
    public:


    void destroy(vk::Device logicalDevice);
    bool configure_surface(vk::PhysicalDevice physicalDevice, vk::SurfaceKHR surface,
        uint32_t width, uint32_t height, bool transparent);

    void build(
        vk::Device logicalDevice,
        vk::PhysicalDevice physicalDevice,
        vk::SurfaceKHR surface,
        uint32_t width,
        uint32_t height,
        bool transparent
    );

    void rebuild(
        vk::Device logicalDevice,
        vk::PhysicalDevice physicalDevice,
        vk::SurfaceKHR surface,
        uint32_t width,
        uint32_t height,
        bool transparent
    );

    uint32_t imageCount;

    vk::SwapchainKHR chain;

    vk::SurfaceFormatKHR format;

    vk::CompositeAlphaFlagBitsKHR compositeAlpha = vk::CompositeAlphaFlagBitsKHR::eOpaque;
    bool x11PremultipliedAlpha = false;

    RendererPresentMode presentModePreference = RendererPresentMode::eAuto;

    RendererPresentMode activePresentMode = RendererPresentMode::eAuto;

    std::vector<RendererPresentMode> supportedPresentModes;

    vk::Extent2D extent;

    std::vector<vk::Image> images;

    std::vector<vk::ImageView> imageViews;

    std::vector<vk::Semaphore> presentationSemaphores;

    bool outdated = false;

    private:
    std::deque<std::function<void(vk::Device)>> deletionQueue;

    SurfaceDetails query_surface_support(vk::PhysicalDevice physicalDevice, vk::SurfaceKHR surface);
    void configure_surface(const SurfaceDetails& support, uint32_t width, uint32_t height, bool transparent);

    vk::Extent2D choose_extent(uint32_t width, uint32_t height, vk::SurfaceCapabilitiesKHR capabilities);

    vk::PresentModeKHR choose_present_mode(const std::vector<vk::PresentModeKHR>& presentModes) const;

    vk::SurfaceFormatKHR choose_surface_format(
        const std::vector<vk::SurfaceFormatKHR>& formats);
};
