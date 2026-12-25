// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/renderer/renderer.h>
#include <vibranceUI/renderer/vulkan/device.h>
#include <vibranceUI/renderer/vulkan/shader.h>
#include <vibranceUI/renderer/vulkan/command.h>
#include <vibranceUI/renderer/vulkan/descriptors.h>
#include <vibranceUI/core/logger.h>
#include <vibranceUI/renderer/vulkan/instance.h>
#include <vibranceUI/renderer/vulkan/frame.h>
#include <vibranceUI/renderer/vulkan/swapchain.h>
#include <vibranceUI/factories/mesh_factory.h>
#include <vibranceUI/ui/text.h>
#include <vibranceUI/ui/layout_direction.h>
#include "../../platform/composition_presenter.h"
#include "pipeline_cache.h"
#include "vulkan_api_policy.h"
#include "media_pipeline_policy.h"
#include "composition_readback.h"
#include "composition_frame_delivery.h"
#include "../common/media_prepared_upload.h"
#include "../common/renderer_backend.h"
#include "../common/backdrop_regions.h"
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
#include "x11_window_shape.h"
#endif
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
#include "../../platform/unix/desktop_backdrop.h"
#endif
#if defined(_WIN32) || defined(VIBRANCE_HAS_X11_WINDOW_SHAPE) || defined(VIBRANCE_HAS_DESKTOP_BACKDROP)
#include <vibranceUI/glfw/window.h>
#endif
#if defined(_WIN32)
#include "../../platform/win32/composition_bridge_abi.h"
#endif
#include <sstream>
#include <string_view>
#include <deque>
#include <functional>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vma/vk_mem_alloc.h>
#include <filesystem>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <thread>
#include <tuple>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#ifndef CREATE_WAITABLE_TIMER_HIGH_RESOLUTION
#define CREATE_WAITABLE_TIMER_HIGH_RESOLUTION 0x00000002
#endif
#endif

#if defined(__APPLE__)
#include <mach/mach_time.h>
#elif !defined(_WIN32) && (defined(__unix__) || defined(__linux__))
#include <cerrno>
#include <ctime>
#endif

using namespace vibrance::renderer;

namespace
{
	struct VulkanDeviceResources
	{
		vk::Device device;
		VmaAllocator allocator = nullptr;
		std::recursive_mutex queueMutex;
		std::deque<std::function<void(vk::Device)>> deletionQueue;
		std::unique_ptr<vibrance::vulkan::PipelineCache> pipelineCache;
		std::unordered_map<DescriptorScope, vk::DescriptorSetLayout> descriptorLayouts;
		std::unordered_map<PipelineType, vk::PipelineLayout> pipelineLayouts;
		std::unordered_map<PipelineType, vk::Pipeline> windowPipelines;

		~VulkanDeviceResources()
		{
			pipelineCache.reset();
			if (allocator) vmaDestroyAllocator(allocator);
			while (!deletionQueue.empty())
			{
				deletionQueue.back()(device);
				deletionQueue.pop_back();
			}
		}
	};

	std::shared_ptr<VulkanDeviceResources> make_device_resources(vk::Instance instance,
		vk::PhysicalDevice physicalDevice, vk::SurfaceKHR surface, bool compositionInterop,
		uint32_t instanceApiVersion, uint32_t deviceApiVersion)
	{
		auto resources = std::make_shared<VulkanDeviceResources>();
		resources->device = create_logical_device(physicalDevice, surface, resources->deletionQueue,
			compositionInterop, instanceApiVersion);
		if (!resources->device) return {};

		VmaVulkanFunctions functions {};
		functions.vkGetInstanceProcAddr = vkGetInstanceProcAddr;
		functions.vkGetDeviceProcAddr = vkGetDeviceProcAddr;
		VmaAllocatorCreateInfo allocatorInfo {};
		allocatorInfo.pVulkanFunctions = &functions;
		allocatorInfo.device = resources->device;
		allocatorInfo.instance = instance;
		allocatorInfo.physicalDevice = physicalDevice;
		allocatorInfo.vulkanApiVersion = deviceApiVersion;
		allocatorInfo.preferredLargeHeapBlockSize = 4ull * 1024ull * 1024ull;
		const auto result = vmaCreateAllocator(&allocatorInfo, &resources->allocator);
		if (result == VK_SUCCESS && resources->allocator) return resources;
		Logger::fetch_logger()->error("Renderer initialisation could not create its graphics allocator: " +
			vk::to_string(static_cast<vk::Result>(result)));
		return {};
	}

#if defined(_WIN32)
	std::shared_ptr<VulkanDeviceResources> acquire_glfw_device(vk::Instance instance,
		vk::PhysicalDevice physicalDevice, vk::SurfaceKHR surface, uint32_t queueFamily,
		bool compositionInterop, uint32_t instanceApiVersion, uint32_t deviceApiVersion)
	{
		using Key = std::tuple<VkInstance, VkPhysicalDevice, uint32_t, bool, uint32_t, bool>;
		static std::mutex mutex;
		static std::map<Key, std::weak_ptr<VulkanDeviceResources>> devices;
		const Key key { instance, physicalDevice, queueFamily, compositionInterop, deviceApiVersion,
			Logger::fetch_logger()->is_vulkan_validation_enabled() };
		const std::lock_guard lock(mutex);
		std::erase_if(devices, [](const auto& entry) { return entry.second.expired(); });
		auto& entry = devices[key];
		if (auto existing = entry.lock())
		{
			Logger::fetch_logger()->info("Reusing the Vulkan device for this window.");
			return existing;
		}
		auto resources = make_device_resources(instance, physicalDevice, surface,
			compositionInterop, instanceApiVersion, deviceApiVersion);
		entry = resources;
		return resources;
	}
#endif

	constexpr uint32_t kCompositionBufferCount = 2u;
	constexpr uint64_t kGpuTimestampSampleInterval = 16u;

	enum class RendererCpuPhase : std::size_t
	{
		eRetainedCheck,
		eCadenceCheck,
		eRedrawCheck,
		eGlyphScan,
		eCommandRecording,
		eBackdropGeometry,
		eInteropAcquire,
		eSurfaceAcquire,
		eQueueSubmit,
		eFenceWait,
        eHostUpload,
		eBackdropApply,
		ePresent,
		eCount
	};

	struct RendererCpuWallTiming
	{
		uint64_t samples = 0u;
		double totalMilliseconds = 0.0;
		double maxMilliseconds = 0.0;
	};

	class RendererCpuTimingScope
	{
	public:
		explicit RendererCpuTimingScope(RendererCpuWallTiming* timing) : timing_(timing)
		{

			if (timing_)
			{
				start_ = std::chrono::steady_clock::now();
			}
		}

		~RendererCpuTimingScope()
		{
			if (timing_)
			{
				const double milliseconds = std::chrono::duration<double, std::milli>(
					std::chrono::steady_clock::now() - start_).count();
				++timing_->samples;
				timing_->totalMilliseconds += milliseconds;
				timing_->maxMilliseconds = std::max(timing_->maxMilliseconds, milliseconds);
			}
		}

		RendererCpuTimingScope(const RendererCpuTimingScope&) = delete;
		RendererCpuTimingScope& operator=(const RendererCpuTimingScope&) = delete;

	private:
		RendererCpuWallTiming* timing_ = nullptr;
		std::chrono::steady_clock::time_point start_ {};
	};





	vk::Extent2D hosted_3d_extent(
		vk::Extent2D renderExtent,
		Renderer2DScene& scene,
		bool* hasModels = nullptr)
	{
		const bool present = !scene.registry().view<Model3DComponent>().empty();
		if (hasModels) *hasModels = present;
		return present ? renderExtent : vk::Extent2D { 1u, 1u };
	}


#if defined(_WIN32)
	void restore_native_window_redirection(
		void* nativeWindowHandle,
		bool transparentFramebuffer)
	{
		if (!nativeWindowHandle || !transparentFramebuffer)
		{
			return;
		}
		HWND window = static_cast<HWND>(nativeWindowHandle);
		SetLastError(ERROR_SUCCESS);
		const LONG_PTR extendedStyle = GetWindowLongPtrW(window, GWL_EXSTYLE);
		if (extendedStyle == 0 && GetLastError() != ERROR_SUCCESS)
		{
			return;
		}
		if ((extendedStyle & WS_EX_NOREDIRECTIONBITMAP) == 0)
		{
			return;
		}
		(void)SetWindowLongPtrW(
			window,
			GWL_EXSTYLE,
			extendedStyle &
				~static_cast<LONG_PTR>(WS_EX_NOREDIRECTIONBITMAP));
		(void)SetWindowPos(
			window,
			nullptr,
			0,
			0,
			0,
			0,
			SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
				SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}
#endif

	constexpr uint32_t kMaxModel3DMaterialSets = 2048;
	constexpr uint32_t kMaxMedia2DTextures = 2048;

	struct RetainedDamageTracker
	{
		std::vector<glm::uvec4> pendingRects;

		void clear()
		{
			pendingRects.clear();
		}

		void reset(uint32_t bufferCount, glm::uvec4 initialDamage = glm::uvec4(0u))
		{
			pendingRects.assign(bufferCount, initialDamage);
		}

		void ensure_buffer_count(uint32_t bufferCount, glm::uvec4 fullDamage)
		{
			if (pendingRects.size() != bufferCount)
			{


				reset(bufferCount, fullDamage);
			}
		}

		glm::uvec4 pending_for(uint32_t bufferIndex) const
		{
			return bufferIndex < pendingRects.size() ?
				pendingRects[bufferIndex] : glm::uvec4(0u);
		}

		bool has_pending() const
		{
			return std::any_of(
				pendingRects.begin(),
				pendingRects.end(),
				[](const glm::uvec4& rect) {
					return rect.z > 0u && rect.w > 0u;
				});
		}

		void commit(uint32_t renderedBufferIndex, glm::uvec4 sceneDamage)
		{
			for (glm::uvec4& pendingDamage : pendingRects)
			{
				pendingDamage = union_rect(pendingDamage, sceneDamage);
			}
			if (renderedBufferIndex < pendingRects.size())
			{
				pendingRects[renderedBufferIndex] = glm::uvec4(0u);
			}
		}

	private:
		static glm::uvec4 union_rect(glm::uvec4 left, glm::uvec4 right)
		{
			if (left.z == 0u || left.w == 0u)
			{
				return right;
			}
			if (right.z == 0u || right.w == 0u)
			{
				return left;
			}
			const uint32_t x = std::min(left.x, right.x);
			const uint32_t y = std::min(left.y, right.y);
			const uint32_t rightEdge = std::max(left.x + left.z, right.x + right.z);
			const uint32_t bottomEdge = std::max(left.y + left.w, right.y + right.w);
			return { x, y, rightEdge - x, bottomEdge - y };
		}
	};

	std::string resource_file_cache_version(const std::filesystem::path& path)
	{
		std::error_code error;
		const std::uintmax_t size = std::filesystem::file_size(path, error);
		const std::uintmax_t safeSize = error ? 0u : size;
		error.clear();
		const auto writeTime = std::filesystem::last_write_time(path, error);



		const std::int64_t writeTicks = error
			? 0
			: static_cast<std::int64_t>(writeTime.time_since_epoch().count());
		return std::to_string(safeSize) + "@" + std::to_string(writeTicks);
	}

	vk::Extent2D choose_render_extent(uint32_t width, uint32_t height, uint32_t maxRenderPixels)
	{

		if (width == 0 || height == 0)
		{
			return { width, height };
		}

		const uint64_t pixelCount = static_cast<uint64_t>(width) * static_cast<uint64_t>(height);
		if (maxRenderPixels == 0 || pixelCount <= static_cast<uint64_t>(maxRenderPixels))
		{
			return { width, height };
		}

		const double scale = std::sqrt(static_cast<double>(maxRenderPixels) / static_cast<double>(pixelCount));
		return {
			std::max(1u, static_cast<uint32_t>(std::round(static_cast<double>(width) * scale))),
			std::max(1u, static_cast<uint32_t>(std::round(static_cast<double>(height) * scale)))
		};
	}


#ifdef _WIN32
	uint32_t monitor_refresh_rate(void* nativeWindowHandle) noexcept
	{
		const HWND window = static_cast<HWND>(nativeWindowHandle);
		const HMONITOR monitor = window ?
			MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST) : nullptr;
		MONITORINFOEXW monitorInfo {};
		monitorInfo.cbSize = sizeof(monitorInfo);
		DEVMODEW displayMode {};
		displayMode.dmSize = sizeof(displayMode);
		if (monitor &&
			GetMonitorInfoW(monitor, &monitorInfo) &&
			EnumDisplaySettingsW(
				monitorInfo.szDevice,
				ENUM_CURRENT_SETTINGS,
				&displayMode) &&
			displayMode.dmDisplayFrequency >= 30u)
		{
			return std::clamp<uint32_t>(
				displayMode.dmDisplayFrequency,
				30u,
				360u);
		}
		return 60u;
	}

	struct WindowsFrameTimerResolution
	{
		using TimePeriodFn = UINT(WINAPI*)(UINT);

		HMODULE winmm = nullptr;
		TimePeriodFn timeEndPeriod = nullptr;
		bool active = false;

		WindowsFrameTimerResolution()
			: winmm(LoadLibraryA("winmm.dll"))
		{
			if (!winmm)
			{
				return;
			}

			const auto timeBeginPeriod = reinterpret_cast<TimePeriodFn>(GetProcAddress(winmm, "timeBeginPeriod"));
			timeEndPeriod = reinterpret_cast<TimePeriodFn>(GetProcAddress(winmm, "timeEndPeriod"));
			active = timeBeginPeriod && timeEndPeriod && timeBeginPeriod(1u) == 0u;
		}

		~WindowsFrameTimerResolution()
		{
			if (active && timeEndPeriod)
			{
				timeEndPeriod(1u);
			}
			if (winmm)
			{
				FreeLibrary(winmm);
			}
		}
	};

	struct WindowsFrameWaitTimer
	{
		HANDLE timer = nullptr;

		WindowsFrameWaitTimer()
			: timer(CreateWaitableTimerExW(
				nullptr,
				nullptr,
				CREATE_WAITABLE_TIMER_HIGH_RESOLUTION,
				TIMER_ALL_ACCESS))
		{
			if (!timer)
			{
				timer = CreateWaitableTimerW(nullptr, FALSE, nullptr);
			}
		}

		~WindowsFrameWaitTimer()
		{
			if (timer)
			{
				CloseHandle(timer);
			}
		}

		bool wait_until(std::chrono::steady_clock::time_point deadline)
		{
			if (!timer)
			{
				return false;
			}

			const auto now = std::chrono::steady_clock::now();
			if (now >= deadline)
			{
				return true;
			}

			const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count();
			LARGE_INTEGER dueTime = {};
			dueTime.QuadPart = -std::max<long long>(1ll, remaining / 100ll);
			if (!SetWaitableTimer(timer, &dueTime, 0, nullptr, nullptr, FALSE))
			{
				return false;
			}
			WaitForSingleObject(timer, INFINITE);
			return true;
		}
	};

	void ensure_frame_timer_resolution()
	{
		static WindowsFrameTimerResolution timerResolution;
		(void)timerResolution;
	}

	bool wait_with_high_resolution_timer(std::chrono::steady_clock::time_point deadline)
	{
		static WindowsFrameWaitTimer timer;
		return timer.wait_until(deadline);
	}
#elif defined(__APPLE__)
	void ensure_frame_timer_resolution()
	{
	}

	bool wait_with_high_resolution_timer(std::chrono::steady_clock::time_point deadline)
	{
		const auto now = std::chrono::steady_clock::now();
		if (now >= deadline)
		{
			return true;
		}

		static mach_timebase_info_data_t timebase = [] {
			mach_timebase_info_data_t info {};
			mach_timebase_info(&info);
			return info;
		}();
		const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count();
		const uint64_t ticks = static_cast<uint64_t>(
			std::max<long long>(1ll, remaining) * static_cast<long double>(timebase.denom) /
			static_cast<long double>(timebase.numer));
		mach_wait_until(mach_absolute_time() + ticks);
		return true;
	}
#elif defined(__unix__) || defined(__linux__)
	void ensure_frame_timer_resolution()
	{
	}

	bool wait_with_high_resolution_timer(std::chrono::steady_clock::time_point deadline)
	{
		const auto now = std::chrono::steady_clock::now();
		if (now >= deadline)
		{
			return true;
		}

		const auto remaining = std::chrono::duration_cast<std::chrono::nanoseconds>(deadline - now).count();
		timespec request {};
		request.tv_sec = static_cast<time_t>(remaining / 1000000000ll);
		request.tv_nsec = static_cast<long>(remaining % 1000000000ll);
		while (nanosleep(&request, &request) == -1 && errno == EINTR)
		{
		}
		return true;
	}
#else
	void ensure_frame_timer_resolution()
	{
	}

	bool wait_with_high_resolution_timer(std::chrono::steady_clock::time_point)
	{
		return false;
	}
#endif

	void wait_for_frame_deadline(std::chrono::steady_clock::time_point deadline)
	{
		ensure_frame_timer_resolution();


		if (!wait_with_high_resolution_timer(deadline))
		{
			std::this_thread::sleep_until(deadline);
		}
	}

	const char* sample_count_name(vk::SampleCountFlagBits samples)
	{
		switch (samples)
		{
		case vk::SampleCountFlagBits::e64:
			return "64x";
		case vk::SampleCountFlagBits::e32:
			return "32x";
		case vk::SampleCountFlagBits::e16:
			return "16x";
		case vk::SampleCountFlagBits::e8:
			return "8x";
		case vk::SampleCountFlagBits::e4:
			return "4x";
		case vk::SampleCountFlagBits::e2:
			return "2x";
		case vk::SampleCountFlagBits::e1:
		default:
			return "1x";
		}
	}

	vk::SampleCountFlagBits choose_hosted3d_sample_count(
		vk::PhysicalDevice physicalDevice,
		uint32_t requestedSamples)
	{

		if (!physicalDevice || requestedSamples <= 1)
		{
			return vk::SampleCountFlagBits::e1;
		}

		const vk::PhysicalDeviceProperties properties = physicalDevice.getProperties();
		const vk::SampleCountFlags supportedSamples =
			properties.limits.framebufferColorSampleCounts &
			properties.limits.framebufferDepthSampleCounts;

		auto supports = [&](vk::SampleCountFlagBits sampleCount) {
			return static_cast<bool>(supportedSamples & sampleCount);
		};

		if (requestedSamples >= 64 && supports(vk::SampleCountFlagBits::e64))
		{
			return vk::SampleCountFlagBits::e64;
		}
		if (requestedSamples >= 32 && supports(vk::SampleCountFlagBits::e32))
		{
			return vk::SampleCountFlagBits::e32;
		}
		if (requestedSamples >= 16 && supports(vk::SampleCountFlagBits::e16))
		{
			return vk::SampleCountFlagBits::e16;
		}
		if (requestedSamples >= 8 && supports(vk::SampleCountFlagBits::e8))
		{
			return vk::SampleCountFlagBits::e8;
		}
		if (requestedSamples >= 4 && supports(vk::SampleCountFlagBits::e4))
		{
			return vk::SampleCountFlagBits::e4;
		}
		if (requestedSamples >= 2 && supports(vk::SampleCountFlagBits::e2))
		{
			return vk::SampleCountFlagBits::e2;
		}
		return vk::SampleCountFlagBits::e1;
	}

	bool upload_rgba_to_images(
		VmaAllocator allocator,
		vk::CommandBuffer commandBuffer,
		vk::Queue queue,
		const std::vector<StorageImage*>& images,
		const unsigned char* rgba,
		std::size_t byteCount,
		std::string_view label)
	{

		Logger* logger = Logger::fetch_logger();
		if (images.empty() || images.front() == nullptr || rgba == nullptr)
		{
			return false;
		}

		const vk::Extent2D extent = images.front()->extent;
		const std::size_t expectedBytes =
			static_cast<std::size_t>(extent.width) * static_cast<std::size_t>(extent.height) * 4u;
		if (expectedBytes == 0u || byteCount != expectedBytes)
		{
			logger->vulkan("Skipped RGBA upload for " + std::string(label) + ": pixel buffer size does not match image extent.");
			return false;
		}

		for (const StorageImage* image : images)
		{
			if (!image ||
				image->extent.width != extent.width ||
				image->extent.height != extent.height)
			{
				return false;
			}
		}

		vk::BufferCreateInfo bufferInfo = {};
		bufferInfo.size = static_cast<vk::DeviceSize>(expectedBytes);
		bufferInfo.usage = vk::BufferUsageFlagBits::eTransferSrc;
		bufferInfo.sharingMode = vk::SharingMode::eExclusive;

		VmaAllocationCreateInfo allocationInfo = {};
		allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
			VMA_ALLOCATION_CREATE_MAPPED_BIT;
		allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;

		VkBuffer stagingBuffer = VK_NULL_HANDLE;
		VmaAllocation stagingAllocation = nullptr;
		VmaAllocationInfo stagingInfo = {};
		VkBufferCreateInfo rawBufferInfo = bufferInfo;
		if (vmaCreateBuffer(allocator, &rawBufferInfo, &allocationInfo,
			&stagingBuffer, &stagingAllocation, &stagingInfo) != VK_SUCCESS)
		{
			logger->vulkan("Failed to create RGBA staging buffer for " + std::string(label) + ".");
			return false;
		}

		std::memcpy(stagingInfo.pMappedData, rgba, expectedBytes);

		vk::Result result = commandBuffer.reset();
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to reset RGBA upload command buffer.");
			vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
			return false;
		}

		vk::CommandBufferBeginInfo beginInfo = {};
		beginInfo.flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit;
		result = commandBuffer.begin(beginInfo);
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to begin RGBA upload command buffer.");
			vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
			return false;
		}

		for (StorageImage* image : images)
		{
			transition_image_layout(commandBuffer, image->image,
				vk::ImageLayout::eGeneral, vk::ImageLayout::eTransferDstOptimal,
				vk::AccessFlagBits::eShaderRead | vk::AccessFlagBits::eShaderWrite,
				vk::AccessFlagBits::eTransferWrite,
				vk::PipelineStageFlagBits::eComputeShader,
				vk::PipelineStageFlagBits::eTransfer,
				vk::ImageAspectFlagBits::eColor, 0, image->mipLevels);

			vk::BufferImageCopy region = {};
			region.bufferOffset = 0;
			region.bufferRowLength = 0;
			region.bufferImageHeight = 0;
			region.imageSubresource.aspectMask = vk::ImageAspectFlagBits::eColor;
			region.imageSubresource.mipLevel = 0;
			region.imageSubresource.baseArrayLayer = 0;
			region.imageSubresource.layerCount = 1;
			region.imageOffset = vk::Offset3D { 0, 0, 0 };
			region.imageExtent = vk::Extent3D { image->extent.width, image->extent.height, 1 };
			commandBuffer.copyBufferToImage(stagingBuffer, image->image,
				vk::ImageLayout::eTransferDstOptimal, 1, &region);

			transition_image_layout(commandBuffer, image->image,
				vk::ImageLayout::eTransferDstOptimal, vk::ImageLayout::eGeneral,
				vk::AccessFlagBits::eTransferWrite,
				vk::AccessFlagBits::eShaderRead | vk::AccessFlagBits::eShaderWrite,
				vk::PipelineStageFlagBits::eTransfer,
				vk::PipelineStageFlagBits::eComputeShader,
				vk::ImageAspectFlagBits::eColor, 0, image->mipLevels);
		}

		result = commandBuffer.end();
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to end RGBA upload command buffer.");
			vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
			return false;
		}

		vk::SubmitInfo submitInfo = {};
		submitInfo.commandBufferCount = 1;
		submitInfo.pCommandBuffers = &commandBuffer;
		result = queue.submit(1, &submitInfo, nullptr);
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to submit RGBA upload.");
			vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
			return false;
		}

		result = queue.waitIdle();
		vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to wait for RGBA upload.");
			return false;
		}

		return true;
	}

	vk::RenderPass make_hosted3d_render_pass(
		vk::Device logicalDevice,
		vk::SampleCountFlagBits sampleCount,
		std::deque<std::function<void(vk::Device)>>& deletionQueue)
	{
		const bool usesResolveAttachment = sampleCount != vk::SampleCountFlagBits::e1;

		vk::AttachmentDescription colorAttachment = {};
		colorAttachment.format = vk::Format::eR8G8B8A8Unorm;
		colorAttachment.samples = sampleCount;
		colorAttachment.loadOp = vk::AttachmentLoadOp::eClear;
		colorAttachment.storeOp = usesResolveAttachment
			? vk::AttachmentStoreOp::eDontCare
			: vk::AttachmentStoreOp::eStore;
		colorAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		colorAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		colorAttachment.initialLayout = usesResolveAttachment
			? vk::ImageLayout::eUndefined
			: vk::ImageLayout::eColorAttachmentOptimal;
		colorAttachment.finalLayout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::AttachmentDescription depthAttachment = {};
		depthAttachment.format = vk::Format::eD32Sfloat;
		depthAttachment.samples = sampleCount;
		depthAttachment.loadOp = vk::AttachmentLoadOp::eClear;
		depthAttachment.storeOp = vk::AttachmentStoreOp::eDontCare;
		depthAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		depthAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		depthAttachment.initialLayout = vk::ImageLayout::eUndefined;
		depthAttachment.finalLayout = vk::ImageLayout::eDepthStencilAttachmentOptimal;

		vk::AttachmentDescription resolveAttachment = {};
		resolveAttachment.format = vk::Format::eR8G8B8A8Unorm;
		resolveAttachment.samples = vk::SampleCountFlagBits::e1;
		resolveAttachment.loadOp = vk::AttachmentLoadOp::eDontCare;
		resolveAttachment.storeOp = vk::AttachmentStoreOp::eStore;
		resolveAttachment.stencilLoadOp = vk::AttachmentLoadOp::eDontCare;
		resolveAttachment.stencilStoreOp = vk::AttachmentStoreOp::eDontCare;
		resolveAttachment.initialLayout = vk::ImageLayout::eColorAttachmentOptimal;
		resolveAttachment.finalLayout = vk::ImageLayout::eColorAttachmentOptimal;

		std::array<vk::AttachmentDescription, 3> attachments = {
			colorAttachment,
			depthAttachment,
			resolveAttachment
		};

		vk::AttachmentReference colorReference = {};
		colorReference.attachment = 0;
		colorReference.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::AttachmentReference depthReference = {};
		depthReference.attachment = 1;
		depthReference.layout = vk::ImageLayout::eDepthStencilAttachmentOptimal;

		vk::AttachmentReference resolveReference = {};
		resolveReference.attachment = 2;
		resolveReference.layout = vk::ImageLayout::eColorAttachmentOptimal;

		vk::SubpassDescription subpass = {};
		subpass.pipelineBindPoint = vk::PipelineBindPoint::eGraphics;
		subpass.colorAttachmentCount = 1;
		subpass.pColorAttachments = &colorReference;
		subpass.pDepthStencilAttachment = &depthReference;
		subpass.pResolveAttachments = usesResolveAttachment ? &resolveReference : nullptr;

		std::array<vk::SubpassDependency, 2> dependencies = {};
		dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[0].dstSubpass = 0;
		dependencies[0].srcStageMask =
			vk::PipelineStageFlagBits::eColorAttachmentOutput |
			vk::PipelineStageFlagBits::eEarlyFragmentTests;
		dependencies[0].dstStageMask =
			vk::PipelineStageFlagBits::eColorAttachmentOutput |
			vk::PipelineStageFlagBits::eEarlyFragmentTests;
		dependencies[0].srcAccessMask = vk::AccessFlagBits::eNone;
		dependencies[0].dstAccessMask =
			vk::AccessFlagBits::eColorAttachmentWrite |
			vk::AccessFlagBits::eDepthStencilAttachmentWrite;

		dependencies[1].srcSubpass = 0;
		dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[1].srcStageMask =
			vk::PipelineStageFlagBits::eColorAttachmentOutput |
			vk::PipelineStageFlagBits::eLateFragmentTests;
		dependencies[1].dstStageMask = vk::PipelineStageFlagBits::eComputeShader;
		dependencies[1].srcAccessMask =
			vk::AccessFlagBits::eColorAttachmentWrite |
			vk::AccessFlagBits::eDepthStencilAttachmentWrite;
		dependencies[1].dstAccessMask =
			vk::AccessFlagBits::eShaderRead |
			vk::AccessFlagBits::eShaderWrite;

		vk::RenderPassCreateInfo renderPassInfo = {};
		renderPassInfo.attachmentCount = usesResolveAttachment ? 3u : 2u;
		renderPassInfo.pAttachments = attachments.data();
		renderPassInfo.subpassCount = 1;
		renderPassInfo.pSubpasses = &subpass;
		renderPassInfo.dependencyCount = static_cast<uint32_t>(dependencies.size());
		renderPassInfo.pDependencies = dependencies.data();

		auto result = logicalDevice.createRenderPass(renderPassInfo);
		if (result.result != vk::Result::eSuccess)
		{
			Logger::fetch_logger()->vulkan("Failed to create hosted 3D render pass.");
			return nullptr;
		}

		VkRenderPass renderPassHandle = result.value;
		deletionQueue.push_back([renderPassHandle](vk::Device device) {
			device.destroyRenderPass(renderPassHandle);
		});
		return result.value;
	}

	std::mutex& live_engine_mutex()
	{
		static std::mutex mutex;
		return mutex;
	}

	std::vector<Engine*>& live_engines()
	{
		static std::vector<Engine*> engines;
		return engines;
	}

	std::string& shared_locale_value()
	{
		static std::string locale = "en_us";
		return locale;
	}

	void register_live_engine(Engine* engine)
	{
		if (!engine)
		{
			return;
		}

		std::lock_guard<std::mutex> lock(live_engine_mutex());
		std::vector<Engine*>& engines = live_engines();
		if (std::find(engines.begin(), engines.end(), engine) == engines.end())
		{
			engines.push_back(engine);
		}
	}

	void unregister_live_engine(Engine* engine)
	{
		std::lock_guard<std::mutex> lock(live_engine_mutex());
		std::vector<Engine*>& engines = live_engines();
		engines.erase(std::remove(engines.begin(), engines.end(), engine), engines.end());
	}

	std::vector<Engine*> live_engine_snapshot()
	{
		std::lock_guard<std::mutex> lock(live_engine_mutex());
		return live_engines();
	}
}

class VulkanRenderer final : public RendererBackend
{
public:
	VulkanRenderer(const EngineCreateInfo& createInfo);
	~VulkanRenderer() override;

	void draw() override;
	bool poll_pending_presentation() override;
	int update_timing(double currentTimeSeconds) override;
	bool set_present_mode(RendererPresentMode mode) override;
	RendererPresentMode present_mode_preference() const override;
	RendererPresentMode active_present_mode() const override;
	std::vector<RendererPresentMode> available_present_modes() const override;
	void set_target_frame_rate(uint32_t frameRate) override;
	uint32_t target_frame_rate() const override;
	uint32_t recommended_ui_update_rate() const override;
	void resize(uint32_t width, uint32_t height) override;
	Model3DHandle load_model_3d(const std::filesystem::path& path) override;
	Media2DHandle load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options) override;
	Media2DUploadResult upload_media_2d(const PreparedMedia2D& prepared, uint32_t maxFrameUploads) override;
	void cancel_media_2d_upload(const PreparedMedia2D& prepared) override;
	void clear_pending_media_uploads();
	void poll_retired_media_uploads();
	AudioClipHandle load_audio_clip(const std::filesystem::path& path) override;
	AudioEngine& audio() override;
	const AudioEngine& audio() const override;
	bool load_renderer2d_font(const std::filesystem::path& path) override;
	bool load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options) override;
	bool load_renderer2d_font_internal(
		const std::filesystem::path& path,
		const Renderer2DFontAtlasLoadOptions& options,
		bool explicitRequest);
	void ensure_renderer2d_scene_glyphs();
	bool load_localisation_directory(const std::filesystem::path& directory) override;
	bool load_localisation_directories(const std::vector<std::filesystem::path>& directories) override;
	bool set_locale(const std::string& locale) override;
	std::string locale() const override;
	std::string resolve_text(const Text& text) const override;
	RenderBackend render_backend() const override;
	PresentationBackend presentation_backend() const override;
	bool system_backdrop_available() const override;
	bool ready() const override;
	std::string vulkan_api_version() const override;
	void refresh_localised_texts() override;
	Localisation& localisation() override;
	const Localisation& localisation() const override;
	bool set_external_backdrop_rgba(uint32_t width, uint32_t height, const unsigned char* rgba, std::size_t byteCount) override;
	void clear_external_backdrop() override;
	bool recreate_surface();
	uint32_t render_width() const override;
	uint32_t render_height() const override;
	Renderer2DScene& renderer2d_scene() override;
	const Renderer2DScene& renderer2d_scene() const override;
	Renderer2DFontAtlas& renderer2d_font_atlas() override;
	const Renderer2DFontAtlas& renderer2d_font_atlas() const override;

private:
	Logger* logger { Logger::fetch_logger() };

	struct FontImage
	{
		VmaAllocator allocator;
		vk::Device device;
		std::deque<std::function<void(VmaAllocator)>> allocations;
		std::deque<std::function<void(vk::Device)>> views;
		std::unique_ptr<StorageImage> image;

		~FontImage()
		{
			for (auto entry = views.rbegin(); entry != views.rend(); ++entry) (*entry)(device);
			for (auto entry = allocations.rbegin(); entry != allocations.rend(); ++entry) (*entry)(allocator);
		}
	};

	bool replace_font_atlas(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options);
	void make_descriptor_sets();
	void make_pipeline_layouts();
	void make_pipelines();
	bool ensure_model_pipelines();
	bool initialise_composition_presenter();
	bool rebuild_composition_presenter(bool retainTarget = false);
	bool ensure_composition_readback(vk::Extent2D extent);
	void destroy_composition_readback();
    bool upload_software_composition(std::uint32_t bufferIndex, glm::uvec4 damage);
	std::vector<SystemBackdropRegion> collect_system_backdrop_regions(
		double renderTimeSeconds);
	void apply_system_backdrop_regions(
		const std::vector<SystemBackdropRegion>& regions);
	void publish_completed_composition_frames();
	void collect_gpu_render_timings(Frame& frame);
	RendererCpuTimingScope measure_cpu_phase(RendererCpuPhase phase)
	{
		return RendererCpuTimingScope(renderDiagnosticsEnabled ?
			&diagnosticCpuTimings[static_cast<std::size_t>(phase)] : nullptr);
	}

	uint32_t framebufferWidth = 0;
	uint32_t framebufferHeight = 0;
	uint32_t maxRenderPixels = 0;
	uint32_t requestedMsaaSamples = 4;
	RenderBackend renderBackend = RenderBackend::eVulkan;
	PresentationBackend requestedPresentationBackend = PresentationBackend::eNative;
	PresentationBackend activePresentationBackend = PresentationBackend::eNative;
	void* nativeWindowHandle = nullptr;
	vk::Extent2D outputExtent = {};
	vk::Extent2D renderExtent = {};
	bool nativeSwapchainOutdated = false;
	vk::Extent2D modelRenderExtent = {};

	std::deque<std::function<void(vk::Instance)>> instanceDeletionQueue;
	std::deque<std::function<void(vk::Device)>> deviceDeletionQueue;
	std::deque<std::function<void(VmaAllocator)>> vmaDeletionQueue;

	vk::Instance instance;
	std::uint32_t instanceApiVersion = VK_API_VERSION_1_2;
	std::uint32_t deviceApiVersion = VK_API_VERSION_1_2;
	VulkanShaderProfile shaderProfile = VulkanShaderProfile::eVulkan12;
	bool modelPipelineCreationAttempted = false;
	vk::detail::DispatchLoaderDynamic dldi;
	vk::DebugUtilsMessengerEXT debugMessenger = nullptr;
	vk::PhysicalDevice physicalDevice;
	std::shared_ptr<VulkanDeviceResources> deviceResources;
	vk::Device logicalDevice;
	VmaAllocator allocator = nullptr;
	vk::Queue graphicsQueue;
	uint32_t graphicsQueueFamilyIndex = UINT32_MAX;
	vk::SurfaceKHR surface;
	void* surfaceUserData = nullptr;
	int (*createSurface)(void* instance, void* userData, void* surfaceOut) = nullptr;
	Swapchain swapchain;
	bool rendererReady = false;
	bool transparentFramebuffer = false;
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
	std::unique_ptr<vibrance::vulkan::X11WindowShape> x11WindowShape;
#endif
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
	std::unique_ptr<vibrance::DesktopBackdrop> desktopBackdrop;
#endif
	CompositionPresenter compositionPresenter;
	bool compositionGpuInterop = false;
	vk::Buffer compositionReadbackBuffer {};
	VmaAllocation compositionReadbackAllocation = nullptr;
	void* compositionReadbackMapped = nullptr;
	vk::Extent2D compositionReadbackExtent {};
	std::vector<SystemBackdropRegion> appliedBackdropRegions;

	std::unordered_map<DescriptorScope, vk::DescriptorSetLayout> descriptorSetLayouts;
	std::unordered_map<PipelineType, vk::PipelineLayout> pipelineLayouts;
	std::unordered_map<DescriptorScope, vk::DescriptorPool> descriptorPools;
	std::vector<std::unordered_map<DescriptorScope, vk::DescriptorSet>> descriptorSets;
	std::vector<Frame> frames;
	std::unordered_map<PipelineType, vk::Pipeline> pipelines;
	vk::RenderPass hosted3DRenderPass = nullptr;
	vk::SampleCountFlagBits hosted3DSamples = vk::SampleCountFlagBits::e1;
	Renderer2DScene renderer2DScene;
	Renderer2DFontAtlas renderer2DFontAtlas;
	std::unique_ptr<FontImage> fontImage;
	std::filesystem::path renderer2DFontPath {};
	Renderer2DFontAtlasLoadOptions renderer2DFontOptions {};
	std::unordered_set<uint32_t> attemptedRenderer2DCodepoints;
	uint64_t lastRenderer2DGlyphScanGeneration = UINT64_MAX;
	uint64_t lastRenderer2DTextFingerprint = 0u;
	bool hasRenderer2DTextFingerprint = false;

	vk::CommandPool commandPool;
	vk::CommandBuffer mainCommandBuffer;

	std::unique_lock<std::recursive_mutex> lock_device_queue() const
	{
		return deviceResources ? std::unique_lock(deviceResources->queueMutex) :
			std::unique_lock<std::recursive_mutex> {};
	}

	double lastTime = 0.0;
	double currentTime = 0.0;
	int numFrames = 0;
	float frameTime = 0.0f;
	uint32_t frameIndex = 0;
	uint32_t targetFrameRate = 0;
	std::chrono::steady_clock::time_point nextFrameDeadline {};
	std::vector<bool> compositionFramePending;
	std::vector<bool> compositionFrameUploaded;
	bool compositionRecoveryPending = false;
	uint32_t consecutiveCompositionRecoveries = 0u;
	std::chrono::steady_clock::time_point nextCompositionRecoveryDeadline {};
	std::chrono::steady_clock::time_point compositionAcquireWaitSince {};
	std::vector<uint32_t> compositionFrameBufferIndices;
	RetainedDamageTracker compositionBufferDamage;
	uint32_t nextCompositionBufferIndex = 0u;
	uint32_t compositionFrameRate = 60u;
	std::chrono::steady_clock::time_point nextCompositionSubmitDeadline {};
	std::chrono::steady_clock::time_point nextCompositionPollDeadline {};
	std::chrono::steady_clock::time_point nextNativeSubmitDeadline {};
	bool nativeTransparencyPrimed = false;
	bool hasSubmittedFrame = false;
	uint64_t lastSubmittedFrameGeneration = 0u;
	double lastSubmittedRenderTimeSeconds = -1.0;
	bool renderDiagnosticsEnabled = false;
	std::chrono::steady_clock::time_point renderDiagnosticsStart {};
	uint64_t diagnosticDrawCalls = 0u;
	uint64_t diagnosticSubmissions = 0u;
    uint64_t diagnosticReadbackBytes = 0u;
	uint64_t diagnosticGenerationChanges = 0u;
	uint64_t diagnosticContinuousRequests = 0u;
	uint64_t diagnosticRetainedSyncRequests = 0u;
	uint64_t diagnosticLastSceneGeneration = 0u;
	bool gpuTimestampDiagnosticsEnabled = false;
	bool gpuTimestampDiagnosticsAvailable = false;
	uint64_t gpuTimestampSubmissionIndex = 0u;
	uint64_t diagnosticGpuSamples = 0u;
	double diagnosticGpuTotalMilliseconds = 0.0;
	double diagnosticGpuRender2DMilliseconds = 0.0;
	double diagnosticGpuCompositeMilliseconds = 0.0;
	double diagnosticGpuOutputMilliseconds = 0.0;
	double diagnosticGpuMaxMilliseconds = 0.0;
	uint64_t diagnosticCacheRebuilds = 0u;
	uint64_t diagnosticCachedBatchReplays = 0u;
	uint64_t diagnosticDynamicBatchReplays = 0u;
	uint64_t diagnosticTextGlyphs = 0u;
	uint64_t diagnosticTextDispatches = 0u;
	uint64_t diagnosticTextBatchDispatches = 0u;
	uint64_t diagnosticLayeredBarriers = 0u;
	std::array<RendererCpuWallTiming,
		static_cast<std::size_t>(RendererCpuPhase::eCount)> diagnosticCpuTimings {};

	std::unordered_map<uint32_t, Model3DAsset> modelAssets;
	std::unordered_map<std::string, uint32_t> modelIdsByPath;
	uint32_t nextModelId = 1;
	std::unordered_map<uint32_t, Media2DAsset> mediaAssets;
	std::unordered_map<std::string, uint32_t> mediaIdsByPath;
    std::unordered_map<std::string, PreparedMedia2DAsyncUpload> pendingMediaUploads;
    PreparedMediaUploadBudget preparedMediaBudget;
    bool hasRetiredPreparedMediaUploads = false;
	uint32_t nextMediaId = 1;
	AudioEngine audioEngine;
	Localisation localisation_;
	bool externalBackdropAvailable = false;
};

Engine::Engine(const EngineCreateInfo& createInfo)
{
#if defined(_WIN32)
    if (createInfo.renderBackend == RenderBackend::eDirectX12)
        impl = make_directx12_renderer(createInfo);
    else
#endif
        impl = std::make_unique<VulkanRenderer>(createInfo);
    Logger::fetch_logger()->log(ready() ? LogLevel::eInfo : LogLevel::eError,
        std::string(render_backend_name(render_backend())) +
        (ready() ? " renderer ready." : " renderer initialisation failed."));
    register_live_engine(this);
}

Engine::~Engine()
{
    Logger::fetch_logger()->info(std::string(render_backend_name(render_backend())) + " renderer shutting down.");
    unregister_live_engine(this);
}

void Engine::begin_externally_paced_frame(uint32_t frameRate)
{
	externallyPacedFrameRate = std::max(frameRate, 1u);
	externallyPacedFrameActive = true;
}

void Engine::end_externally_paced_frame()
{
	externallyPacedFrameActive = false;
}

void Engine::draw()
{
	impl->draw();
}

bool Engine::poll_pending_presentation()
{
	return impl->poll_pending_presentation();
}

int Engine::update_timing(double currentTimeSeconds)
{
	return impl->update_timing(currentTimeSeconds);
}

bool Engine::set_present_mode(RendererPresentMode mode)
{
    const LogOperation diagnosticOperation("Engine::set_present_mode");
	return impl->set_present_mode(mode);
}

RendererPresentMode Engine::present_mode_preference() const
{
	return impl->present_mode_preference();
}

RendererPresentMode Engine::active_present_mode() const
{
	return impl->active_present_mode();
}

std::vector<RendererPresentMode> Engine::available_present_modes() const
{
	return impl->available_present_modes();
}

void Engine::set_target_frame_rate(uint32_t frameRate)
{
	impl->set_target_frame_rate(frameRate);
}

uint32_t Engine::target_frame_rate() const
{
	return impl->target_frame_rate();
}

uint32_t Engine::recommended_ui_update_rate() const
{
	return impl->recommended_ui_update_rate();
}

double Engine::idle_event_wait_seconds()
{
	rendererHostUsesIdleEventWait = true;
	const bool settled = rendererDrawSeen && allRendererDrawsSettled;
	rendererDrawSeen = false;
	allRendererDrawsSettled = true;



	return settled ? 1.0 / 60.0 : 0.0;
}

void Engine::resize(uint32_t framebufferWidth, uint32_t framebufferHeight)
{
	impl->resize(framebufferWidth, framebufferHeight);
}

Model3DHandle Engine::load_model_3d(const std::filesystem::path& path)
{
    const LogOperation diagnosticOperation("Engine::load_model_3d");
	return impl->load_model_3d(path);
}

Media2DHandle Engine::load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options)
{
    const LogOperation diagnosticOperation("Engine::load_media_2d");
	return impl->load_media_2d(path, options);
}

Media2DUploadResult Engine::upload_media_2d(const PreparedMedia2D& prepared, uint32_t maxFrameUploads)
{
    try { return impl->upload_media_2d(prepared, maxFrameUploads); }
    catch (...)
    {
        impl->cancel_media_2d_upload(prepared);
        return { {}, true };
    }
}

void Engine::cancel_media_2d_upload(const PreparedMedia2D& prepared)
{
    impl->cancel_media_2d_upload(prepared);
}

AudioClipHandle Engine::load_audio_clip(const std::filesystem::path& path)
{
	return impl->load_audio_clip(path);
}

AudioEngine& Engine::audio()
{
	return impl->audio();
}

const AudioEngine& Engine::audio() const
{
	return impl->audio();
}

bool Engine::load_renderer2d_font(const std::filesystem::path& path)
{
    const LogOperation diagnosticOperation("Engine::load_renderer2d_font");
	return impl->load_renderer2d_font(path);
}

bool Engine::load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options)
{
    const LogOperation diagnosticOperation("Engine::load_renderer2d_font");
	return impl->load_renderer2d_font(path, options);
}

bool Engine::load_localisation_directory(const std::filesystem::path& directory)
{
    const LogOperation diagnosticOperation("Engine::load_localisation_directory");
	const bool loaded = impl->load_localisation_directory(directory);
	if (loaded)
	{
		impl->set_locale(shared_locale());
	}
	return loaded;
}

bool Engine::load_localisation_directories(
	const std::vector<std::filesystem::path>& directories)
{
    const LogOperation diagnosticOperation("Engine::load_localisation_directories");
	const bool loaded = impl->load_localisation_directories(directories);
	if (loaded)
	{
		impl->set_locale(shared_locale());
	}

	return loaded;
}

bool Engine::set_locale(const std::string& locale)
{
    const LogOperation diagnosticOperation("Engine::set_locale");
	return impl->set_locale(locale);
}

bool Engine::set_shared_locale(const std::string& locale)
{
    const LogOperation diagnosticOperation("Engine::set_shared_locale");
	{
		std::lock_guard<std::mutex> lock(live_engine_mutex());
		shared_locale_value() = locale;
	}

	bool updatedAny = false;
	for (Engine* engine : live_engine_snapshot())
	{
		if (engine)
		{
			updatedAny = engine->set_locale(locale) || updatedAny;
		}
	}
	return updatedAny;
}

std::string Engine::shared_locale()
{
	std::lock_guard<std::mutex> lock(live_engine_mutex());
	return shared_locale_value();
}

std::string Engine::locale() const
{
	return impl->locale();
}

std::string Engine::resolve_text(const Text& text) const
{
	return impl->resolve_text(text);
}

RenderBackend Engine::render_backend() const
{
	return impl->render_backend();
}

PresentationBackend Engine::presentation_backend() const
{
	return impl->presentation_backend();
}

bool Engine::system_backdrop_available() const
{
	return impl->system_backdrop_available();
}

bool Engine::ready() const
{
	return impl->ready();
}

std::string Engine::vulkan_api_version() const
{
	return impl->vulkan_api_version();
}

void Engine::refresh_localised_texts()
{
	impl->refresh_localised_texts();
}

Localisation& Engine::localisation()
{
	return impl->localisation();
}

const Localisation& Engine::localisation() const
{
	return impl->localisation();
}

bool Engine::set_external_backdrop_rgba(
	uint32_t width,
	uint32_t height,
	const unsigned char* rgba,
	std::size_t byteCount)
{
	return impl->set_external_backdrop_rgba(width, height, rgba, byteCount);
}

void Engine::clear_external_backdrop()
{
	impl->clear_external_backdrop();
}

uint32_t Engine::render_width() const
{
	return impl->render_width();
}

uint32_t Engine::render_height() const
{
	return impl->render_height();
}

Renderer2DScene& Engine::renderer2d_scene()
{
	return impl->renderer2d_scene();
}

const Renderer2DScene& Engine::renderer2d_scene() const
{
	return impl->renderer2d_scene();
}

Renderer2DFontAtlas& Engine::renderer2d_font_atlas()
{
	return impl->renderer2d_font_atlas();
}

const Renderer2DFontAtlas& Engine::renderer2d_font_atlas() const
{
	return impl->renderer2d_font_atlas();
}

VulkanRenderer::VulkanRenderer(const EngineCreateInfo& createInfo)
    : framebufferWidth(createInfo.framebufferWidth),
	framebufferHeight(createInfo.framebufferHeight),
	maxRenderPixels(createInfo.maxRenderPixels),
	requestedMsaaSamples(createInfo.msaaSamples),
	renderBackend(createInfo.renderBackend),
	requestedPresentationBackend(createInfo.presentationBackend),
	nativeWindowHandle(createInfo.nativeWindowHandle),
	renderExtent(choose_render_extent(createInfo.framebufferWidth, createInfo.framebufferHeight, createInfo.maxRenderPixels)),


	modelRenderExtent(1u, 1u),
	transparentFramebuffer(createInfo.transparentFramebuffer),
	targetFrameRate(std::min(createInfo.targetFrameRate, 1000u)),
	audioEngine(createInfo.enableAudio)
{
    logger = Logger::fetch_logger();
    const auto startupBegan = std::chrono::steady_clock::now();
    const char* startupPhase = "renderer configuration";
    const auto startupStage = [&](const char* phase) {
        startupPhase = phase;
        logger->info(std::string("Renderer initialisation: ") + phase + ".");
    };
    try
    {
	const char* renderDiagnostics = std::getenv(
		"VIBRANCE_RENDER_DIAGNOSTICS");
	renderDiagnosticsEnabled = renderDiagnostics &&
		std::strcmp(renderDiagnostics, "0") != 0;
#if defined(_WIN32)
	gpuTimestampDiagnosticsEnabled = renderDiagnostics &&
		std::strcmp(renderDiagnostics, "1") == 0;
	compositionFrameRate = monitor_refresh_rate(nativeWindowHandle);
#endif
    if (renderBackend != RenderBackend::eVulkan)
    {
        logger->error("The requested render backend is not implemented. vibranceUI currently renders with Vulkan.");
        return;
    }
#if defined(_WIN32)
    const HMODULE loader = LoadLibraryW(L"vulkan-1.dll");
    if (!loader)
    {
        logger->error("The Vulkan loader was unavailable.");
        return;
    }
    instanceDeletionQueue.push_back([loader](vk::Instance) { FreeLibrary(loader); });
#endif
    logger->vulkan("Initialising renderer.");

    startupStage("Vulkan instance");
    const char* instanceName = createInfo.applicationName;
#if defined(_WIN32)
    const bool glfwSurface = createInfo.createSurface == vibrance_glfw_create_surface;
    if (glfwSurface) instanceName = "vibranceUI";
#endif
    instance = make_instance(
        instanceName,
        createInfo.instanceExtensionCount,
        createInfo.instanceExtensions,
        instanceDeletionQueue, &instanceApiVersion
    );
    if (!instance)
    {
        logger->error("Renderer initialisation could not create a Vulkan instance.");
        return;
    }
	dldi = vk::detail::DispatchLoaderDynamic(instance, vkGetInstanceProcAddr);
	if (logger->is_vulkan_validation_enabled()) 
    {
		debugMessenger = logger->make_debug_messenger(instance, dldi, instanceDeletionQueue);
	}

	if (!createInfo.createSurface)
	{
		logger->vulkan(LogLevel::eError, "No surface creation callback was supplied.");
		return;
	}
	createSurface = createInfo.createSurface;
	surfaceUserData = createInfo.surfaceUserData;

	VkSurfaceKHR raw_surface = VK_NULL_HANDLE;
	int surfaceResult = createSurface(instance, surfaceUserData, &raw_surface);
	if (surfaceResult != 0)
	{
		logger->vulkan(LogLevel::eError, "Failed to create Vulkan surface.");
		return;
	}
	surface = raw_surface;
	instanceDeletionQueue.push_back([this](vk::Instance instance) {
		if (surface)
		{
			instance.destroySurfaceKHR(surface);
		}
	});

	bool compositionRequested =
		requestedPresentationBackend == PresentationBackend::eWindowsCompositionD3D11;
#if !defined(_WIN32)
	compositionRequested = false;
#endif
	if (compositionRequested && !nativeWindowHandle)
	{
		logger->warning(
			"Windows Composition presentation requires a native HWND; using native Vulkan presentation.");
		compositionRequested = false;
	}
	const char* forceCompositionHostUpload = std::getenv(
		"VIBRANCE_FORCE_COMPOSITION_HOST_UPLOAD");
	const bool forceHostUpload = compositionRequested &&
		forceCompositionHostUpload &&
		std::strcmp(forceCompositionHostUpload, "0") != 0;
	if (forceHostUpload)
	{
		logger->info(
			"Windows Composition host-upload fallback was forced for diagnostics.");
	}



	const bool attemptCompositionGpuInterop =
		compositionRequested && !forceHostUpload;
	startupStage("graphics device selection");
	physicalDevice = choose_physical_device(
		instance,
		attemptCompositionGpuInterop,
		compositionRequested ? nativeWindowHandle : nullptr, instanceApiVersion);
	compositionGpuInterop = attemptCompositionGpuInterop &&
		static_cast<bool>(physicalDevice);
	if (!physicalDevice && attemptCompositionGpuInterop)
	{
		logger->warning(
			"No Vulkan GPU supports D3D11 external-memory and keyed-mutex interop; using the host-upload Windows Composition fallback.");
		physicalDevice = choose_physical_device(
			instance, false, nativeWindowHandle, instanceApiVersion);
	}
	if (!physicalDevice)
	{
		logger->vulkan(LogLevel::eError, "No suitable physical device was found.");
		return;
	}
	const auto deviceProperties = physicalDevice.getProperties();
	deviceApiVersion = vibrance::vulkan::negotiated_device_api_version(
		instanceApiVersion, deviceProperties.apiVersion);
	if (!deviceApiVersion)
	{
		logger->error("The selected graphics device does not support Vulkan 1.2.");
		return;
	}
	shaderProfile = vibrance::vulkan::api_at_least_vulkan13(deviceApiVersion) ?
		VulkanShaderProfile::eVulkan13 : VulkanShaderProfile::eVulkan12;
	logger->info(std::string("Renderer graphics device: ") + deviceProperties.deviceName.data() +
		"; effective Vulkan " + std::to_string(VK_API_VERSION_MAJOR(deviceApiVersion)) + "." +
		std::to_string(VK_API_VERSION_MINOR(deviceApiVersion)) +
		(shaderProfile == VulkanShaderProfile::eVulkan12 ?
			"; compatibility shaders (SPIR-V 1.5)." : "; modern shaders (SPIR-V 1.6)."));
	hosted3DSamples = choose_hosted3d_sample_count(physicalDevice, requestedMsaaSamples);
	logger->vulkan(std::string("Hosted 3D MSAA sample count: ") + sample_count_name(hosted3DSamples) + ".");

	startupStage("graphics device creation");
	graphicsQueueFamilyIndex = find_queue_family_index(physicalDevice, surface, vk::QueueFlagBits::eGraphics);
	if (graphicsQueueFamilyIndex == UINT32_MAX)
	{
		logger->error("Failed to find a suitable Vulkan graphics queue family.");
		return;
	}
#if defined(_WIN32)
	if (glfwSurface)
		deviceResources = acquire_glfw_device(instance, physicalDevice, surface, graphicsQueueFamilyIndex,
			compositionGpuInterop, instanceApiVersion, deviceApiVersion);
	else
#endif
		deviceResources = make_device_resources(instance, physicalDevice, surface,
			compositionGpuInterop, instanceApiVersion, deviceApiVersion);
	if (!deviceResources)
	{
		logger->error("Failed to initialise the Vulkan graphics device.");
		return;
	}
	const auto deviceLock = lock_device_queue();
	logicalDevice = deviceResources->device;
	allocator = deviceResources->allocator;
	graphicsQueue = logicalDevice.getQueue(graphicsQueueFamilyIndex, 0);

	startupStage("presentation surface");
	swapchain.presentModePreference = createInfo.presentMode;
	const auto buildNativeSurface = [&] {
		swapchain.build(logicalDevice, physicalDevice, surface, framebufferWidth, framebufferHeight, transparentFramebuffer);
		outputExtent = swapchain.extent;
		nativeSwapchainOutdated = false;
		return swapchain.chain && !swapchain.images.empty();
	};
	if (compositionRequested && transparentFramebuffer &&
		swapchain.configure_surface(physicalDevice, surface, framebufferWidth, framebufferHeight, true))
	{
		outputExtent = swapchain.extent;
		nativeSwapchainOutdated = initialise_composition_presenter();
	}
	if (!nativeSwapchainOutdated && !buildNativeSurface())
	{
		logger->vulkan("Swapchain creation produced no drawable images.");
		return;
	}
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
	if (transparentFramebuffer && createSurface == vibrance_glfw_create_surface)
	{
		auto* window = static_cast<GLFWwindow*>(surfaceUserData);
		swapchain.x11PremultipliedAlpha = vibrance::vulkan::X11WindowShape::uses_native_alpha(window);
		if (!swapchain.x11PremultipliedAlpha)
			x11WindowShape = vibrance::vulkan::X11WindowShape::create(window, allocator);
	}
#endif
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
	if (transparentFramebuffer && createSurface == vibrance_glfw_create_surface)
	{
		bool opaqueSurface = swapchain.compositeAlpha == vk::CompositeAlphaFlagBitsKHR::eOpaque &&
			!swapchain.x11PremultipliedAlpha;
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
		opaqueSurface = opaqueSurface || static_cast<bool>(x11WindowShape);
#endif
		desktopBackdrop = std::make_unique<vibrance::DesktopBackdrop>(
			static_cast<GLFWwindow*>(surfaceUserData), opaqueSurface);
		renderer2DScene.registry().ctx().insert_or_assign(desktopBackdrop->paint());
	}
#endif
	if (compositionPresenter.available() ||
		(compositionRequested && !transparentFramebuffer && initialise_composition_presenter()))
	{
		activePresentationBackend = PresentationBackend::eWindowsCompositionD3D11;



		nativeTransparencyPrimed = transparentFramebuffer;
	}
	else
	{
		activePresentationBackend = PresentationBackend::eNative;
#if defined(_WIN32)
		restore_native_window_redirection(
			nativeWindowHandle,
			transparentFramebuffer);
#endif
	}
	renderExtent = choose_render_extent(outputExtent.width, outputExtent.height, maxRenderPixels);
	modelRenderExtent = hosted_3d_extent(renderExtent, renderer2DScene);
	if (compositionPresenter.available() &&
		!compositionPresenter.gpu_interop() &&
		!ensure_composition_readback(renderExtent))
	{
		logger->warning(
			"Windows Composition host-upload staging could not be allocated; using native Vulkan presentation.");
		compositionPresenter.shutdown(logicalDevice);
		activePresentationBackend = PresentationBackend::eNative;
#if defined(_WIN32)
		restore_native_window_redirection(
			nativeWindowHandle,
			transparentFramebuffer);
#endif
		if (!swapchain.chain)
		{
			if (!buildNativeSurface()) return;
			renderExtent = choose_render_extent(outputExtent.width, outputExtent.height, maxRenderPixels);
			modelRenderExtent = hosted_3d_extent(renderExtent, renderer2DScene);
		}
	}

	hosted3DRenderPass = make_hosted3d_render_pass(logicalDevice, hosted3DSamples, deviceDeletionQueue);
	if (!hosted3DRenderPass)
	{
		logger->vulkan("Failed to create hosted 3D render pass.");
		return;
	}
	
	startupStage("graphics pipelines");
	if (deviceResources->windowPipelines.empty())
	{
		make_descriptor_sets();
		make_pipeline_layouts();
		make_pipelines();
	}
	else
	{
		descriptorSetLayouts = deviceResources->descriptorLayouts;
		pipelineLayouts = deviceResources->pipelineLayouts;
		pipelines = deviceResources->windowPipelines;
	}
	const std::array requiredPipelines = {
		PipelineType::eClear,
		PipelineType::eShape2D,
		PipelineType::eShadow2D,
		PipelineType::eBlur2D,
		PipelineType::eTextMSDF,
		PipelineType::eMedia2D,
		PipelineType::eComposite2D
	};
	const bool hasRequiredPipelines = std::all_of(requiredPipelines.begin(), requiredPipelines.end(),
		[this](PipelineType pipelineType) {
			const auto it = pipelines.find(pipelineType);
			return it != pipelines.end() && static_cast<bool>(it->second);
		});
	if (!hasRequiredPipelines)
	{
		logger->vulkan("Failed to create all required pipelines.");
		return;
	}
	if (deviceResources->windowPipelines.empty())
	{
		deviceResources->descriptorLayouts = descriptorSetLayouts;
		deviceResources->pipelineLayouts = pipelineLayouts;
		deviceResources->windowPipelines = pipelines;
	}

	commandPool = make_command_pool(logicalDevice, graphicsQueueFamilyIndex, deviceDeletionQueue);

	mainCommandBuffer = allocate_command_buffer(logicalDevice, commandPool);





	const uint32_t frameCount = compositionPresenter.available() ?
		1u : static_cast<uint32_t>(swapchain.images.size());
	std::vector<vk::DescriptorType> descriptorTypes = { vk::DescriptorType::eStorageImage, vk::DescriptorType::eStorageImage };
	descriptorPools[DescriptorScope::eFrame] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorPools[DescriptorScope::eModelFrame] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorPools[DescriptorScope::eUICache] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorPools[DescriptorScope::eForegroundBlur] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorTypes[0] = vk::DescriptorType::eStorageBuffer;
	descriptorPools[DescriptorScope::eDrawCall] = make_descriptor_pool(logicalDevice, frameCount, 1, descriptorTypes.data(), deviceDeletionQueue);
	descriptorPools[DescriptorScope::eTextBatch] = make_descriptor_pool(logicalDevice, frameCount, 1, descriptorTypes.data(), deviceDeletionQueue);
	descriptorTypes = { vk::DescriptorType::eCombinedImageSampler };
	descriptorPools[DescriptorScope::eMediaTexture] = make_descriptor_pool(logicalDevice, kMaxMedia2DTextures, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorTypes = {
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage,
		vk::DescriptorType::eStorageImage
	};
	descriptorPools[DescriptorScope::ePost] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);
	descriptorPools[DescriptorScope::eUICachePost] = make_descriptor_pool(logicalDevice, frameCount, descriptorTypes.size(), descriptorTypes.data(), deviceDeletionQueue);

	startupStage("font atlas and frame resources");
	if (!createInfo.defaultRenderer2DFontPath.empty())
	{
		if (replace_font_atlas(createInfo.defaultRenderer2DFontPath,
				createInfo.defaultRenderer2DFontOptions))
		{
			renderer2DFontPath = createInfo.defaultRenderer2DFontPath;
			renderer2DFontOptions = createInfo.defaultRenderer2DFontOptions;
		}
		else
		{
			logger->vulkan("Renderer2D font atlas is using its fallback texture.");
		}
	}

	descriptorSets.resize(frameCount);
	frames.reserve(frameCount);
	uint32_t diagnosticTimestampValidBits = 0u;
	double diagnosticTimestampPeriodNanoseconds = 0.0;
	if (gpuTimestampDiagnosticsEnabled)
	{
		const auto queueFamilies = physicalDevice.getQueueFamilyProperties();
		if (graphicsQueueFamilyIndex < queueFamilies.size())
		{
			diagnosticTimestampValidBits =
				queueFamilies[graphicsQueueFamilyIndex].timestampValidBits;
			diagnosticTimestampPeriodNanoseconds =
				physicalDevice.getProperties().limits.timestampPeriod;
		}
	}
	for (uint32_t i = 0; i < frameCount; ++i) 
	{
		vk::CommandBuffer commandBuffer = allocate_command_buffer(logicalDevice, commandPool);
		constexpr int scopeCount = 8;
		DescriptorScope scopes[scopeCount] = {
			DescriptorScope::eFrame,
			DescriptorScope::eModelFrame,
			DescriptorScope::eDrawCall,
			DescriptorScope::ePost,
			DescriptorScope::eUICache,
			DescriptorScope::eUICachePost,
			DescriptorScope::eForegroundBlur,
			DescriptorScope::eTextBatch
		};
		for (int j = 0; j < scopeCount; ++j) 
		{
			DescriptorScope scope = scopes[j];
			descriptorSets[i][scope] = allocate_descriptor_set(logicalDevice,
				descriptorPools[scope], descriptorSetLayouts[scope]);
		}

		frames.emplace_back(swapchain, renderExtent, modelRenderExtent, logicalDevice, pipelines, hosted3DRenderPass,
			hosted3DSamples,
			commandBuffer, graphicsQueue, deviceDeletionQueue,
			descriptorSets[i], pipelineLayouts,
			allocator, &modelAssets, &mediaAssets, renderer2DScene, renderer2DFontAtlas.image());
		if (gpuTimestampDiagnosticsEnabled)
		{
			gpuTimestampDiagnosticsAvailable |= frames.back().enable_gpu_timing(
				diagnosticTimestampValidBits,
				diagnosticTimestampPeriodNanoseconds,
				deviceDeletionQueue);
		}
	}
	compositionFramePending.assign(frameCount, false);
	compositionFrameUploaded.assign(frameCount, false);
	compositionFrameBufferIndices.assign(frameCount, 0u);

	currentTime = 0.0;
	lastTime = 0.0;
	numFrames = 0;
	rendererReady = true;
    logger->info("Renderer initialisation completed in " + std::to_string(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startupBegan).count()) + " ms.");
    }
    catch (const std::exception& error)
    {
        rendererReady = false;
        logger->error(std::string("Renderer initialisation failed during ") + startupPhase +
            ": " + error.what());
    }
    catch (...)
    {
        rendererReady = false;
        logger->error(std::string("Renderer initialisation failed during ") + startupPhase + ".");
    }
}

void VulkanRenderer::make_descriptor_sets()
{
	DescriptorSetLayoutBuilder builder(logicalDevice);

	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	descriptorSetLayouts[DescriptorScope::eFrame] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	descriptorSetLayouts[DescriptorScope::eModelFrame] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageBuffer);
	descriptorSetLayouts[DescriptorScope::eDrawCall] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageBuffer);
	descriptorSetLayouts[DescriptorScope::eTextBatch] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eFragment, vk::DescriptorType::eCombinedImageSampler);
	builder.add_entry(vk::ShaderStageFlagBits::eFragment, vk::DescriptorType::eCombinedImageSampler);
	builder.add_entry(vk::ShaderStageFlagBits::eFragment, vk::DescriptorType::eCombinedImageSampler);
	builder.add_entry(vk::ShaderStageFlagBits::eFragment, vk::DescriptorType::eCombinedImageSampler);
	builder.add_entry(vk::ShaderStageFlagBits::eFragment, vk::DescriptorType::eCombinedImageSampler);
	descriptorSetLayouts[DescriptorScope::eModel3DTexture] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eCombinedImageSampler);
	descriptorSetLayouts[DescriptorScope::eMediaTexture] = builder.build(deviceResources->deletionQueue);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	builder.add_entry(vk::ShaderStageFlagBits::eCompute, vk::DescriptorType::eStorageImage);
	descriptorSetLayouts[DescriptorScope::ePost] = builder.build(deviceResources->deletionQueue);
	descriptorSetLayouts[DescriptorScope::eUICache] = descriptorSetLayouts[DescriptorScope::eFrame];
	descriptorSetLayouts[DescriptorScope::eForegroundBlur] = descriptorSetLayouts[DescriptorScope::eFrame];
	descriptorSetLayouts[DescriptorScope::eUICachePost] = descriptorSetLayouts[DescriptorScope::ePost];
}

void VulkanRenderer::make_pipeline_layouts()
{
	PipelineLayoutBuilder builder(logicalDevice);

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(glm::uvec4));
	pipelineLayouts[PipelineType::eClear] = builder.build(deviceResources->deletionQueue);

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::eDrawCall]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(RasterPushConstants));
	vk::PipelineLayout renderLayout = builder.build(deviceResources->deletionQueue);
	pipelineLayouts[PipelineType::eRasteriseSmall] = renderLayout;

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(Renderer2DPushConstants));
	vk::PipelineLayout renderer2DPrimitiveLayout = builder.build(deviceResources->deletionQueue);
	pipelineLayouts[PipelineType::eShape2D] = renderer2DPrimitiveLayout;
	pipelineLayouts[PipelineType::eShadow2D] = renderer2DPrimitiveLayout;

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(Renderer2DPushConstants));
	pipelineLayouts[PipelineType::eTextMSDF] = builder.build(deviceResources->deletionQueue);
	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add(descriptorSetLayouts[DescriptorScope::eTextBatch]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(glm::uvec4));
	pipelineLayouts[PipelineType::eTextMSDFBatch] = builder.build(deviceResources->deletionQueue);

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::eMediaTexture]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(Renderer2DPushConstants));
	pipelineLayouts[PipelineType::eMedia2D] = builder.build(deviceResources->deletionQueue);

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(Renderer2DPushConstants));
	pipelineLayouts[PipelineType::eBlur2D] = builder.build(deviceResources->deletionQueue);

	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(glm::uvec4));
	vk::PipelineLayout compositeLayout = builder.build(deviceResources->deletionQueue);
	pipelineLayouts[PipelineType::eCompositeHosted3D] = compositeLayout;
	builder.add(descriptorSetLayouts[DescriptorScope::eFrame]);
	builder.add(descriptorSetLayouts[DescriptorScope::ePost]);
	builder.add_push_constants(vk::ShaderStageFlagBits::eCompute, sizeof(Renderer2DCompositeConstants));
	pipelineLayouts[PipelineType::eComposite2D] = builder.build(deviceResources->deletionQueue);

	builder.add(descriptorSetLayouts[DescriptorScope::eModel3DTexture]);
	builder.add_push_constants(
		vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
		sizeof(Model3DPushConstants));
	pipelineLayouts[PipelineType::eModel3D] = builder.build(deviceResources->deletionQueue);
}

void VulkanRenderer::make_pipelines()
{
	auto& pipelineCache = deviceResources->pipelineCache;
	vk::PipelineCache cache {};
	try
	{
		pipelineCache = std::make_unique<vibrance::vulkan::PipelineCache>(
			logicalDevice, physicalDevice.getProperties(), embedded_shader_fingerprint(shaderProfile));
		cache = pipelineCache->handle();
	}
	catch (...)
	{
		logger->vulkan("Vulkan pipeline cache unavailable; compiling normally.");
	}
	pipelines[PipelineType::eClear] = make_compute_pipeline(
		logicalDevice, "clear_screen", pipelineLayouts[PipelineType::eClear], deviceResources->deletionQueue, cache, shaderProfile
	);
	pipelines[PipelineType::eShape2D] = make_compute_pipeline(
		logicalDevice, "shape_2d", pipelineLayouts[PipelineType::eShape2D], deviceResources->deletionQueue, cache, shaderProfile
	);
	pipelines[PipelineType::eShadow2D] = make_compute_pipeline(
		logicalDevice, "shadow_2d", pipelineLayouts[PipelineType::eShadow2D], deviceResources->deletionQueue, cache, shaderProfile
	);
	pipelines[PipelineType::eBlur2D] = make_compute_pipeline(
		logicalDevice, "blur_2d", pipelineLayouts[PipelineType::eBlur2D], deviceResources->deletionQueue, cache, shaderProfile
	);
	pipelines[PipelineType::eTextMSDF] = make_compute_pipeline(
		logicalDevice, "text_msdf", pipelineLayouts[PipelineType::eTextMSDF], deviceResources->deletionQueue, cache, shaderProfile
	);


	pipelines[PipelineType::eTextMSDFBatch] = make_compute_pipeline(
		logicalDevice, "text_msdf_batch", pipelineLayouts[PipelineType::eTextMSDFBatch], deviceResources->deletionQueue, cache, shaderProfile
	);
	const uint32_t mediaVendorId = physicalDevice.getProperties().vendorID;
	const std::string_view mediaShaderName =
		vibrance::vulkan::media_pipeline_shader_name(mediaVendorId);
	pipelines[PipelineType::eMedia2D] = make_compute_pipeline(
		logicalDevice, mediaShaderName.data(), pipelineLayouts[PipelineType::eMedia2D], deviceResources->deletionQueue, cache, shaderProfile
	);
	if (!pipelines[PipelineType::eMedia2D] && mediaShaderName != "media_2d")
	{
		pipelines[PipelineType::eMedia2D] = make_compute_pipeline(
			logicalDevice, vibrance::vulkan::media_pipeline_shader_name(mediaVendorId, false).data(),
			pipelineLayouts[PipelineType::eMedia2D], deviceResources->deletionQueue, cache, shaderProfile);
	}
	pipelines[PipelineType::eComposite2D] = make_compute_pipeline(
		logicalDevice, "composite_2d", pipelineLayouts[PipelineType::eComposite2D], deviceResources->deletionQueue, cache, shaderProfile
	);
	if (pipelineCache) pipelineCache->persist();
}

bool VulkanRenderer::ensure_model_pipelines()
{
	auto& pipelineCache = deviceResources->pipelineCache;
	if (!modelPipelineCreationAttempted)
	{
		modelPipelineCreationAttempted = true;
		logger->info("Hosted 3D pipelines: initialising on first model request.");
		const vk::PipelineCache cache = pipelineCache ? pipelineCache->handle() : vk::PipelineCache {};
		pipelines[PipelineType::eRasteriseSmall] = make_compute_pipeline(
			logicalDevice, "rasterise_small", pipelineLayouts[PipelineType::eRasteriseSmall],
			deviceDeletionQueue, cache, shaderProfile);
		pipelines[PipelineType::eCompositeHosted3D] = make_compute_pipeline(
			logicalDevice, "hosted_3d_composite", pipelineLayouts[PipelineType::eCompositeHosted3D],
			deviceDeletionQueue, cache, shaderProfile);
		pipelines[PipelineType::eModel3D] = make_graphics_pipeline(
			logicalDevice, "model_3d", pipelineLayouts[PipelineType::eModel3D], hosted3DRenderPass,
			hosted3DSamples, deviceDeletionQueue, cache, shaderProfile);
		if (pipelineCache) pipelineCache->persist();
	}
	return pipelines[PipelineType::eRasteriseSmall] &&
		pipelines[PipelineType::eCompositeHosted3D] && pipelines[PipelineType::eModel3D];
}

bool VulkanRenderer::initialise_composition_presenter()
{
	const auto initialise = [this] {
		return compositionPresenter.initialise(nativeWindowHandle, physicalDevice,
			logicalDevice, outputExtent.width, outputExtent.height,
			kCompositionBufferCount, graphicsQueueFamilyIndex,
			transparentFramebuffer, compositionGpuInterop);
	};
	if (initialise()) return true;
	if (!compositionGpuInterop) return false;



	Logger::fetch_logger()->warning(
		"Windows Composition GPU sharing failed; trying the host-upload transport on the selected adapter.");
	compositionGpuInterop = false;
	return initialise();
}

bool VulkanRenderer::rebuild_composition_presenter(bool retainTarget)
{
	const bool wasPrimed = nativeTransparencyPrimed;
	const bool resized = retainTarget && compositionPresenter.available() &&
		compositionPresenter.resize(physicalDevice, logicalDevice,
			outputExtent.width, outputExtent.height);
	if (!resized) compositionPresenter.shutdown(logicalDevice);
	nativeTransparencyPrimed = false;
	nextCompositionSubmitDeadline = {};
	nextCompositionPollDeadline = {};
	nextNativeSubmitDeadline = {};
	nextCompositionBufferIndex = 0u;
	compositionAcquireWaitSince = {};
	hasSubmittedFrame = false;
	lastSubmittedFrameGeneration = 0u;
	compositionBufferDamage.clear();
	std::fill(compositionFramePending.begin(), compositionFramePending.end(), false);
	std::fill(compositionFrameUploaded.begin(), compositionFrameUploaded.end(), false);
	std::fill(
		compositionFrameBufferIndices.begin(),
		compositionFrameBufferIndices.end(),
		0u);
	appliedBackdropRegions.clear();
	activePresentationBackend = PresentationBackend::eNative;
#if defined(_WIN32)
	if (requestedPresentationBackend != PresentationBackend::eWindowsCompositionD3D11 ||
		!nativeWindowHandle || !logicalDevice || !physicalDevice ||
		!surface || !outputExtent.width || !outputExtent.height)
	{
		return false;
	}
	if (resized || initialise_composition_presenter())
	{
		activePresentationBackend = PresentationBackend::eWindowsCompositionD3D11;
		nativeTransparencyPrimed = transparentFramebuffer || (resized && wasPrimed);
		if (!compositionPresenter.gpu_interop() &&
			!ensure_composition_readback(renderExtent))
		{
			logger->warning(
				"Windows Composition host-upload staging could not be rebuilt.");
			compositionPresenter.shutdown(logicalDevice);
			activePresentationBackend = PresentationBackend::eNative;
#if defined(_WIN32)
			restore_native_window_redirection(nativeWindowHandle, transparentFramebuffer);
#endif
			return false;
		}
		if (compositionPresenter.gpu_interop())
		{
			destroy_composition_readback();
		}
		compositionBufferDamage.reset(
			compositionPresenter.buffer_count(),
			glm::uvec4(0u));
		return true;
	}
#endif
#if defined(_WIN32)
	restore_native_window_redirection(
		nativeWindowHandle,
		transparentFramebuffer);
#endif
	return false;
}

bool VulkanRenderer::ensure_composition_readback(vk::Extent2D extent)
{
	if (extent.width == 0u || extent.height == 0u || !allocator)
	{
		return false;
	}
	if (compositionReadbackBuffer && compositionReadbackMapped &&
		compositionReadbackExtent.width == extent.width &&
		compositionReadbackExtent.height == extent.height)
	{
		return true;
	}

	const vk::DeviceSize byteCount =
		static_cast<vk::DeviceSize>(extent.width) *
		static_cast<vk::DeviceSize>(extent.height) * 4u;
	vk::BufferCreateInfo bufferInfo = {};
	bufferInfo.size = byteCount;
	bufferInfo.usage = vk::BufferUsageFlagBits::eTransferDst;
	bufferInfo.sharingMode = vk::SharingMode::eExclusive;
	const VkBufferCreateInfo rawBufferInfo = bufferInfo;

	VmaAllocationCreateInfo allocationInfo = {};
	allocationInfo.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
		VMA_ALLOCATION_CREATE_MAPPED_BIT;
	allocationInfo.usage = VMA_MEMORY_USAGE_AUTO;
	VkBuffer newBuffer = VK_NULL_HANDLE;
	VmaAllocation newAllocation = nullptr;
	VmaAllocationInfo mappedInfo = {};
	const VkResult createResult = vmaCreateBuffer(
		allocator,
		&rawBufferInfo,
		&allocationInfo,
		&newBuffer,
		&newAllocation,
		&mappedInfo);
	if (createResult != VK_SUCCESS || !newBuffer || !newAllocation ||
		!mappedInfo.pMappedData)
	{
		if (newBuffer && newAllocation)
		{
			vmaDestroyBuffer(allocator, newBuffer, newAllocation);
		}
		return false;
	}

	if (logicalDevice)
	{
		(void)logicalDevice.waitIdle();
	}
	destroy_composition_readback();
	compositionReadbackBuffer = newBuffer;
	compositionReadbackAllocation = newAllocation;
	compositionReadbackMapped = mappedInfo.pMappedData;
	compositionReadbackExtent = extent;
	vmaSetAllocationName(
		allocator,
		compositionReadbackAllocation,
		"Windows Composition host readback");
	return true;
}

void VulkanRenderer::destroy_composition_readback()
{
	if (allocator && compositionReadbackBuffer &&
		compositionReadbackAllocation)
	{
		vmaDestroyBuffer(
			allocator,
			static_cast<VkBuffer>(compositionReadbackBuffer),
			compositionReadbackAllocation);
	}
	compositionReadbackBuffer = nullptr;
	compositionReadbackAllocation = nullptr;
	compositionReadbackMapped = nullptr;
	compositionReadbackExtent = vk::Extent2D{};
}

bool VulkanRenderer::upload_software_composition(std::uint32_t bufferIndex, glm::uvec4 damage)
{
    const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eHostUpload);
	if (!compositionPresenter.available() ||
		compositionPresenter.gpu_interop() ||
		!compositionReadbackAllocation || !compositionReadbackMapped ||
		compositionReadbackExtent.width == 0u ||
		compositionReadbackExtent.height == 0u)
	{
		return false;
	}
    const auto readback = composition_readback_region(compositionReadbackExtent.width,
        compositionReadbackExtent.height, damage.x, damage.y, damage.z, damage.w, false);
    if (readback.width == 0u || readback.height == 0u) return true;
    if (vmaInvalidateAllocation(
			allocator,
			compositionReadbackAllocation,
            readback.byteOffset,
            readback.byteSpan) != VK_SUCCESS)
	{
		logger->warning(
			"Vulkan could not invalidate the Windows Composition host readback buffer.");
		return false;
	}
	return compositionPresenter.upload(
		bufferIndex,
		compositionReadbackMapped,
		compositionReadbackExtent.width,
		compositionReadbackExtent.height,
        compositionReadbackExtent.width * 4u,
        { readback.x, readback.y, readback.width, readback.height });
}

std::vector<SystemBackdropRegion>
VulkanRenderer::collect_system_backdrop_regions(double renderTimeSeconds)
{
    const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eBackdropGeometry);
    if (!system_backdrop_available())
        return {};
    return vibrance::renderer::collect_backdrop_regions(renderer2DScene, renderTimeSeconds,
        { renderExtent.width, renderExtent.height }, { outputExtent.width, outputExtent.height });
}

void VulkanRenderer::apply_system_backdrop_regions(
	const std::vector<SystemBackdropRegion>& regions)
{
	const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eBackdropApply);
	if (!compositionPresenter.available())
	{
		return;
	}
	bool unchanged = regions.size() == appliedBackdropRegions.size();
	if (unchanged)
	{
		for (std::size_t index = 0u; index < regions.size(); ++index)
		{
			if (!same_backdrop_region(regions[index], appliedBackdropRegions[index]))
			{
				unchanged = false;
				break;
			}
		}
	}
	if (!unchanged && compositionPresenter.set_regions(regions))
	{
		const bool topologyChanged =
			regions.size() != appliedBackdropRegions.size() ||
			std::mismatch(
				regions.begin(),
				regions.end(),
				appliedBackdropRegions.begin(),
				[](const SystemBackdropRegion& left, const SystemBackdropRegion& right) {
					return left.material == right.material &&
						left.provider == right.provider &&
						left.shape == right.shape;
				}).first != regions.end();
		if (topologyChanged)
		{
			Logger::fetch_logger()->info(
				"Windows Composition backdrop regions applied: " +
				std::to_string(regions.size()) + ".");
		}
		appliedBackdropRegions = regions;
	}
	else if (!unchanged)
	{
		Logger::fetch_logger()->warning(
			"Windows Composition rejected the requested backdrop regions.");
	}
}

void VulkanRenderer::collect_gpu_render_timings(Frame& frame)
{
	if (!gpuTimestampDiagnosticsEnabled)
	{
		return;
	}
	Frame::GpuRenderTimings timings;
	if (!frame.take_completed_gpu_timings(timings))
	{
		return;
	}
	++diagnosticGpuSamples;
	diagnosticGpuTotalMilliseconds += timings.totalMilliseconds;
	diagnosticGpuRender2DMilliseconds += timings.render2DMilliseconds;
	diagnosticGpuCompositeMilliseconds += timings.compositeMilliseconds;
	diagnosticGpuOutputMilliseconds += timings.outputMilliseconds;
	diagnosticGpuMaxMilliseconds = std::max(
		diagnosticGpuMaxMilliseconds, timings.totalMilliseconds);
}

void VulkanRenderer::publish_completed_composition_frames()
{
	if (!compositionPresenter.available())
	{
		return;
	}
	for (std::size_t pending = 0u;
		pending < compositionFramePending.size(); ++pending)
	{
		if (!compositionFramePending[pending])
		{
			continue;
		}
		const VkResult fenceStatus = vkGetFenceStatus(
			logicalDevice,
			frames[pending].renderFinishedFence);
		if (fenceStatus == VK_NOT_READY)
		{
			continue;
		}
		if (fenceStatus != VK_SUCCESS)
		{
			logger->warning(
				"Windows Composition could not query a completed Vulkan frame.");
			compositionFramePending[pending] = false;
			continue;
		}

		const auto presentResult = vibrance::win32::present_completed_composition_frame(
			compositionFrameUploaded[pending],
			[&] {
				collect_gpu_render_timings(frames[pending]);
				return compositionPresenter.gpu_interop() ||
					upload_software_composition(compositionFrameBufferIndices[pending],
						frames[pending].compositionReadbackRect);
			},
			[&] {
				apply_system_backdrop_regions(frames[pending].compositionBackdropRegions);
			},
			[&] {
				const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::ePresent);
				return compositionPresenter.present(
					compositionFrameBufferIndices[pending],
					false,
					frames[pending].compositionContentRect,
					frames[pending].compositionDamageRect);
			});
		if (!presentResult)
		{
			compositionFramePending[pending] = false;
			compositionRecoveryPending = true;
			continue;
		}
		if (*presentResult == CompositionPresenter::PresentResult::eDeferred)
		{
			continue;
		}
		if (*presentResult == CompositionPresenter::PresentResult::eFailed)
		{
			logger->warning(
				"Windows Composition could not present a completed Vulkan frame.");
			compositionRecoveryPending = true;
		}
		else
		{
			consecutiveCompositionRecoveries = 0u;
		}
		compositionFramePending[pending] = false;
	}
}

bool VulkanRenderer::poll_pending_presentation()
{
#if defined(_WIN32)
	if (!rendererReady || compositionRecoveryPending || !compositionPresenter.available())
	{
		return false;
	}
	const auto pending = [&] {
		return std::any_of(compositionFramePending.begin(), compositionFramePending.end(),
			[](bool value) { return value; });
	};
	if (!pending())
	{
		return false;
	}


	publish_completed_composition_frames();
	return !compositionRecoveryPending && pending();
#else
	return false;
#endif
}

void VulkanRenderer::draw()
{
	const auto deviceLock = lock_device_queue();
    poll_retired_media_uploads();
	RendererDrawActivity activity;
	if (renderDiagnosticsEnabled)
	{
		const auto diagnosticsNow = std::chrono::steady_clock::now();
		if (renderDiagnosticsStart.time_since_epoch().count() == 0)
		{
			renderDiagnosticsStart = diagnosticsNow;
		}
		else if (diagnosticsNow - renderDiagnosticsStart >=
			std::chrono::seconds(1))
		{
			const double seconds = std::chrono::duration<double>(
				diagnosticsNow - renderDiagnosticsStart).count();
			std::string gpuDiagnostics;
			if (gpuTimestampDiagnosticsEnabled)
			{
				gpuDiagnostics = " GPU timestamps unavailable.";
				if (gpuTimestampDiagnosticsAvailable)
				{
					gpuDiagnostics = " Sampled GPU timings (1 in 16 submissions): no completed samples.";
					if (diagnosticGpuSamples > 0u)
					{
						const double samples = static_cast<double>(diagnosticGpuSamples);
						std::ostringstream timings;
						timings.setf(std::ios::fixed, std::ios::floatfield);
						timings.precision(3);
						timings << " Sampled GPU command buffer (1 in 16 submissions): "
							<< diagnosticGpuTotalMilliseconds / samples
							<< " ms mean, " << diagnosticGpuMaxMilliseconds
							<< " ms max, " << diagnosticGpuSamples << " samples; "
							<< "checkpoint means: 2D "
							<< diagnosticGpuRender2DMilliseconds / samples
							<< " ms, composite "
							<< diagnosticGpuCompositeMilliseconds / samples
							<< " ms, output copy "
							<< diagnosticGpuOutputMilliseconds / samples << " ms.";
						gpuDiagnostics = timings.str();
					}
				}
				gpuDiagnostics += " 2D cache rebuilds: " +
					std::to_string(diagnosticCacheRebuilds) +
					", cached batch replays: " +
					std::to_string(diagnosticCachedBatchReplays) +
					", dynamic batch replays: " +
					std::to_string(diagnosticDynamicBatchReplays) + ".";
				gpuDiagnostics += " Text glyphs/dispatches/batched dispatches: " +
					std::to_string(diagnosticTextGlyphs) + "/" +
					std::to_string(diagnosticTextDispatches) + "/" +
					std::to_string(diagnosticTextBatchDispatches) +
					"; layered barriers: " + std::to_string(diagnosticLayeredBarriers) + ".";
			}
			static constexpr std::array<const char*,
				static_cast<std::size_t>(RendererCpuPhase::eCount)> cpuPhaseNames {
				"retained check", "cadence check", "redraw check", "glyph scan",
				"Scene+command recording", "backdrop geometry", "interop acquire",
                "surface acquire", "queue submit", "GPU fence wait", "host upload", "backdrop apply", "present"
			};
			std::ostringstream cpuDiagnostics;
			cpuDiagnostics.setf(std::ios::fixed, std::ios::floatfield);
			cpuDiagnostics.precision(3);
			cpuDiagnostics << " CPU wall timings (mean/max ms, samples; frame pacing excluded): ";
			bool firstCpuPhase = true;
			for (std::size_t phase = 0u; phase < diagnosticCpuTimings.size(); ++phase)
			{
				const auto& timing = diagnosticCpuTimings[phase];
				if (timing.samples == 0u)
				{
					continue;
				}
				if (!firstCpuPhase)
				{
					cpuDiagnostics << "; ";
				}
				firstCpuPhase = false;
				cpuDiagnostics << cpuPhaseNames[phase] << ' '
					<< timing.totalMilliseconds / static_cast<double>(timing.samples)
					<< '/' << timing.maxMilliseconds << " ms, " << timing.samples;
			}
			if (firstCpuPhase)
			{
				cpuDiagnostics << "no samples";
			}
			cpuDiagnostics << '.';
			logger->info(
				"Renderer diagnostics " +
				std::to_string(framebufferWidth) + "x" +
				std::to_string(framebufferHeight) + ": " +
				std::to_string(static_cast<uint64_t>(
					diagnosticSubmissions / std::max(seconds, 0.001))) +
				" submissions/s, " +
				std::to_string(diagnosticDrawCalls) + " draw calls, " +
				std::to_string(diagnosticGenerationChanges) +
				" scene-generation changes, " +
				std::to_string(diagnosticContinuousRequests) +
				" continuous-redraw requests, " +
				std::to_string(diagnosticRetainedSyncRequests) +
                " retained-buffer sync requests; " + std::to_string(diagnosticReadbackBytes) +
                " host-readback bytes." + gpuDiagnostics + cpuDiagnostics.str());
			renderDiagnosticsStart = diagnosticsNow;
			diagnosticDrawCalls = 0u;
			diagnosticSubmissions = 0u;
            diagnosticReadbackBytes = 0u;
			diagnosticGenerationChanges = 0u;
			diagnosticContinuousRequests = 0u;
			diagnosticRetainedSyncRequests = 0u;
			diagnosticGpuSamples = 0u;
			diagnosticGpuTotalMilliseconds = 0.0;
			diagnosticGpuRender2DMilliseconds = 0.0;
			diagnosticGpuCompositeMilliseconds = 0.0;
			diagnosticGpuOutputMilliseconds = 0.0;
			diagnosticGpuMaxMilliseconds = 0.0;
			diagnosticCacheRebuilds = 0u;
			diagnosticCachedBatchReplays = 0u;
			diagnosticDynamicBatchReplays = 0u;
			diagnosticTextGlyphs = 0u;
			diagnosticTextDispatches = 0u;
			diagnosticTextBatchDispatches = 0u;
			diagnosticLayeredBarriers = 0u;
			diagnosticCpuTimings = {};
		}
		++diagnosticDrawCalls;
	}
	if (!rendererReady)
	{
		return;
	}

#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
	if (x11WindowShape && !x11WindowShape->apply_completed(logicalDevice))
	{
		return;
	}
#endif

	if (framebufferWidth == 0 || framebufferHeight == 0)
	{
		swapchain.outdated = true;
		return;
	}
	if (compositionRecoveryPending)
	{
		const auto now = std::chrono::steady_clock::now();
		if (now < nextCompositionRecoveryDeadline) return;



		compositionRecoveryPending = false;
		nextCompositionRecoveryDeadline = now + std::chrono::seconds(1);
		if (++consecutiveCompositionRecoveries >= 2u && compositionGpuInterop)
		{
			logger->warning("Windows Composition GPU sharing repeatedly stalled; using the asynchronous host-upload transport.");
			compositionGpuInterop = false;
		}
		(void)rebuild_composition_presenter();
		renderer2DScene.mark_dirty();
	}
	if (nativeSwapchainOutdated &&
		(!compositionPresenter.available() || !nativeTransparencyPrimed))
		swapchain.outdated = true;

	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eRetainedCheck);
		const double retainedTimeSeconds = std::chrono::duration<double>(
			std::chrono::steady_clock::now().time_since_epoch()).count();
		if (rendererHostUsesIdleEventWait && !swapchain.outdated && hasSubmittedFrame &&
			renderer2DScene.frame_generation() == lastSubmittedFrameGeneration &&
			!renderer2DScene.requires_continuous_redraw_since(retainedTimeSeconds,
				lastSubmittedRenderTimeSeconds, lastSubmittedFrameGeneration) &&
			(!compositionPresenter.available() || nativeTransparencyPrimed) &&
			std::none_of(compositionFramePending.begin(),
				compositionFramePending.end(), [](bool pending) { return pending; }))
		{



			activity.settled = true;
			return;
		}
	}

	if (targetFrameRate > 0u && !externallyPacedFrameActive)
	{
		const auto interval = std::chrono::duration_cast<std::chrono::steady_clock::duration>(
			std::chrono::duration<double>(1.0 / static_cast<double>(targetFrameRate)));
		auto now = std::chrono::steady_clock::now();
		if (nextFrameDeadline.time_since_epoch().count() != 0 && now < nextFrameDeadline)
		{
			wait_for_frame_deadline(nextFrameDeadline);
			now = std::chrono::steady_clock::now();
		}
		if (nextFrameDeadline.time_since_epoch().count() == 0 ||
			now - nextFrameDeadline > interval * 2)
		{
			nextFrameDeadline = now + interval;
		}
		else
		{
			nextFrameDeadline += interval;
		}
	}
	else
	{
		nextFrameDeadline = {};
	}

	if (swapchain.outdated) 
	{
		const bool retainNativeSurface = compositionPresenter.available() && nativeTransparencyPrimed;
		if (retainNativeSurface)
		{
			if (logicalDevice.waitIdle() != vk::Result::eSuccess) return;
			publish_completed_composition_frames();
			outputExtent = vk::Extent2D { framebufferWidth, framebufferHeight };
			nativeSwapchainOutdated = true;
			swapchain.outdated = false;
		}
		else
		{
			swapchain.rebuild(logicalDevice, physicalDevice, surface, framebufferWidth, framebufferHeight, transparentFramebuffer);
			if (!swapchain.chain || swapchain.images.empty())
			{
				if (!recreate_surface()) return;
				swapchain.rebuild(logicalDevice, physicalDevice, surface, framebufferWidth, framebufferHeight, transparentFramebuffer);
				if (!swapchain.chain || swapchain.images.empty()) return;
			}
			if (compositionPresenter.available()) publish_completed_composition_frames();
			outputExtent = swapchain.extent;
			nativeSwapchainOutdated = false;
		}
		renderExtent = choose_render_extent(outputExtent.width, outputExtent.height, maxRenderPixels);
		modelRenderExtent = hosted_3d_extent(renderExtent, renderer2DScene);
		if (requestedPresentationBackend == PresentationBackend::eWindowsCompositionD3D11)
		{
			rebuild_composition_presenter(true);
		}
		if (nativeSwapchainOutdated &&
			(!compositionPresenter.available() || !nativeTransparencyPrimed))
		{
			swapchain.outdated = true;
			return;
		}
		for (Frame& frame : frames)
		{
			frame.resize_resources(renderExtent, modelRenderExtent);
		}
		externalBackdropAvailable = false;
		renderer2DScene.mark_dirty();
		frameIndex = 0;
		hasSubmittedFrame = false;
		lastSubmittedFrameGeneration = 0u;
	}

	uint32_t frameCountLocal = static_cast<uint32_t>(frames.size());
	if (frameCountLocal == 0)
	{
		return;
	}

	const bool compositionAvailable = compositionPresenter.available();
	const bool compositionGpuPath =
		compositionAvailable && compositionPresenter.gpu_interop();
	const double schedulingTimeSeconds = std::chrono::duration<double>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
	uint32_t activeUiFrameRateLimit;
	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eCadenceCheck);
		activeUiFrameRateLimit =
			renderer2DScene.active_frame_rate_limit(schedulingTimeSeconds);
	}
	const uint32_t effectiveCompositionFrameRate = externallyPacedFrameActive ?
		externallyPacedFrameRate : activeUiFrameRateLimit > 0u ?
			std::min(compositionFrameRate, activeUiFrameRateLimit) :
			compositionFrameRate;
	if (targetFrameRate == 0u && !externallyPacedFrameActive)
	{



		const uint32_t maxUncappedPollRate = compositionAvailable ?
			std::clamp(effectiveCompositionFrameRate * 2u, 120u, 480u) : 2100u;
		const auto pollInterval =
			std::chrono::duration_cast<std::chrono::steady_clock::duration>(
				std::chrono::duration<double>(
					1.0 / static_cast<double>(maxUncappedPollRate)));
		auto pollNow = std::chrono::steady_clock::now();
		if (nextCompositionPollDeadline.time_since_epoch().count() != 0 &&
			pollNow < nextCompositionPollDeadline)
		{
			ensure_frame_timer_resolution();
			if (!wait_with_high_resolution_timer(nextCompositionPollDeadline))
			{
				std::this_thread::sleep_until(nextCompositionPollDeadline);
			}
			pollNow = std::chrono::steady_clock::now();
		}
		if (nextCompositionPollDeadline.time_since_epoch().count() == 0 ||
			pollNow - nextCompositionPollDeadline > pollInterval * 2)
		{
			nextCompositionPollDeadline = pollNow + pollInterval;
		}
		else
		{
			nextCompositionPollDeadline += pollInterval;
		}
	}
	else
	{
		nextCompositionPollDeadline = {};
	}

	bool submitCompositionFrame = false;
	if (compositionAvailable &&
		compositionPresenter.buffer_count() > 0u)
	{



		publish_completed_composition_frames();
		if (compositionRecoveryPending) return;







		if (std::any_of(
				compositionFramePending.begin(),
				compositionFramePending.end(),
				[](bool pending) { return pending; }))
		{
			return;
		}

		const auto compositionNow = std::chrono::steady_clock::now();




		if (externallyPacedFrameActive ||
			(targetFrameRate > 0u &&
				targetFrameRate <= effectiveCompositionFrameRate + 2u))
		{
			submitCompositionFrame = true;
			nextCompositionSubmitDeadline = {};
		}
		else if (nextCompositionSubmitDeadline.time_since_epoch().count() == 0 ||
			compositionNow >= nextCompositionSubmitDeadline)
		{
			submitCompositionFrame = true;
			const auto interval =
				std::chrono::duration_cast<std::chrono::steady_clock::duration>(
					std::chrono::duration<double>(
						1.0 / static_cast<double>(effectiveCompositionFrameRate)));
			if (nextCompositionSubmitDeadline.time_since_epoch().count() == 0 ||
				compositionNow - nextCompositionSubmitDeadline > interval * 2)
			{
				nextCompositionSubmitDeadline = compositionNow + interval;
			}
			else
			{


				nextCompositionSubmitDeadline += interval;
			}
		}




		if (!submitCompositionFrame)
		{
			return;
		}
	}
	else if (targetFrameRate == 0u && !externallyPacedFrameActive)
	{



		const auto now = std::chrono::steady_clock::now();
		if (nextNativeSubmitDeadline.time_since_epoch().count() != 0 &&
			now < nextNativeSubmitDeadline)
		{
			return;
		}
		const auto interval =
			std::chrono::duration_cast<std::chrono::steady_clock::duration>(
				std::chrono::duration<double>(
					1.0 / static_cast<double>(
						std::max(effectiveCompositionFrameRate, 30u))));
		nextNativeSubmitDeadline = now + interval;
	}
	else
	{
		nextNativeSubmitDeadline = {};
	}




	ensure_renderer2d_scene_glyphs();




	bool sceneHasModels = false;
	const vk::Extent2D desiredModelRenderExtent =
		hosted_3d_extent(renderExtent, renderer2DScene, &sceneHasModels);



	if (sceneHasModels && !ensure_model_pipelines()) return;
	if (desiredModelRenderExtent.width != modelRenderExtent.width ||
		desiredModelRenderExtent.height != modelRenderExtent.height)
	{
		modelRenderExtent = desiredModelRenderExtent;
		for (Frame& frame : frames)
		{
			frame.resize_resources(renderExtent, modelRenderExtent);
		}
		externalBackdropAvailable = false;
		renderer2DScene.mark_dirty();
		frameIndex = 0u;
		hasSubmittedFrame = false;
		lastSubmittedFrameGeneration = 0u;
	}

	const double renderTimeSeconds = std::chrono::duration<double>(
		std::chrono::steady_clock::now().time_since_epoch()).count();
	const uint64_t sceneFrameGeneration = renderer2DScene.frame_generation();
	const bool retainedCompositionBuffersNeedSync =
		compositionAvailable && compositionBufferDamage.has_pending();
	bool continuousRedrawRequired;
	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eRedrawCheck);
		continuousRedrawRequired =
			renderer2DScene.requires_continuous_redraw_since(renderTimeSeconds,
				lastSubmittedRenderTimeSeconds, lastSubmittedFrameGeneration);
	}
	if (renderDiagnosticsEnabled)
	{
		if (sceneFrameGeneration != diagnosticLastSceneGeneration)
		{
			diagnosticLastSceneGeneration = sceneFrameGeneration;
			++diagnosticGenerationChanges;
		}
		diagnosticContinuousRequests += continuousRedrawRequired ? 1u : 0u;
		diagnosticRetainedSyncRequests +=
			retainedCompositionBuffersNeedSync ? 1u : 0u;
	}
	if (hasSubmittedFrame &&
		sceneFrameGeneration == lastSubmittedFrameGeneration &&
		!continuousRedrawRequired &&
		(!compositionAvailable || nativeTransparencyPrimed))
	{





		activity.settled = true;
		return;
	}
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
	if (desktopBackdrop && !desktopBackdrop->frame_ready()) return;
#endif
	Frame& frame = frames[frameIndex];
    
	vk::Result fenceResult;
	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eFenceWait);
		fenceResult = logicalDevice.waitForFences(frame.renderFinishedFence, false,
			compositionAvailable || externallyPacedFrameActive ? 0u : UINT64_MAX);
	}
	if (fenceResult == vk::Result::eTimeout)
	{
		return;
	}
	if (fenceResult != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for fence.");
		return;
	}
	collect_gpu_render_timings(frame);
	try
	{
		frame.prepare_effect_resources();
	}
	catch (const std::exception& error)
	{
		logger->error(std::string("Could not allocate Vulkan effect targets: ") + error.what());
		rendererReady = false;
		return;
	}

	const bool clearNativeSurface =
		compositionAvailable && !nativeTransparencyPrimed;
	const bool presentNativeSurface =
		!compositionAvailable || clearNativeSurface;
	uint32_t imageIndex = 0;

	const bool useExternalBackdropUnderlay =
		externalBackdropAvailable &&
		swapchain.compositeAlpha == vk::CompositeAlphaFlagBitsKHR::eOpaque;
	uint32_t compositionBufferIndex = 0u;
	vk::Image compositionImage {};
	bool compositionBufferAcquired = false;
	bool compositionImageFirstUse = true;
	glm::uvec4 pendingCompositionDamageRect { 0u };
	if (compositionPresenter.available() && compositionPresenter.buffer_count() > 0u)
	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eInteropAcquire);
		const uint32_t compositionBufferCount =
			compositionPresenter.buffer_count();




		compositionBufferDamage.ensure_buffer_count(
			compositionBufferCount,
			glm::uvec4 { 0u, 0u, renderExtent.width, renderExtent.height });
		if (submitCompositionFrame)
		{
			const uint32_t bufferCount = compositionBufferCount;
			for (uint32_t offset = 0u; offset < bufferCount; ++offset)
			{
				const uint32_t candidate =
					(nextCompositionBufferIndex + offset) % bufferCount;
				bool reservedByVulkan = false;
				for (std::size_t pending = 0u;
					pending < compositionFramePending.size(); ++pending)
				{
					if (compositionFramePending[pending] &&
						compositionFrameBufferIndices[pending] == candidate)
					{
						reservedByVulkan = true;
						break;
					}
				}
				if (reservedByVulkan || !compositionPresenter.acquire(candidate))
				{
					continue;
				}

				compositionBufferIndex = candidate;
				compositionBufferAcquired = true;
				if (compositionGpuPath)
				{
					compositionImage = compositionPresenter.image(candidate);
				}
				compositionImageFirstUse = compositionPresenter.first_use(candidate);
				pendingCompositionDamageRect =
					compositionBufferDamage.pending_for(candidate);
				nextCompositionBufferIndex = (candidate + 1u) % bufferCount;
				break;
			}
		}
	}



	if (compositionAvailable && submitCompositionFrame &&
		(!compositionBufferAcquired ||
			(compositionGpuPath && !compositionImage)))
	{
		const auto now = std::chrono::steady_clock::now();
		if (compositionAcquireWaitSince.time_since_epoch().count() == 0)
			compositionAcquireWaitSince = now;
		else if (now - compositionAcquireWaitSince >= std::chrono::seconds(1))
		{
			logger->warning("Windows Composition shared buffers did not become available; recreating this window's presenter.");
			compositionRecoveryPending = true;
		}
		return;
	}
	compositionAcquireWaitSince = {};



	if (presentNativeSurface)
	{
		VkResult acquireResult;
		{
			const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eSurfaceAcquire);
			acquireResult = vkAcquireNextImageKHR(logicalDevice, swapchain.chain,
				externallyPacedFrameActive ? 0u : UINT64_MAX,
				frame.imageAcquiredSemaphore, VK_NULL_HANDLE, &imageIndex);
		}
		if (acquireResult == VK_NOT_READY || acquireResult == VK_TIMEOUT) return;
		if (acquireResult == VK_ERROR_OUT_OF_DATE_KHR)
		{
			swapchain.outdated = true;
			return;
		}
		if (acquireResult == VK_ERROR_SURFACE_LOST_KHR)
		{
			recreate_surface();
			return;
		}


		if (acquireResult == VK_SUBOPTIMAL_KHR) swapchain.outdated = true;
		else if (acquireResult != VK_SUCCESS)
		{
			logger->vulkan("Failed to acquire swapchain image. VkResult: " +
				std::to_string(static_cast<int>(acquireResult)));
			return;
		}
	}

	vk::Result result = logicalDevice.resetFences(frame.renderFinishedFence);
	if (result != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to reset fences.");
		return;
	}
	if (gpuTimestampDiagnosticsEnabled)
	{


		frame.set_gpu_timing_sample_enabled(
			gpuTimestampSubmissionIndex % kGpuTimestampSampleInterval == 0u);
	}
	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eCommandRecording);
		frame.record_command_buffer(
			imageIndex,
			renderTimeSeconds,
			externalBackdropAvailable,
			useExternalBackdropUnderlay,
			presentNativeSurface,
			clearNativeSurface,
			compositionImage,
			compositionBufferAcquired && !compositionGpuPath ?
				compositionReadbackBuffer : vk::Buffer {},
			compositionImageFirstUse,
			pendingCompositionDamageRect,
			graphicsQueueFamilyIndex,
			outputExtent
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
			, x11WindowShape.get()
#endif
		);
	}
	if (compositionBufferAcquired)
	{



		frame.compositionBackdropRegions =
			collect_system_backdrop_regions(renderTimeSeconds);
	}
	else
	{
		frame.compositionBackdropRegions.clear();
	}
	vk::SubmitInfo submitInfo = {};
	submitInfo.commandBufferCount = 1;
	submitInfo.pCommandBuffers = &frame.commandBuffer;
	submitInfo.waitSemaphoreCount = presentNativeSurface ? 1u : 0u;
	submitInfo.pWaitSemaphores = presentNativeSurface ?
		&frame.imageAcquiredSemaphore : nullptr;
	submitInfo.signalSemaphoreCount = presentNativeSurface ? 1u : 0u;
	const vk::Semaphore* presentationSemaphore = presentNativeSurface ?
		&swapchain.presentationSemaphores[imageIndex] : nullptr;
	submitInfo.pSignalSemaphores = presentationSemaphore;



	vk::PipelineStageFlags waitStage = vk::PipelineStageFlagBits::eTransfer;
	submitInfo.pWaitDstStageMask = &waitStage;

#if defined(_WIN32)



	vk::DeviceMemory compositionMemory {};
	const std::uint64_t compositionAcquireKey =
		VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY;
	const std::uint64_t compositionReleaseKey =
		VIBRANCE_COMPOSITION_VULKAN_RELEASE_KEY;
	const std::uint32_t compositionAcquireTimeout =
		VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_TIMEOUT_MS;
	vk::Win32KeyedMutexAcquireReleaseInfoKHR keyedMutexInfo = {};
	if (compositionImage)
	{
		compositionMemory = compositionPresenter.memory(compositionBufferIndex);
		if (!compositionMemory)
		{
			logger->warning(
				"Windows Composition buffer has no imported Vulkan memory.");
			return;
		}
		keyedMutexInfo.acquireCount = 1u;
		keyedMutexInfo.pAcquireSyncs = &compositionMemory;
		keyedMutexInfo.pAcquireKeys = &compositionAcquireKey;
		keyedMutexInfo.pAcquireTimeouts = &compositionAcquireTimeout;
		keyedMutexInfo.releaseCount = 1u;
		keyedMutexInfo.pReleaseSyncs = &compositionMemory;
		keyedMutexInfo.pReleaseKeys = &compositionReleaseKey;
		submitInfo.pNext = &keyedMutexInfo;
	}
#endif

	{
		const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eQueueSubmit);
		result = graphicsQueue.submit(submitInfo, frame.renderFinishedFence);
	}
	if (result != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to submit buffer to graphics queue.");
		return;
	}
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
	if (x11WindowShape)
	{
		x11WindowShape->submitted(frame.renderFinishedFence);
	}
#endif
	if (renderDiagnosticsEnabled)
	{
		++diagnosticSubmissions;
        diagnosticReadbackBytes += std::uint64_t(frame.compositionReadbackRect.z) *
            frame.compositionReadbackRect.w * 4u;
	}
	if (gpuTimestampDiagnosticsEnabled)
	{
		frame.mark_gpu_timing_submitted();
		++gpuTimestampSubmissionIndex;
		const auto diagnostics = frame.renderer2D.record_diagnostics();
		diagnosticCacheRebuilds += diagnostics.cacheRebuilds;
		diagnosticCachedBatchReplays += diagnostics.cachedBatchReplays;
		diagnosticDynamicBatchReplays += diagnostics.dynamicBatchReplays;
		diagnosticTextGlyphs += diagnostics.textGlyphs;
		diagnosticTextDispatches += diagnostics.textDispatches;
		diagnosticTextBatchDispatches += diagnostics.textBatchDispatches;
		diagnosticLayeredBarriers += diagnostics.layeredBarriers;
	}
	hasSubmittedFrame = true;
	lastSubmittedFrameGeneration = sceneFrameGeneration;
	lastSubmittedRenderTimeSeconds = renderTimeSeconds;
	if (compositionBufferAcquired)
	{
		compositionBufferDamage.commit(
			compositionBufferIndex,
			frame.compositionSceneDamageRect);
	}
	if (compositionBufferAcquired)
	{
		compositionPresenter.mark_used(compositionBufferIndex);
		if (frameIndex < compositionFramePending.size())
		{
			compositionFramePending[frameIndex] = true;
			compositionFrameUploaded[frameIndex] = false;
			compositionFrameBufferIndices[frameIndex] = compositionBufferIndex;
		}
	}

	if (presentNativeSurface)
	{
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
		if (desktopBackdrop && desktopBackdrop->available())
		{
			desktopBackdrop->update(collect_system_backdrop_regions(renderTimeSeconds),
				{ outputExtent.width, outputExtent.height }, [&] {
					return logicalDevice.waitForFences(frame.renderFinishedFence, false, UINT64_MAX) ==
						vk::Result::eSuccess;
				});
		}
#endif
		vk::PresentInfoKHR presentInfo = {};
		presentInfo.swapchainCount = 1;
		presentInfo.pSwapchains = &swapchain.chain;
		presentInfo.pImageIndices = &imageIndex;
		presentInfo.waitSemaphoreCount = 1;
		presentInfo.pWaitSemaphores = presentationSemaphore;
		VkPresentInfoKHR rawPresentInfo = presentInfo;
		VkResult presentResult;
		{
			const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::ePresent);
			presentResult = vkQueuePresentKHR(graphicsQueue, &rawPresentInfo);
		}
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
		if (desktopBackdrop && presentResult != VK_SUCCESS && presentResult != VK_SUBOPTIMAL_KHR)
			desktopBackdrop->presentation_failed();
#endif

		if (presentResult == VK_ERROR_OUT_OF_DATE_KHR ||
			presentResult == VK_SUBOPTIMAL_KHR)
		{
			swapchain.outdated = true;
			return;
		}
		if (presentResult == VK_ERROR_SURFACE_LOST_KHR)
		{
			recreate_surface();
			return;
		}
		if (presentResult != VK_SUCCESS)
		{
			logger->vulkan(
				"Failed to present swapchain image. VkResult: " +
				std::to_string(static_cast<int>(presentResult)));
			return;
		}
		if (clearNativeSurface)
		{
			nativeTransparencyPrimed = true;
		}
	}




	if (compositionBufferAcquired)
	{
		publish_completed_composition_frames();
	}

	frameIndex = (frameIndex + 1) % frameCountLocal;
}

bool VulkanRenderer::set_external_backdrop_rgba(
	uint32_t width,
	uint32_t height,
	const unsigned char* rgba,
	std::size_t byteCount)
{
	const auto deviceLock = lock_device_queue();
	if (!rendererReady || !logicalDevice || !allocator || !mainCommandBuffer || !graphicsQueue)
	{
		return false;
	}
	if (width == 0u || height == 0u || rgba == nullptr)
	{
		clear_external_backdrop();
		return false;
	}
	if (width != renderExtent.width || height != renderExtent.height)
	{
		logger->vulkan("Ignored external backdrop upload with mismatched extent " +
			std::to_string(width) + "x" + std::to_string(height) + ".");
		return false;
	}
	if (graphicsQueue.waitIdle() != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for the graphics queue before updating the external backdrop.");
		return false;
	}

	std::vector<StorageImage*> targets;
	targets.reserve(frames.size());
	try
	{
		for (Frame& frame : frames)
		{
			frame.prepare_external_backdrop();
			targets.push_back(frame.externalBackdropSurface);
		}
	}
	catch (const std::exception& error)
	{
		logger->vulkan(error.what());
		return false;
	}

	const bool uploadedAny = upload_rgba_to_images(
		allocator,
		mainCommandBuffer,
		graphicsQueue,
		targets,
		rgba,
		byteCount,
		"external backdrop");

	externalBackdropAvailable = uploadedAny;
	if (uploadedAny)
	{
		renderer2DScene.mark_dirty();
	}
	return uploadedAny;
}

void VulkanRenderer::clear_external_backdrop()
{
	if (!externalBackdropAvailable)
	{
		return;
	}
	externalBackdropAvailable = false;
	renderer2DScene.mark_dirty();
}

int VulkanRenderer::update_timing(double currentTimeSeconds)
{
	currentTime = currentTimeSeconds;
	double delta = currentTime - lastTime;

	if (delta >= 1) 
    {
		int framerate{ std::max(1, int(numFrames / delta)) };
		lastTime = currentTime;
		numFrames = -1;
		frameTime = float(1000.0 / framerate);
		numFrames++;
		return framerate;
	}

	numFrames++;
	return 0;
}

bool VulkanRenderer::recreate_surface()
{
	if (!createSurface || !instance)
	{
		logger->vulkan("Cannot recreate Vulkan surface without a surface callback.");
		return false;
	}

	if (logicalDevice && logicalDevice.waitIdle() != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for device idle before recreating the surface.");
		return false;
	}

	if (logicalDevice)
	{
		swapchain.destroy(logicalDevice);
	}

	if (surface)
	{
		instance.destroySurfaceKHR(surface);
		surface = nullptr;
	}

	VkSurfaceKHR rawSurface = VK_NULL_HANDLE;
	if (createSurface(instance, surfaceUserData, &rawSurface) != 0 || rawSurface == VK_NULL_HANDLE)
	{
		logger->vulkan("Failed to recreate Vulkan surface.");
		return false;
	}

	surface = rawSurface;
	swapchain.outdated = true;
	logger->vulkan("Recreated Vulkan surface.");
	return true;
}

void VulkanRenderer::resize(uint32_t width, uint32_t height)
{
	if (framebufferWidth == width && framebufferHeight == height) return;

	framebufferWidth = width;
	framebufferHeight = height;
	renderExtent = choose_render_extent(width, height, maxRenderPixels);
	swapchain.outdated = true;
}

Model3DHandle VulkanRenderer::load_model_3d(const std::filesystem::path& path)
{
	const auto deviceLock = lock_device_queue();
	Model3DHandle handle = {};
	if (!logicalDevice || !allocator || !mainCommandBuffer || !graphicsQueue)
	{
		logger->vulkan("Cannot load 3D model before the renderer is ready.");
		return handle;
	}


	if (!ensure_model_pipelines())
	{
		logger->error("The graphics driver could not initialise the hosted 3D pipelines.");
		return handle;
	}

	const std::filesystem::path absolutePath = std::filesystem::absolute(path).lexically_normal();
	const std::string cacheKey =
		absolutePath.string() + "|" + resource_file_cache_version(absolutePath);
	if (const auto existing = modelIdsByPath.find(cacheKey); existing != modelIdsByPath.end())
	{
		const auto modelIt = modelAssets.find(existing->second);
		if (modelIt != modelAssets.end())
		{
			const StorageBuffer& buffer = modelIt->second.buffer;
			handle.id = existing->second;
			handle.firstTriangle = 0u;
			handle.triangleCount = buffer.triangleCount;
			return handle;
		}
	}

	if (graphicsQueue.waitIdle() != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for the graphics queue before loading a 3D model.");
		return handle;
	}

	for (Frame& frame : frames)
		if (!frame.prepare_hosted_3d()) return handle;

	auto& materialPool = descriptorPools[DescriptorScope::eModel3DTexture];
	if (!materialPool)
	{
		std::array<vk::DescriptorType, 5> materialDescriptors;
		materialDescriptors.fill(vk::DescriptorType::eCombinedImageSampler);
		materialPool = make_descriptor_pool(logicalDevice, kMaxModel3DMaterialSets,
			materialDescriptors.size(), materialDescriptors.data(), deviceDeletionQueue);
		if (!materialPool) return handle;
	}

	Model3DAsset asset = load_gltf_mesh(
		absolutePath,
		allocator,
		vmaDeletionQueue,
		deviceDeletionQueue,
		mainCommandBuffer,
		graphicsQueue,
		logicalDevice,
		materialPool,
		descriptorSetLayouts[DescriptorScope::eModel3DTexture]);
	if (!asset.valid())
	{
		logger->vulkan("3D model upload produced no drawable triangles: " + absolutePath.string());
		return handle;
	}

	const uint32_t modelId = nextModelId++;
	const StorageBuffer& buffer = asset.buffer;
	handle.id = modelId;
	handle.firstTriangle = 0u;
	handle.triangleCount = buffer.triangleCount;
	modelAssets.emplace(modelId, std::move(asset));
	modelIdsByPath.emplace(cacheKey, modelId);
	logger->vulkan("Registered app-owned 3D model " + absolutePath.string() +
		" as handle " + std::to_string(modelId) + " with " +
		std::to_string(handle.triangleCount) + " triangles.");
	return handle;
}

Media2DHandle VulkanRenderer::load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options)
{
	const auto deviceLock = lock_device_queue();
	Media2DHandle handle = {};
	if (!logicalDevice || !allocator || !mainCommandBuffer || !graphicsQueue)
	{
		logger->vulkan("Cannot load 2D media before the renderer is ready.");
		return handle;
	}

	const std::filesystem::path absolutePath = std::filesystem::absolute(path).lexically_normal();
	const std::string cacheKey = media_2d_cache_key(absolutePath, options);
	if (const auto existing = mediaIdsByPath.find(cacheKey); existing != mediaIdsByPath.end())
	{
		const auto mediaIt = mediaAssets.find(existing->second);
		if (mediaIt != mediaAssets.end())
		{
			return mediaIt->second.handle();
		}
	}

	if (graphicsQueue.waitIdle() != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for the graphics queue before loading 2D media.");
		return handle;
	}

	const uint32_t mediaId = nextMediaId++;
	Media2DAsset asset = {};
	handle = load_media_2d_asset(
		absolutePath,
		options,
		mediaId,
		allocator,
		vmaDeletionQueue,
		deviceDeletionQueue,
		mainCommandBuffer,
		graphicsQueue,
		logicalDevice,
		descriptorPools[DescriptorScope::eMediaTexture],
		descriptorSetLayouts[DescriptorScope::eMediaTexture],
		asset);
	if (!handle.valid())
	{
		return {};
	}

	mediaAssets.emplace(mediaId, std::move(asset));
	mediaIdsByPath.emplace(cacheKey, mediaId);
	renderer2DScene.mark_dirty();
	return handle;
}

Media2DUploadResult VulkanRenderer::upload_media_2d(
    const PreparedMedia2D& prepared, uint32_t maxFrameUploads)
{
	const auto deviceLock = lock_device_queue();
    poll_retired_media_uploads();
    if (!prepared.valid() || !logicalDevice || !allocator || !graphicsQueue)
        return { {}, true };
    const auto& key = prepared.cache_key();
    if (const auto cached = mediaIdsByPath.find(key); cached != mediaIdsByPath.end())
    {
        if (const auto asset = mediaAssets.find(cached->second); asset != mediaAssets.end())
        {
            const auto handle = asset->second.handle();


            cancel_media_2d_upload(prepared);
            return { handle, true };
        }
    }
    if (maxFrameUploads == 0u) return {};
    auto position = pendingMediaUploads.find(key);
    if (position == pendingMediaUploads.end())
    {
        const auto bytes = prepared_media_2d_upload_bytes(prepared);
        if (bytes > PreparedMediaUploadBudget::limit) return { {}, true };


        if (preparedMediaBudget.activeUploads >= PreparedMediaUploadBudget::maximumActiveUploads ||
            bytes > PreparedMediaUploadBudget::limit - preparedMediaBudget.reservedBytes) return {};
        position = pendingMediaUploads.try_emplace(key).first;
        position->second.reservedBytes = bytes;
        (void)preparedMediaBudget.reserve(bytes);
    }
    auto& pending = position->second;
    if (pending.cancelled) return {};
    const uint32_t id = pending.asset.id != 0u ? pending.asset.id : nextMediaId++;
    const auto result = upload_prepared_media_2d_asset_async(prepared, maxFrameUploads, id,
        allocator, logicalDevice, graphicsQueue, graphicsQueueFamilyIndex,
        descriptorSetLayouts[DescriptorScope::eMediaTexture], pending);
    if (!result.finished) return result;
    if (!result.handle.valid())
    {
        cancel_media_2d_upload(prepared);
        return result;
    }
    const auto asset = mediaAssets.emplace(result.handle.id, std::move(pending.asset)).first;
    pending.publishedAsset = &asset->second;
    mediaIdsByPath.emplace(key, result.handle.id);
    pending.published = true;
    preparedMediaBudget.release(pending.reservedBytes);
    pending.reservedBytes = 0u;


    renderer2DScene.mark_dirty();
    return result;
}

void VulkanRenderer::cancel_media_2d_upload(const PreparedMedia2D& prepared)
{
    const auto found = pendingMediaUploads.find(prepared.cache_key());
    if (found == pendingMediaUploads.end() || found->second.published) return;
    found->second.cancelled = true;
    hasRetiredPreparedMediaUploads = true;
    poll_retired_media_uploads();
}

void VulkanRenderer::poll_retired_media_uploads()
{
    if (!hasRetiredPreparedMediaUploads) return;
    hasRetiredPreparedMediaUploads = false;
    for (auto position = pendingMediaUploads.begin(); position != pendingMediaUploads.end();)
    {
        auto& pending = position->second;
        if (!pending.cancelled) { ++position; continue; }
        if (!prepared_media_2d_upload_retired(logicalDevice, pending))
        {
            hasRetiredPreparedMediaUploads = true;
            ++position;
            continue;
        }
        const auto publishedId = pending.publishedAsset ? pending.publishedAsset->id : 0u;
        const auto reserved = pending.reservedBytes;
        release_prepared_media_2d_upload(allocator, logicalDevice, pending);
        if (publishedId != 0u) mediaAssets.erase(publishedId);
        preparedMediaBudget.release(reserved);
        position = pendingMediaUploads.erase(position);
    }
}

void VulkanRenderer::clear_pending_media_uploads()
{


    for (auto& [key, pending] : pendingMediaUploads)
        release_prepared_media_2d_upload(allocator, logicalDevice, pending);
    pendingMediaUploads.clear();
    preparedMediaBudget = {};
    hasRetiredPreparedMediaUploads = false;
}

bool VulkanRenderer::set_present_mode(RendererPresentMode mode)
{
	if (swapchain.presentModePreference == mode)
	{
		return true;
	}

	swapchain.presentModePreference = mode;
	if (rendererReady)
	{
		swapchain.outdated = true;
	}
	return true;
}

RendererPresentMode VulkanRenderer::present_mode_preference() const
{
	return swapchain.presentModePreference;
}

RendererPresentMode VulkanRenderer::active_present_mode() const
{
	return swapchain.activePresentMode;
}

std::vector<RendererPresentMode> VulkanRenderer::available_present_modes() const
{
	return swapchain.supportedPresentModes;
}

void VulkanRenderer::set_target_frame_rate(uint32_t frameRate)
{
	targetFrameRate = std::min(frameRate, 1000u);
	nextFrameDeadline = {};
	nextCompositionSubmitDeadline = {};
	nextCompositionPollDeadline = {};
	nextNativeSubmitDeadline = {};
	nextCompositionBufferIndex = 0u;
}

uint32_t VulkanRenderer::target_frame_rate() const
{
	return targetFrameRate;
}

uint32_t VulkanRenderer::recommended_ui_update_rate() const
{
	if (externallyPacedFrameActive)
	{
		return std::clamp(externallyPacedFrameRate, 1u, 1000u);
	}
	uint32_t visibleRate = targetFrameRate;
	if (compositionPresenter.available())
	{
		const uint32_t displayRate = std::max(compositionFrameRate, 30u);
		visibleRate = visibleRate > 0u ?
			std::min(visibleRate, displayRate) : displayRate;
	}
	else if (visibleRate == 0u)
	{


		visibleRate = 180u;
	}



	return std::clamp(visibleRate, 60u, 240u);
}

AudioClipHandle VulkanRenderer::load_audio_clip(const std::filesystem::path& path)
{
	return audioEngine.load_clip(path);
}

AudioEngine& VulkanRenderer::audio()
{
	return audioEngine;
}

const AudioEngine& VulkanRenderer::audio() const
{
	return audioEngine;
}

bool VulkanRenderer::replace_font_atlas(const std::filesystem::path& path,
	const Renderer2DFontAtlasLoadOptions& options)
{
	const auto deviceLock = lock_device_queue();
	auto resources = std::make_unique<FontImage>();
	resources->allocator = allocator;
	resources->device = logicalDevice;
	Renderer2DFontAtlas replacement;
	replacement.set_pixel_scale(renderer2DFontAtlas.opticalPixelScale);
	try
	{
		const bool loaded = replacement.load_from_file(path, options, allocator, mainCommandBuffer,
			graphicsQueue, logicalDevice, resources->allocations, resources->views);
		resources->image.reset(replacement.image());
		if (!loaded) return false;
	}
	catch (const std::exception& error)
	{
		resources->image.reset(replacement.image());
		logger->vulkan(error.what());
		return false;
	}

	for (Frame& frame : frames) frame.set_font_atlas_image(replacement.image());
	renderer2DFontAtlas = std::move(replacement);
	fontImage = std::move(resources);
	return true;
}

bool VulkanRenderer::load_renderer2d_font(const std::filesystem::path& path)
{
	Renderer2DFontAtlasLoadOptions options = {};
	return load_renderer2d_font(path, options);
}

bool VulkanRenderer::load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options)
{
	return load_renderer2d_font_internal(path, options, true);
}

bool VulkanRenderer::load_renderer2d_font_internal(
	const std::filesystem::path& path,
	const Renderer2DFontAtlasLoadOptions& options,
	bool explicitRequest)
{
	if (!logicalDevice || !allocator || !mainCommandBuffer || !graphicsQueue)
	{
		logger->vulkan("Cannot load Renderer2D font before the renderer is ready.");
		return false;
	}

	if (graphicsQueue.waitIdle() != vk::Result::eSuccess)
	{
		logger->vulkan("Failed to wait for the graphics queue before loading a Renderer2D font.");
		return false;
	}

	if (!replace_font_atlas(path, options))
	{
		logger->vulkan("Renderer2D font atlas is using its fallback texture.");
		return false;
	}

	renderer2DFontPath = path;
	renderer2DFontOptions = options;
	if (explicitRequest)
	{


		attemptedRenderer2DCodepoints.clear();
		lastRenderer2DGlyphScanGeneration = UINT64_MAX;
		hasRenderer2DTextFingerprint = false;
	}




	refresh_localised_texts();
	auto textView = renderer2DScene.registry().view<TextComponent>(entt::exclude<LocalisedTextComponent>);
	textView.each([this](entt::entity entity, TextComponent&) {
		apply_font_layout(
			renderer2DFontAtlas,
			renderer2DScene.registry(),
			entity);
	});
	renderer2DScene.mark_dirty();
	return true;
}

void VulkanRenderer::ensure_renderer2d_scene_glyphs()
{
	const auto cpuTiming = measure_cpu_phase(RendererCpuPhase::eGlyphScan);
	const uint64_t sceneGeneration = renderer2DScene.frame_generation();
	if (sceneGeneration == lastRenderer2DGlyphScanGeneration ||
		renderer2DFontPath.empty() ||
		!renderer2DFontAtlas.loaded())
	{
		return;
	}
	lastRenderer2DGlyphScanGeneration = sceneGeneration;

	auto textView = renderer2DScene.registry().view<TextComponent>();
	uint64_t textFingerprint = 1469598103934665603ull;
	textView.each([&](entt::entity, const TextComponent& text) {
		textFingerprint ^= static_cast<uint64_t>(text.text.size());
		textFingerprint *= 1099511628211ull;
		for (const unsigned char byte : text.text)
		{
			textFingerprint ^= static_cast<uint64_t>(byte);
			textFingerprint *= 1099511628211ull;
		}
	});
	if (hasRenderer2DTextFingerprint &&
		textFingerprint == lastRenderer2DTextFingerprint)
	{
		return;
	}
	lastRenderer2DTextFingerprint = textFingerprint;
	hasRenderer2DTextFingerprint = true;

	std::string literalPreloadText;
	std::size_t newCodepointCount = 0u;
	textView.each([&](entt::entity, const TextComponent& text) {
		bool appendText = false;
		for (const uint32_t codepoint :
			renderer2DFontAtlas.missing_codepoints(text.text))
		{
			if (attemptedRenderer2DCodepoints.insert(codepoint).second)
			{
				appendText = true;
				++newCodepointCount;
			}
		}
		if (!appendText)
		{
			return;
		}
		if (!literalPreloadText.empty())
		{
			literalPreloadText.push_back('\n');
		}
		literalPreloadText += text.text;
	});

	if (literalPreloadText.empty())
	{
		return;
	}

	Renderer2DFontAtlasLoadOptions expandedOptions = renderer2DFontOptions;
	if (!expandedOptions.preloadText.empty())
	{
		expandedOptions.preloadText.push_back('\n');
	}
	expandedOptions.preloadText += literalPreloadText;



	expandedOptions.requireRequestedGlyphs = false;
	logger->vulkan(
		"Expanding Renderer2D font atlas for " +
		std::to_string(newCodepointCount) +
		" code points discovered in scene text.");
	load_renderer2d_font_internal(
		renderer2DFontPath,
		expandedOptions,
		false);
	lastRenderer2DGlyphScanGeneration = renderer2DScene.frame_generation();
}

bool VulkanRenderer::load_localisation_directory(const std::filesystem::path& directory)
{
	const bool loaded = localisation_.load_directory(directory);
	if (loaded)
	{
		refresh_localised_texts();
	}
	return loaded;
}

bool VulkanRenderer::load_localisation_directories(
	const std::vector<std::filesystem::path>& directories)
{
	localisation_.clear();
	bool loadedAny = false;
	bool mergeExisting = false;
	for (const std::filesystem::path& directory : directories)
	{
		const bool loaded = localisation_.load_directory(directory, mergeExisting);
		loadedAny = loaded || loadedAny;
		mergeExisting = mergeExisting || loaded;
	}
	if (loadedAny)
	{
		refresh_localised_texts();
	}
	return loadedAny;
}

bool VulkanRenderer::set_locale(const std::string& localeValue)
{
	if (!localisation_.set_locale(localeValue))
	{
		return false;
	}
	renderer2DScene.registry().ctx().insert_or_assign(UiLayoutDirectionComponent {
        ui_locale_layout_direction(localisation_.locale()) });
	renderer2DScene.mark_dirty();
	refresh_localised_texts();
	return true;
}

std::string VulkanRenderer::locale() const
{
	return localisation_.locale();
}

std::string VulkanRenderer::resolve_text(const Text& text) const
{
	return localisation_.resolve(text);
}

RenderBackend VulkanRenderer::render_backend() const
{
	return renderBackend;
}

PresentationBackend VulkanRenderer::presentation_backend() const
{
	return activePresentationBackend;
}

bool VulkanRenderer::system_backdrop_available() const
{
#ifdef VIBRANCE_HAS_DESKTOP_BACKDROP
	if (desktopBackdrop && desktopBackdrop->available()) return true;
#endif
	return compositionPresenter.available();
}

bool VulkanRenderer::ready() const
{
	return rendererReady;
}

std::string VulkanRenderer::vulkan_api_version() const
{
	if (!physicalDevice)
	{
		return {};
	}
	const std::uint32_t version = physicalDevice.getProperties().apiVersion;
	return std::to_string(vk::apiVersionMajor(version)) + "." +
		std::to_string(vk::apiVersionMinor(version)) + "." +
		std::to_string(vk::apiVersionPatch(version));
}

Localisation& VulkanRenderer::localisation()
{
	return localisation_;
}

const Localisation& VulkanRenderer::localisation() const
{
	return localisation_;
}

void VulkanRenderer::refresh_localised_texts()
{
	auto view = renderer2DScene.registry().view<TextComponent, LocalisedTextComponent>();
	bool refreshedAny = false;
	view.each([this, &refreshedAny](entt::entity entity, TextComponent& text, const LocalisedTextComponent& localised) {
		text.text = localisation_.resolve(localised.value);
		apply_font_layout(
			renderer2DFontAtlas,
			renderer2DScene.registry(),
			entity);
		renderer2DScene.mark_dirty(entity);
		refreshedAny = true;
	});
	if (refreshedAny)
	{
		renderer2DScene.mark_dirty();
	}
}

uint32_t VulkanRenderer::render_width() const
{
	return renderExtent.width;
}

uint32_t VulkanRenderer::render_height() const
{
	return renderExtent.height;
}

Renderer2DScene& VulkanRenderer::renderer2d_scene()
{
	return renderer2DScene;
}

const Renderer2DScene& VulkanRenderer::renderer2d_scene() const
{
	return renderer2DScene;
}

Renderer2DFontAtlas& VulkanRenderer::renderer2d_font_atlas()
{
	return renderer2DFontAtlas;
}

const Renderer2DFontAtlas& VulkanRenderer::renderer2d_font_atlas() const
{
	return renderer2DFontAtlas;
}

VulkanRenderer::~VulkanRenderer()
{
	auto deviceLock = lock_device_queue();
	if (logicalDevice && graphicsQueue)
	{
		vk::Result result = graphicsQueue.waitIdle();
		if (result != vk::Result::eSuccess)
		{
			logger->vulkan("Failed to wait for queue to idle.");
		}
	}


	compositionPresenter.shutdown(logicalDevice);
	destroy_composition_readback();
#ifdef VIBRANCE_HAS_X11_WINDOW_SHAPE
	x11WindowShape.reset();
#endif

    logger->vulkan("Exiting application.");

    clear_pending_media_uploads();

    while (vmaDeletionQueue.size() > 0) 
    {
		vmaDeletionQueue.back()(allocator);
		vmaDeletionQueue.pop_back();
	}

	for (auto &f : frames) f.free_resources();
	fontImage.reset();

	if (logicalDevice) swapchain.destroy(logicalDevice);

    while (deviceDeletionQueue.size() > 0) 
    {
		deviceDeletionQueue.back()(logicalDevice);
		deviceDeletionQueue.pop_back();
	}

	if (deviceLock.owns_lock()) deviceLock.unlock();
	deviceResources.reset();
    while (instanceDeletionQueue.size() > 0)
    {
        instanceDeletionQueue.back()(instance);
        instanceDeletionQueue.pop_back();
    }
}

std::string Engine::graphics_api_version() const { return impl->graphics_api_version(); }

#if defined(_WIN32)
std::string_view Engine::renderer_failure_reason() const { return impl->failure_reason(); }
#endif
