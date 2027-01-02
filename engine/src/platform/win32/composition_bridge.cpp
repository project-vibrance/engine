// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#if defined(_WIN32)

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <initguid.h>

#include "composition_bridge_abi.h"
#include "composition_region_effects.h"
#include "composition_raw_backdrop_clip.h"
#include "composition_present_retry.h"
#include "composition_upload.h"
#include "composition_damage.h"
#include "composition_copy_diagnostics.h"
#include "liquid_glass_d3d11.h"
#include "liquid_glass_dwm_protocol.h"
#include "liquid_glass_dwm_security.h"
#include "liquid_glass_service_session.h"
#include "liquid_glass_dwm_windows10_layout.h"
#include "private_composition_19041.h"
#include "system_backdrop_policy.h"
#include "windows_version.h"
#include "../../../include/vibranceUI/graphics/liquid_glass_profile.h"

#include <DispatcherQueue.h>
#include <d2d1_2.h>
#include <d2d1helper.h>
#include <d2d1effects.h>
#include <d3d11_4.h>
#include <dwmapi.h>
#include <dxgi1_4.h>
#include <windows.graphics.effects.interop.h>
#include <windows.graphics.interop.h>
#include <windows.ui.composition.interop.h>

#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Graphics.Effects.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Composition.Desktop.h>
#include <winrt/Windows.UI.Composition.h>
#include <winrt/base.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>




#if !defined(DWMWA_USE_HOSTBACKDROPBRUSH)
#define DWMWA_USE_HOSTBACKDROPBRUSH static_cast<DWMWINDOWATTRIBUTE>(17)
#endif
#if !defined(DWMWA_SYSTEMBACKDROP_TYPE)
#define DWMWA_SYSTEMBACKDROP_TYPE static_cast<DWMWINDOWATTRIBUTE>(38)
enum DWM_SYSTEMBACKDROP_TYPE
{
    DWMSBT_AUTO = 0,
    DWMSBT_NONE = 1,
    DWMSBT_MAINWINDOW = 2,
    DWMSBT_TRANSIENTWINDOW = 3,
    DWMSBT_TABBEDWINDOW = 4
};
#endif

namespace abi_effects = ABI::Windows::Graphics::Effects;
namespace composition = winrt::Windows::UI::Composition;
namespace effects = winrt::Windows::Graphics::Effects;
namespace private_composition = vibrance::directx::private_composition_19041;


template <>
inline constexpr winrt::guid winrt::impl::guid_v<
    abi_effects::IGraphicsEffectD2D1Interop> {
    0x2FC57384,
    0xA068,
    0x44D7,
    { 0xA3, 0x31, 0x30, 0x98, 0x2F, 0xCF, 0x71, 0x77 }
};

namespace
{
    constexpr UINT kSharedTextureMiscFlags =
        D3D11_RESOURCE_MISC_SHARED_NTHANDLE |
        D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX;
    static_assert(
        (kSharedTextureMiscFlags & D3D11_RESOURCE_MISC_SHARED_NTHANDLE) != 0u);
    static_assert(
        (kSharedTextureMiscFlags & D3D11_RESOURCE_MISC_SHARED_KEYEDMUTEX) != 0u);
    static_assert(
        (kSharedTextureMiscFlags & D3D11_RESOURCE_MISC_SHARED) == 0u);

thread_local std::string lastCompositionError;

constexpr HRESULT windowAlreadyComposed =
    static_cast<HRESULT>(0x88980800u);

std::mutex activeCompositionWindowsMutex;
std::unordered_set<HWND> activeCompositionWindows;
using vibrance::win32::windows_build_number;

bool liquid_extension_disabled()
{
    const auto build = windows_build_number();
#if defined(_M_ARM64)
    constexpr std::uint32_t machine = IMAGE_FILE_MACHINE_ARM64;
#else
    constexpr std::uint32_t machine = IMAGE_FILE_MACHINE_AMD64;
#endif
    USHORT processMachine = 0, nativeMachine = 0;
    if (!IsWow64Process2(GetCurrentProcess(), &processMachine, &nativeMachine) ||
        nativeMachine != machine ||
        !vibrance::win32::liquid_dwm_native_hooks_allowed(build, machine)) return true;


    wchar_t value[16] {};
    GetEnvironmentVariableW(L"VIBRANCE_DISABLE_LIQUID_DWM_EXTENSION", value,
        ARRAYSIZE(value));
    return _wcsicmp(value, L"1") == 0 || _wcsicmp(value, L"true") == 0;
}

bool claim_composition_window(HWND window)
{
    std::lock_guard<std::mutex> lock(activeCompositionWindowsMutex);
    return window && activeCompositionWindows.insert(window).second;
}

void release_composition_window(HWND window) noexcept
{
    std::lock_guard<std::mutex> lock(activeCompositionWindowsMutex);
    activeCompositionWindows.erase(window);
}

void set_last_error(const char* stage, const winrt::hresult_error& error)
{
    lastCompositionError = std::string(stage) + ": " +
        winrt::to_string(error.message()) + " (HRESULT " +
        std::to_string(static_cast<std::int32_t>(error.code())) + ")";
}

winrt::Windows::UI::Color color(
    float red,
    float green,
    float blue,
    float alpha)
{
    const auto byte = [](float value) {
        return static_cast<std::uint8_t>(
            std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    return { byte(alpha), byte(red), byte(green), byte(blue) };
}





class SquircleGeometrySource :
    public winrt::implements<
        SquircleGeometrySource,
        winrt::Windows::Graphics::IGeometrySource2D,
        ABI::Windows::Graphics::IGeometrySource2DInterop>
{
public:
    SquircleGeometrySource(
        float width,
        float height,
        float topLeftRadius,
        float topRightRadius,
        float bottomRightRadius,
        float bottomLeftRadius,
        float amount,
        float power,
        ID2D1Factory* factory = nullptr) :
        width_(std::max(width, 0.0f)),
        height_(std::max(height, 0.0f)),
        topLeftRadius_(topLeftRadius),
        topRightRadius_(topRightRadius),
        bottomRightRadius_(bottomRightRadius),
        bottomLeftRadius_(bottomLeftRadius),
        amount_(std::clamp(amount, 0.0f, 1.0f)),
        power_(std::clamp(power, 2.0f, 5.0f))
    {
        if (factory) factory_.copy_from(factory);
        else winrt::check_hresult(D2D1CreateFactory(
            D2D1_FACTORY_TYPE_MULTI_THREADED, factory_.put()));
    }

    HRESULT STDMETHODCALLTYPE GetGeometry(ID2D1Geometry** value) noexcept override
    {
        return create_geometry(factory_.get(), value);
    }

    HRESULT STDMETHODCALLTYPE TryGetGeometryUsingFactory(
        ID2D1Factory* factory,
        ID2D1Geometry** value) noexcept override
    {
        return create_geometry(factory, value);
    }

private:
    float corner_distance(float xDirection, float yDirection, float radius) const noexcept
    {
        if (radius <= 0.0f)
        {
            return 0.0f;
        }
        const float x = std::abs(xDirection);
        const float y = std::abs(yDirection);
        const float effectivePower = 2.0f + (power_ - 2.0f) * amount_;
        const float powered = std::pow(
            std::pow(x, effectivePower) + std::pow(y, effectivePower),
            1.0f / effectivePower);
        const float mixedNorm = (1.0f - amount_) + amount_ * powered;
        return radius / std::max(mixedNorm, 0.0001f);
    }

    HRESULT create_geometry(ID2D1Factory* factory, ID2D1Geometry** value) const noexcept
    {
        if (!value)
        {
            return E_POINTER;
        }
        *value = nullptr;
        if (!factory || width_ <= 0.0f || height_ <= 0.0f)
        {
            return E_INVALIDARG;
        }

        winrt::com_ptr<ID2D1PathGeometry> geometry;
        HRESULT result = factory->CreatePathGeometry(geometry.put());
        if (FAILED(result))
        {
            return result;
        }
        winrt::com_ptr<ID2D1GeometrySink> sink;
        result = geometry->Open(sink.put());
        if (FAILED(result))
        {
            return result;
        }

        constexpr std::uint32_t segmentsPerCorner = 24u;
        constexpr float halfPi = 1.57079632679489661923f;
        const float maximum = std::min(width_, height_) * 0.5f;
        const float topLeft = std::clamp(topLeftRadius_, 0.0f, maximum);
        const float topRight = std::clamp(topRightRadius_, 0.0f, maximum);
        const float bottomRight = std::clamp(bottomRightRadius_, 0.0f, maximum);
        const float bottomLeft = std::clamp(bottomLeftRadius_, 0.0f, maximum);
        const auto point = [](float x, float y) {
            return D2D1::Point2F(x, y);
        };
        const auto add_corner = [this, &sink](
            float centerX,
            float centerY,
            float radius,
            auto direction) {
            for (std::uint32_t index = 1u; index <= segmentsPerCorner; ++index)
            {
                const float angle = halfPi *
                    static_cast<float>(index) /
                    static_cast<float>(segmentsPerCorner);
                const auto [xDirection, yDirection] = direction(angle);
                const float distance = corner_distance(xDirection, yDirection, radius);
                sink->AddLine(D2D1::Point2F(
                    centerX + xDirection * distance,
                    centerY + yDirection * distance));
            }
        };

        sink->SetFillMode(D2D1_FILL_MODE_WINDING);
        sink->BeginFigure(point(topLeft, 0.0f), D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(point(width_ - topRight, 0.0f));
        add_corner(width_ - topRight, topRight, topRight, [](float angle) {
            return std::pair { std::sin(angle), -std::cos(angle) };
        });
        sink->AddLine(point(width_, height_ - bottomRight));
        add_corner(width_ - bottomRight, height_ - bottomRight, bottomRight, [](float angle) {
            return std::pair { std::cos(angle), std::sin(angle) };
        });
        sink->AddLine(point(bottomLeft, height_));
        add_corner(bottomLeft, height_ - bottomLeft, bottomLeft, [](float angle) {
            return std::pair { -std::sin(angle), std::cos(angle) };
        });
        sink->AddLine(point(0.0f, topLeft));
        add_corner(topLeft, topLeft, topLeft, [](float angle) {
            return std::pair { -std::cos(angle), -std::sin(angle) };
        });
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        result = sink->Close();
        if (FAILED(result))
        {
            return result;
        }
        *value = geometry.detach();
        return S_OK;
    }

    float width_ = 0.0f;
    float height_ = 0.0f;
    float topLeftRadius_ = 0.0f;
    float topRightRadius_ = 0.0f;
    float bottomRightRadius_ = 0.0f;
    float bottomLeftRadius_ = 0.0f;
    float amount_ = 1.0f;
    float power_ = 4.0f;
    winrt::com_ptr<ID2D1Factory> factory_;
};




class BackdropGeometrySource :
    public winrt::implements<BackdropGeometrySource,
        winrt::Windows::Graphics::IGeometrySource2D,
        ABI::Windows::Graphics::IGeometrySource2DInterop>
{
public:
    BackdropGeometrySource(const VibranceCompositionRegion& region,
        float horizontalPadding) :
        region_(region),
        horizontalPadding_(horizontalPadding)
    {


        static thread_local winrt::com_ptr<ID2D1Factory> sharedFactory;
        if (!sharedFactory) winrt::check_hresult(D2D1CreateFactory(
            D2D1_FACTORY_TYPE_MULTI_THREADED, sharedFactory.put()));
        factory_ = sharedFactory;
        geometry_ = create_geometry(factory_.get());
    }

    HRESULT STDMETHODCALLTYPE GetGeometry(ID2D1Geometry** value) noexcept override
    {
        if (!value) return E_POINTER;
        geometry_.copy_to(value);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE TryGetGeometryUsingFactory(
        ID2D1Factory* factory, ID2D1Geometry** value) noexcept override
    {
        if (!value) return E_POINTER;
        *value = nullptr;
        if (!factory) return E_INVALIDARG;
        try
        {
            if (factory == factory_.get()) geometry_.copy_to(value);
            else create_geometry(factory).copy_to(value);
            return S_OK;
        }
        catch (...) { return winrt::to_hresult(); }
    }

private:
    static winrt::com_ptr<ID2D1Geometry> combine(ID2D1Factory* factory,
        ID2D1Geometry* left, ID2D1Geometry* right, D2D1_COMBINE_MODE mode)
    {
        winrt::com_ptr<ID2D1PathGeometry> path;
        winrt::check_hresult(factory->CreatePathGeometry(path.put()));
        winrt::com_ptr<ID2D1GeometrySink> sink;
        winrt::check_hresult(path->Open(sink.put()));
        winrt::check_hresult(left->CombineWithGeometry(right, mode, nullptr, 0.05f, sink.get()));
        winrt::check_hresult(sink->Close());
        return path.as<ID2D1Geometry>();
    }

    static winrt::com_ptr<ID2D1Geometry> leaf(ID2D1Factory* factory,
        const VibranceCompositionContour& contour)
    {
        const float width = std::max(contour.width, 0.0f);
        const float height = std::max(contour.height, 0.0f);
        if (contour.shape == 0u)
        {
            winrt::com_ptr<ID2D1RectangleGeometry> rectangle;
            winrt::check_hresult(factory->CreateRectangleGeometry(
                D2D1::RectF(0, 0, width, height), rectangle.put()));
            return rectangle.as<ID2D1Geometry>();
        }
        if (contour.shape == 2u)
        {
            winrt::com_ptr<ID2D1EllipseGeometry> ellipse;
            winrt::check_hresult(factory->CreateEllipseGeometry(D2D1::Ellipse(
                D2D1::Point2F(width * 0.5f, height * 0.5f),
                width * 0.5f, height * 0.5f), ellipse.put()));
            return ellipse.as<ID2D1Geometry>();
        }
        if (contour.shape == 5u)
        {
            winrt::com_ptr<ID2D1PathGeometry> path;
            winrt::check_hresult(factory->CreatePathGeometry(path.put()));
            winrt::com_ptr<ID2D1GeometrySink> sink;
            winrt::check_hresult(path->Open(sink.put()));
            sink->SetFillMode(D2D1_FILL_MODE_WINDING);
            for (const auto& profile : vibrance::win32::composition_bridge_clip_profiles(
                width, height, contour.notchAmount))
            {
                if (profile.size() < 2u) continue;
                sink->BeginFigure(D2D1::Point2F(profile.front()[0],
                    height * 0.5f - profile.front()[1]), D2D1_FIGURE_BEGIN_FILLED);
                for (const auto& point : profile) sink->AddLine(
                    D2D1::Point2F(point[0], height * 0.5f - point[1]));
                for (auto point = profile.rbegin(); point != profile.rend(); ++point)
                    sink->AddLine(D2D1::Point2F((*point)[0], height * 0.5f + (*point)[1]));
                sink->EndFigure(D2D1_FIGURE_END_CLOSED);
            }
            winrt::check_hresult(sink->Close());
            return path.as<ID2D1Geometry>();
        }
        const float maximum = std::min(width, height) * 0.5f;
        const auto radius = [maximum, &contour](float value) {
            return std::clamp(value > 0.0f ? value : contour.cornerRadius, 0.0f, maximum);
        };
        const float notch = contour.shape == 4u && contour.notchAmount > 0.01f ?
            std::clamp(contour.notchAmount, 0.0f, 1.0f) : 0.0f;
        const float topScale = 1.0f - std::clamp(notch / 0.85f, 0.0f, 1.0f);
        const float amount = contour.shape >= 3u ? std::max(contour.squircleAmount, notch) : 0.0f;
        const float uniform = radius(contour.cornerRadius);
        auto source = winrt::make_self<SquircleGeometrySource>(width, height,
            (notch > 0 ? uniform : radius(contour.topLeftRadius)) * topScale,
            (notch > 0 ? uniform : radius(contour.topRightRadius)) * topScale,
            notch > 0 ? uniform : radius(contour.bottomRightRadius),
            notch > 0 ? uniform : radius(contour.bottomLeftRadius),
            amount, contour.squirclePower, factory);
        winrt::com_ptr<ID2D1Geometry> body;
        winrt::check_hresult(source->GetGeometry(body.put()));



        if (notch > 0.85f)
        {
            const float depth = contour.notchDepth > 0.5f ? contour.notchDepth :
                std::clamp(height * 0.62f, 0.0f, 92.0f);
            const float target = std::clamp(depth * 0.18f, 0.0f, height * 0.5f);
            const float progress = std::clamp((notch - 0.85f) / 0.15f, 0.0f, 1.0f);
            const float factor = std::clamp(height * 0.5f / std::max(target, 0.001f), 0.0f, 1.0f) * progress;
            const float flare = target * factor * factor;
            if (flare > 0.05f)
            {
                winrt::com_ptr<ID2D1RectangleGeometry> bar;
                winrt::check_hresult(factory->CreateRectangleGeometry(
                    D2D1::RectF(-flare, 0, width + flare, flare), bar.put()));
                winrt::com_ptr<ID2D1Geometry> cap = bar.as<ID2D1Geometry>();
                for (float x : { -flare, width + flare })
                {
                    winrt::com_ptr<ID2D1EllipseGeometry> cutout;
                    winrt::check_hresult(factory->CreateEllipseGeometry(D2D1::Ellipse(
                        D2D1::Point2F(x, flare), flare, flare), cutout.put()));
                    cap = combine(factory, cap.get(), cutout.get(), D2D1_COMBINE_MODE_EXCLUDE);
                }
                body = combine(factory, body.get(), cap.get(), D2D1_COMBINE_MODE_UNION);
            }
        }
        return body;
    }

    static winrt::com_ptr<ID2D1Geometry> placed_leaf(ID2D1Factory* factory,
        const VibranceCompositionContour& contour)
    {
        auto geometry = leaf(factory, contour);
        if (contour.x == 0.0f && contour.y == 0.0f) return geometry;
        winrt::com_ptr<ID2D1TransformedGeometry> translated;
        winrt::check_hresult(factory->CreateTransformedGeometry(geometry.get(),
            D2D1::Matrix3x2F::Translation(contour.x, contour.y), translated.put()));
        return translated.as<ID2D1Geometry>();
    }

    winrt::com_ptr<ID2D1Geometry> create_geometry(ID2D1Factory* factory) const
    {
        std::array<winrt::com_ptr<ID2D1Geometry>, 3> leaves;
        std::array<ID2D1Geometry*, 3> pointers {};
        const unsigned count = std::clamp(region_.contourCount, 1u, 3u);
        if (region_.contourCount == 0u)
        {
            VibranceCompositionContour contour {};
            contour.width = region_.width; contour.height = region_.height;
            contour.cornerRadius = region_.cornerRadius;
            contour.topLeftRadius = region_.topLeftRadius; contour.topRightRadius = region_.topRightRadius;
            contour.bottomRightRadius = region_.bottomRightRadius; contour.bottomLeftRadius = region_.bottomLeftRadius;
            contour.squircleAmount = region_.squircleAmount; contour.squirclePower = region_.squirclePower;
            contour.notchAmount = region_.notchAmount; contour.notchDepth = region_.notchDepth;
            contour.shape = region_.shape;
            leaves[0] = leaf(factory, contour);
        }
        else for (unsigned index = 0; index < count; ++index)
            leaves[index] = placed_leaf(factory, region_.contours[index]);
        for (unsigned index = 0; index < count; ++index) pointers[index] = leaves[index].get();
        winrt::com_ptr<ID2D1GeometryGroup> group;
        winrt::check_hresult(factory->CreateGeometryGroup(D2D1_FILL_MODE_WINDING,
            pointers.data(), count, group.put()));
        winrt::com_ptr<ID2D1Geometry> result = group.as<ID2D1Geometry>();
        if (region_.contourCount != 0u)
        {



            winrt::com_ptr<ID2D1RectangleGeometry> bounds;
            winrt::check_hresult(factory->CreateRectangleGeometry(D2D1::RectF(
                -horizontalPadding_, 0, region_.width + horizontalPadding_,
                region_.height), bounds.put()));
            result = combine(factory, result.get(), bounds.get(), D2D1_COMBINE_MODE_INTERSECT);
        }
        if (region_.hasExclusion != 0u)
        {
            const auto exclusion = placed_leaf(factory, region_.exclusion);
            result = combine(factory, result.get(), exclusion.get(), D2D1_COMBINE_MODE_EXCLUDE);
        }
        return result;
    }

    VibranceCompositionRegion region_ {};
    float horizontalPadding_ = 0.0f;
    winrt::com_ptr<ID2D1Factory> factory_;
    winrt::com_ptr<ID2D1Geometry> geometry_;
};

class GraphicsEffectBase
{
public:
    explicit GraphicsEffectBase(effects::IGraphicsEffectSource source) :
        source_(std::move(source))
    {
    }

    winrt::hstring Name() const
    {
        return name_;
    }

    void Name(const winrt::hstring& value)
    {
        name_ = value;
    }

protected:
    HRESULT source_at(
        UINT index,
        abi_effects::IGraphicsEffectSource** destination) noexcept
    {
        if (!destination)
        {
            return E_POINTER;
        }
        *destination = nullptr;
        if (index != 0u || !source_)
        {
            return E_INVALIDARG;
        }
        return winrt::get_unknown(source_)->QueryInterface(
            __uuidof(abi_effects::IGraphicsEffectSource),
            reinterpret_cast<void**>(destination));
    }

    static HRESULT source_count(UINT* count) noexcept
    {
        if (!count)
        {
            return E_POINTER;
        }
        *count = 1u;
        return S_OK;
    }

    winrt::hstring name_;
    effects::IGraphicsEffectSource source_ { nullptr };
};

struct GaussianBlurEffect :
    GraphicsEffectBase,
    winrt::implements<
        GaussianBlurEffect,
        effects::IGraphicsEffect,
        effects::IGraphicsEffectSource,
        abi_effects::IGraphicsEffectD2D1Interop>
{
    GaussianBlurEffect(
        effects::IGraphicsEffectSource source,
        float amount) :
        GraphicsEffectBase(std::move(source)),
        amount_(std::clamp(amount, 0.0f, 250.0f))
    {
        name_ = L"GaussianBlur";
    }

    winrt::hstring Name() const { return GraphicsEffectBase::Name(); }
    void Name(const winrt::hstring& value) { GraphicsEffectBase::Name(value); }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override
    {
        if (!id)
        {
            return E_POINTER;
        }
        *id = CLSID_D2D1GaussianBlur;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(
        LPCWSTR name,
        UINT* index,
        abi_effects::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override
    {
        if (!name || !index || !mapping)
        {
            return E_POINTER;
        }
        if (std::wcscmp(name, L"BlurAmount") == 0)
        {
            *index = D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION;
            *mapping = abi_effects::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
            return S_OK;
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override
    {
        if (!count)
        {
            return E_POINTER;
        }
        *count = 3u;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetProperty(
        UINT index,
        ABI::Windows::Foundation::IPropertyValue** value) noexcept override
    {
        if (!value)
        {
            return E_POINTER;
        }
        *value = nullptr;
        winrt::Windows::Foundation::IPropertyValue property { nullptr };
        if (index == D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION)
        {
            property = winrt::Windows::Foundation::PropertyValue::CreateSingle(amount_)
                .as<winrt::Windows::Foundation::IPropertyValue>();
        }
        else if (index == D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION)
        {
            property = winrt::Windows::Foundation::PropertyValue::CreateUInt32(
                static_cast<std::uint32_t>(D2D1_GAUSSIANBLUR_OPTIMIZATION_BALANCED))
                .as<winrt::Windows::Foundation::IPropertyValue>();
        }
        else if (index == D2D1_GAUSSIANBLUR_PROP_BORDER_MODE)
        {
            property = winrt::Windows::Foundation::PropertyValue::CreateUInt32(
                static_cast<std::uint32_t>(D2D1_BORDER_MODE_HARD))
                .as<winrt::Windows::Foundation::IPropertyValue>();
        }
        else
        {
            return E_INVALIDARG;
        }
        *value = reinterpret_cast<ABI::Windows::Foundation::IPropertyValue*>(
            winrt::detach_abi(property));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSource(
        UINT index,
        abi_effects::IGraphicsEffectSource** source) noexcept override
    {
        return source_at(index, source);
    }

    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override
    {
        return source_count(count);
    }

private:
    float amount_ = 0.0f;
};

struct SaturationEffect :
    GraphicsEffectBase,
    winrt::implements<
        SaturationEffect,
        effects::IGraphicsEffect,
        effects::IGraphicsEffectSource,
        abi_effects::IGraphicsEffectD2D1Interop>
{
    SaturationEffect(
        effects::IGraphicsEffectSource source,
        float saturation) :
        GraphicsEffectBase(std::move(source)),
        saturation_(std::clamp(saturation, 0.0f, 2.0f))
    {
        name_ = L"Saturation";
    }

    winrt::hstring Name() const { return GraphicsEffectBase::Name(); }
    void Name(const winrt::hstring& value) { GraphicsEffectBase::Name(value); }

    HRESULT STDMETHODCALLTYPE GetEffectId(GUID* id) noexcept override
    {
        if (!id)
        {
            return E_POINTER;
        }
        *id = CLSID_D2D1Saturation;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetNamedPropertyMapping(
        LPCWSTR name,
        UINT* index,
        abi_effects::GRAPHICS_EFFECT_PROPERTY_MAPPING* mapping) noexcept override
    {
        if (!name || !index || !mapping)
        {
            return E_POINTER;
        }
        if (std::wcscmp(name, L"Saturation") == 0)
        {
            *index = D2D1_SATURATION_PROP_SATURATION;
            *mapping = abi_effects::GRAPHICS_EFFECT_PROPERTY_MAPPING_DIRECT;
            return S_OK;
        }
        return E_INVALIDARG;
    }

    HRESULT STDMETHODCALLTYPE GetPropertyCount(UINT* count) noexcept override
    {
        if (!count)
        {
            return E_POINTER;
        }
        *count = 1u;
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetProperty(
        UINT index,
        ABI::Windows::Foundation::IPropertyValue** value) noexcept override
    {
        if (!value)
        {
            return E_POINTER;
        }
        *value = nullptr;
        if (index != D2D1_SATURATION_PROP_SATURATION)
        {
            return E_INVALIDARG;
        }
        auto property =
            winrt::Windows::Foundation::PropertyValue::CreateSingle(saturation_)
                .as<winrt::Windows::Foundation::IPropertyValue>();
        *value = reinterpret_cast<ABI::Windows::Foundation::IPropertyValue*>(
            winrt::detach_abi(property));
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE GetSource(
        UINT index,
        abi_effects::IGraphicsEffectSource** source) noexcept override
    {
        return source_at(index, source);
    }

    HRESULT STDMETHODCALLTYPE GetSourceCount(UINT* count) noexcept override
    {
        return source_count(count);
    }

private:
    float saturation_ = 1.0f;
};

struct CompositionDevice
{
    LUID adapter {};
    winrt::com_ptr<ID3D11Device5> device;
    winrt::com_ptr<ID3D11DeviceContext4> context;
};

class CompositionBridge
{
    static constexpr std::size_t liquidColumns = 20u;
    static constexpr std::size_t liquidRows = 8u;

    struct LiquidTile
    {
        composition::CompositionSurfaceBrush brush { nullptr };
        composition::SpriteVisual visual { nullptr };
    };

    struct RegionVisualState
    {
        VibranceCompositionRegion descriptor {};
        composition::ContainerVisual container { nullptr };
        composition::ContainerVisual materialContainer { nullptr };
        composition::SpriteVisual materialVisual { nullptr };
        composition::SpriteVisual rawBackdropVisual { nullptr };
        composition::CompositionClip rawBackdropClip { nullptr };
        composition::ContainerVisual rawBackdropContainer { nullptr };
        composition::SpriteVisual liquidSourceVisual { nullptr };
        composition::ContainerVisual liquidLensContainer { nullptr };
        composition::CompositionVisualSurface liquidSurface { nullptr };
        std::vector<LiquidTile> liquidTiles;
        std::vector<composition::CompositionLinearGradientBrush> liquidViewportMasks;
        composition::SpriteVisual tintVisual { nullptr };
        composition::CompositionLinearGradientBrush viewportMaskBrush { nullptr };
        bool materialInset = false;
        bool shaderOnly = false;
        bool rimClockRunning = false;
        float stoppedClockOpacity = -1.0f;
        std::uint32_t shaderSlot = vibrance::win32::liquidDwmRegionSlots;
    };

    struct LiquidRegionBinding
    {
        std::uint64_t identity = 0u;
        std::uint64_t regionId = 0u;
        vibrance::win32::LiquidDwmRegion* view = nullptr;
        std::uint32_t slot = vibrance::win32::liquidDwmRegionSlots;
    };

public:
    explicit CompositionBridge(const VibranceCompositionCreateInfo& info) :
        window_(static_cast<HWND>(info.window)),
        width_(info.width),
        height_(info.height),
        bufferCount_(info.bufferCount),
        transparentFramebuffer_(
            (info.flags &
                VIBRANCE_COMPOSITION_CREATE_TRANSPARENT_FRAMEBUFFER) != 0u),
        cpuUpload_(
            (info.flags & VIBRANCE_COMPOSITION_CREATE_CPU_UPLOAD) != 0u),
        windowClaimed_(claim_composition_window(window_))
    {
        adapterLuid_.LowPart = info.adapterLuidLow;
        adapterLuid_.HighPart = info.adapterLuidHigh;
    }

    ~CompositionBridge()
    {
        for (const auto& binding : liquidRegionBindings_)
            release_liquid_region(binding);
        liquidRegionBindings_.clear();
        refresh_liquid_region_alias();
        if (liquidRegionTable_)
        {
            UnmapViewOfFile(liquidRegionTable_);
        }
        if (liquidRegionMapping_)
        {
            CloseHandle(liquidRegionMapping_);
        }
        if (uiCpuView_) UnmapViewOfFile(uiCpuView_);
        if (uiCpuMapping_) CloseHandle(uiCpuMapping_);
        release_composition_target();
        content_ = nullptr;
        drawingSurface_ = nullptr;
        graphicsDevice_ = nullptr;
        regions_ = nullptr;
        root_ = nullptr;
        rawBackdropEffectFactory_ = nullptr;
        compositor_ = nullptr;
        privateCompositorPartner_ = nullptr;
        d2dDevice_ = nullptr;
        d2dFactory_ = nullptr;
        dispatcherController_ = nullptr;

        if (hostBackdropEnabled_ && window_)
        {
            const BOOL disabled = FALSE;
            DwmSetWindowAttribute(
                window_,
                DWMWA_USE_HOSTBACKDROPBRUSH,
                &disabled,
                sizeof(disabled));
        }

        queries_.clear();
        for (HANDLE handle : uiMirrorHandles_)
        {
            if (handle) CloseHandle(handle);
        }
        uiMirrorMutexes_ = {};
        uiMirrorTextures_ = {};
        sharedMutexes_.clear();
        sharedTextures_.clear();
        backBuffers_.clear();
        backBufferContentRects_.clear();
        presentDamage_.reset();
        swapchain3_ = nullptr;
        swapchain_ = nullptr;
        if (frameLatencyWaitableObject_)
        {
            CloseHandle(frameLatencyWaitableObject_);
            frameLatencyWaitableObject_ = nullptr;
        }
        context_ = nullptr;
        device_ = nullptr;
        sharedDevice_.reset();
        for (HANDLE handle : sharedHandles_)
        {
            if (handle)
            {
                CloseHandle(handle);
            }
        }
        sharedHandles_.clear();
        if (apartmentOwned_)
        {
            winrt::uninit_apartment();
        }
        if (windowClaimed_)
        {
            release_composition_window(window_);
            windowClaimed_ = false;
        }
    }

    bool initialise(
        VibranceCompositionBuffer* outputBuffers,
        std::uint32_t outputCount)
    {
        lastCompositionError.clear();
        if (!windowClaimed_)
        {
            lastCompositionError =
                "another vibranceUI Composition presenter already owns this HWND";
            return false;
        }
        if (!window_ || width_ == 0u || height_ == 0u ||
            bufferCount_ < 2u || bufferCount_ > VIBRANCE_COMPOSITION_MAX_BUFFERS ||
            outputCount < bufferCount_)
        {
            lastCompositionError = "invalid creation parameters";
            return false;
        }

        try
        {
            initialise_dispatcher();
        }
        catch (const winrt::hresult_error& error)
        {
            set_last_error("DispatcherQueue initialisation", error);
            return false;
        }
        catch (const std::exception& error)
        {
            lastCompositionError = std::string("DispatcherQueue initialisation: ") +
                error.what();
            return false;
        }
        catch (...)
        {
            lastCompositionError = "DispatcherQueue initialisation: unknown error";
            return false;
        }
        if (!initialise_d3d())
        {
            if (lastCompositionError.empty())
            {
                lastCompositionError = "D3D11/DXGI initialisation failed";
            }
            return false;
        }
        if (!validate_window_redirection_for_transparency())
        {
            return false;
        }
        try
        {
            if (!initialise_composition())
            {
                if (lastCompositionError.empty())
                {
                    lastCompositionError =
                        "Windows.UI.Composition initialisation failed";
                }
                return false;
            }
        }
        catch (const winrt::hresult_error& error)
        {
            set_last_error("Windows.UI.Composition initialisation", error);
            return false;
        }
        catch (const std::exception& error)
        {
            lastCompositionError = std::string("Windows.UI.Composition initialisation: ") +
                error.what();
            return false;
        }
        catch (...)
        {
            lastCompositionError = "Windows.UI.Composition initialisation: unknown error";
            return false;
        }

        for (std::uint32_t index = 0u; index < bufferCount_; ++index)
        {
            outputBuffers[index].structSize = sizeof(VibranceCompositionBuffer);
            outputBuffers[index].index = index;
            outputBuffers[index].sharedHandle = sharedHandles_[index];
        }
        return true;
    }

    bool resize(std::uint32_t width, std::uint32_t height,
        VibranceCompositionBuffer* outputBuffers, std::uint32_t outputCount)
    {
        if (!width || !height || !outputBuffers || outputCount < bufferCount_ || !device_)
            return false;
        try
        {
            VibranceCompositionCreateInfo info {};
            info.width = width;
            info.height = height;
            info.bufferCount = bufferCount_;
            if (cpuUpload_) info.flags = VIBRANCE_COMPOSITION_CREATE_CPU_UPLOAD;
            CompositionBridge replacement(info);
            replacement.device_ = device_;
            replacement.context_ = context_;
            winrt::com_ptr<IDXGIFactory2> factory;
            winrt::check_hresult(CreateDXGIFactory2(0u, __uuidof(IDXGIFactory2), factory.put_void()));
            if (!replacement.initialise_buffers(factory.get())) return false;
            winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionSurface> surface;
            winrt::check_hresult(compositor_.as<ABI::Windows::UI::Composition::ICompositorInterop>()->
                CreateCompositionSurfaceForSwapChain(replacement.swapchain_.get(), surface.put()));
            pendingSurface_ = surface.as<composition::ICompositionSurface>();

            std::swap(width_, replacement.width_);
            std::swap(height_, replacement.height_);
            std::swap(swapchain_, replacement.swapchain_);
            std::swap(swapchain3_, replacement.swapchain3_);
            std::swap(backBuffers_, replacement.backBuffers_);
            std::swap(backBufferContentRects_, replacement.backBufferContentRects_);
            std::swap(sharedTextures_, replacement.sharedTextures_);
            std::swap(sharedMutexes_, replacement.sharedMutexes_);
            std::swap(sharedHandles_, replacement.sharedHandles_);
            std::swap(queries_, replacement.queries_);
            std::swap(queryPending_, replacement.queryPending_);
            std::swap(frameLatencyWaitableObject_, replacement.frameLatencyWaitableObject_);
            presentDamage_.reset();
            presentRetry_ = {};
            presentStall_ = {};
            latencyHint_ = {};
            frameLatencyReady_ = false;
            cpuUploadPixels_.clear();
            cpuUploadDamage_ = {};
            cpuUploadConverter_ = {};
            pendingPresentBackBuffer_ = 0;
            pendingPresentDamage_ = {};
            reset_liquid_ui_transport();
            pendingRegions_.clear();
            pendingRegionsValid_ = true;
            for (std::uint32_t index = 0; index < bufferCount_; ++index)
            {
                outputBuffers[index].structSize = sizeof(VibranceCompositionBuffer);
                outputBuffers[index].index = index;
                outputBuffers[index].sharedHandle = sharedHandles_[index];
            }
            return true;
        }
        catch (const winrt::hresult_error& error)
        {
            set_last_error("resize composition buffers", error);
            return false;
        }
        catch (...)
        {
            lastCompositionError = "resize composition buffers: unknown exception";
            return false;
        }
    }

    bool acquire(std::uint32_t index)
    {
        if (index >= queries_.size())
        {
            return false;
        }
        if (queryPending_[index])
        {
            const HRESULT result = context_->GetData(queries_[index].get(),
                nullptr, 0u, D3D11_ASYNC_GETDATA_DONOTFLUSH);
            if (result != S_OK) return false;
            queryPending_[index] = false;
        }
        if (cpuUpload_) return true;
        if (index >= sharedMutexes_.size() || !sharedMutexes_[index]) return false;





        if (sharedMutexes_[index]->AcquireSync(
                VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY, 0u) != S_OK)
            return false;
        return SUCCEEDED(sharedMutexes_[index]->ReleaseSync(
            VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY));
    }

    bool set_shared_sources(void* const* handles, std::uint32_t count)
    {
        if (!cpuUpload_ || !handles || count != sharedTextures_.size() || !device_) return false;
        std::vector<winrt::com_ptr<ID3D11Texture2D>> sources(count);
        for (std::uint32_t index = 0u; index < count; ++index)
        {
            if (!handles[index] || queryPending_[index] ||
                FAILED(device_->OpenSharedResource1(handles[index], __uuidof(ID3D11Texture2D),
                    sources[index].put_void()))) return false;
            D3D11_TEXTURE2D_DESC description {};
            sources[index]->GetDesc(&description);
            if (description.Width != width_ || description.Height != height_ ||
                description.Format != DXGI_FORMAT_B8G8R8A8_UNORM || description.SampleDesc.Count != 1u ||
                description.MipLevels != 1u || description.ArraySize != 1u) return false;
        }
        sharedTextures_.swap(sources);
        return true;
    }

    bool upload(
        std::uint32_t index,
        const VibranceCompositionUploadInfo* uploadInfo)
    {
        lastCompositionError.clear();
        if (!cpuUpload_ || index >= sharedTextures_.size() || !context_ ||
            !uploadInfo ||
            uploadInfo->structSize < VIBRANCE_COMPOSITION_UPLOAD_BASE_SIZE ||
            !uploadInfo->pixels || uploadInfo->width == 0u ||
            uploadInfo->height == 0u ||
            static_cast<std::uint64_t>(uploadInfo->rowPitch) <
                static_cast<std::uint64_t>(uploadInfo->width) * 4u)
        {
            lastCompositionError = "invalid CPU Composition upload parameters";
            return false;
        }

        if (!sharedTextures_[index] && !create_source_texture(index)) return false;

        const std::size_t destinationRowPitch =
            static_cast<std::size_t>(width_) * 4u;
        cpuUploadPixels_.resize(
            destinationRowPitch * static_cast<std::size_t>(height_));
        const auto* source = static_cast<const std::uint8_t*>(
            uploadInfo->pixels);




        vibrance::win32::CompositionUploadRect sourceDamage {};
        if (uploadInfo->structSize >= sizeof(VibranceCompositionUploadInfo))
            sourceDamage = {uploadInfo->damageX, uploadInfo->damageY,
                uploadInfo->damageWidth, uploadInfo->damageHeight};
        const auto damage = cpuUploadDamage_.prepare(index,
            uploadInfo->width, uploadInfo->height, width_, height_, sourceDamage);
        if (damage.empty()) return true;
        cpuUploadConverter_.convert(cpuUploadPixels_.data(), destinationRowPitch,
            width_, height_, source, uploadInfo->rowPitch,
            uploadInfo->width, uploadInfo->height, damage);

        D3D11_BOX box {};
        box.left = damage.x;
        box.top = damage.y;
        box.right = damage.x + damage.width;
        box.bottom = damage.y + damage.height;
        box.back = 1u;

        context_->UpdateSubresource(
            sharedTextures_[index].get(),
            0u,
            &box,
            cpuUploadPixels_.data() +
                static_cast<std::size_t>(damage.y) * destinationRowPitch +
                static_cast<std::size_t>(damage.x) * 4u,
            static_cast<UINT>(destinationRowPitch),
            0u);
        cpuUploadDamage_.commit(index);
        copyDiagnostics_.uploaded(static_cast<std::uint64_t>(damage.width) * damage.height * 4u);
        return true;
    }

    std::uint32_t present(
        std::uint32_t index,
        const VibranceCompositionPresentInfo* presentInfo)
    {
        lastCompositionError.clear();
        if (index >= sharedTextures_.size() || !sharedTextures_[index] || !swapchain_ || !swapchain3_ ||
            !context_ || backBuffers_.empty() || !presentInfo ||
            presentInfo->structSize < sizeof(VibranceCompositionPresentInfo))
        {
            lastCompositionError = "invalid Composition present parameters";
            return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        }

        const auto result = presentRetry_.deliver(index,
            [&] { return prepare_present(index, presentInfo); },
            [&] { return finish_present(); });
        if (presentStall_.needs_recovery(result,
                IsWindowVisible(window_) && !IsIconic(window_), GetTickCount64()))
        {
            lastCompositionError =
                "visible Windows Composition target did not accept a frame for 1000 ms";
            return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        }
        return result;
    }

    std::uint32_t prepare_present(
        std::uint32_t index,
        const VibranceCompositionPresentInfo* presentInfo)
    {



        LARGE_INTEGER prepareTime {};
        QueryPerformanceCounter(&prepareTime);
        if (!framePacing_.may_prepare(prepareTime.QuadPart))
            return VIBRANCE_COMPOSITION_PRESENT_DEFERRED;
        if (frameLatencyWaitableObject_ && !frameLatencyReady_)
        {
            const DWORD waitResult = WaitForSingleObject(
                frameLatencyWaitableObject_,
                0u);
            if (waitResult == WAIT_FAILED)
            {
                lastCompositionError =
                    "Composition frame-latency wait failed";
                return VIBRANCE_COMPOSITION_PRESENT_FAILED;
            }
            if (!latencyHint_.may_prepare(waitResult == WAIT_OBJECT_0, GetTickCount64()))
            {
                return VIBRANCE_COMPOSITION_PRESENT_DEFERRED;
            }


            frameLatencyReady_ = true;
        }
        const std::uint32_t backBufferIndex =
            swapchain3_->GetCurrentBackBufferIndex();
        if (backBufferIndex >= backBuffers_.size() ||
            backBufferIndex >= backBufferContentRects_.size() ||
            backBufferIndex >= VIBRANCE_COMPOSITION_MAX_BUFFERS)
        {
            lastCompositionError =
                "Composition swapchain returned an invalid back-buffer index";
            return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        }

        const LONG contentLeft = static_cast<LONG>(std::min(
            presentInfo->contentX,
            width_));
        const LONG contentTop = static_cast<LONG>(std::min(
            presentInfo->contentY,
            height_));
        const LONG contentRight = static_cast<LONG>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(presentInfo->contentX) +
                presentInfo->contentWidth,
            width_));
        const LONG contentBottom = static_cast<LONG>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(presentInfo->contentY) +
                presentInfo->contentHeight,
            height_));
        RECT contentRect {
            contentLeft,
            contentTop,
            std::max(contentRight, contentLeft),
            std::max(contentBottom, contentTop)
        };
        const LONG damageLeft = static_cast<LONG>(std::min(
            presentInfo->damageX,
            width_));
        const LONG damageTop = static_cast<LONG>(std::min(
            presentInfo->damageY,
            height_));
        const LONG damageRight = static_cast<LONG>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(presentInfo->damageX) +
                presentInfo->damageWidth,
            width_));
        const LONG damageBottom = static_cast<LONG>(std::min<std::uint64_t>(
            static_cast<std::uint64_t>(presentInfo->damageY) +
                presentInfo->damageHeight,
            height_));
        RECT damageRect {
            damageLeft,
            damageTop,
            std::max(damageRight, damageLeft),
            std::max(damageBottom, damageTop)
        };
        auto has_area = [](const RECT& rect) {
            return rect.right > rect.left && rect.bottom > rect.top;
        };
        auto union_rect = [&](const RECT& left, const RECT& right) {
            if (!has_area(left))
            {
                return right;
            }
            if (!has_area(right))
            {
                return left;
            }
            return RECT {
                std::min(left.left, right.left),
                std::min(left.top, right.top),
                std::max(left.right, right.right),
                std::max(left.bottom, right.bottom)
            };
        };

        RECT opticalDamageRect {};
        const auto include_optical_damage = [&](const VibranceCompositionRegion& region) {
            if (region.material != 2u || region.liquidBackend != 2u ||
                region.width <= 0.0f || region.height <= 0.0f) return;

            const float margin = std::ceil(std::max({ liquid_blur(region) * 5.0f,
                liquid_refraction(region) + liquid_dispersion(region) + 2.0f, 4.0f }));
            const float horizontalMargin = margin + liquid_marker_padding(region);
            const float top = region.y + std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
            const auto clip = [](float coordinate, std::uint32_t extent) {
                return static_cast<LONG>(std::clamp(coordinate, 0.0f, static_cast<float>(extent)));
            };
            opticalDamageRect = union_rect(opticalDamageRect, {
                clip(std::floor(region.x - horizontalMargin), width_),
                clip(std::floor(top - margin), height_),
                clip(std::ceil(region.x + region.width + horizontalMargin), width_),
                clip(std::ceil(region.y + region.height + margin), height_)
            });
        };
        if (pendingRegionsValid_)
        {
            if (!liquid_extension_disabled())
                for (const auto& region : pendingRegions_) include_optical_damage(region);
        }
        else
        {
            for (const auto& visual : regionVisuals_)
                if (visual.shaderOnly) include_optical_damage(visual.descriptor);
        }

        const auto trackedDamage = presentDamage_.prepare(backBufferIndex, width_, height_,
            {damageRect.left, damageRect.top, damageRect.right, damageRect.bottom},
            {opticalDamageRect.left, opticalDamageRect.top,
                opticalDamageRect.right, opticalDamageRect.bottom});
        const RECT copyRect {trackedDamage.left, trackedDamage.top, trackedDamage.right, trackedDamage.bottom};
        if (!cpuUpload_ &&
            (index >= sharedMutexes_.size() || !sharedMutexes_[index]))
        {
            lastCompositionError =
                "Composition buffer has no D3D11 keyed mutex";
            return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        }
        if (!cpuUpload_)
        {
            const HRESULT acquireResult = sharedMutexes_[index]->AcquireSync(
                VIBRANCE_COMPOSITION_VULKAN_RELEASE_KEY,
                0u);
            if (acquireResult == WAIT_TIMEOUT)
            {
                return VIBRANCE_COMPOSITION_PRESENT_DEFERRED;
            }
            if (acquireResult != S_OK)
            {
                lastCompositionError =
                    "D3D11 keyed-mutex acquire failed (HRESULT " +
                    std::to_string(static_cast<std::int32_t>(acquireResult)) + ")";
                return VIBRANCE_COMPOSITION_PRESENT_FAILED;
            }
        }

        if (copyRect.left == 0 && copyRect.top == 0 &&
            copyRect.right == static_cast<LONG>(width_) && copyRect.bottom == static_cast<LONG>(height_))
        {
            context_->CopyResource(
                backBuffers_[backBufferIndex].get(),
                sharedTextures_[index].get());
        }
        else
        {
            D3D11_BOX sourceBox {};
            sourceBox.left = static_cast<UINT>(copyRect.left);
            sourceBox.top = static_cast<UINT>(copyRect.top);
            sourceBox.front = 0u;
            sourceBox.right = static_cast<UINT>(copyRect.right);
            sourceBox.bottom = static_cast<UINT>(copyRect.bottom);
            sourceBox.back = 1u;
            context_->CopySubresourceRegion(
                backBuffers_[backBufferIndex].get(),
                0u,
                sourceBox.left,
                sourceBox.top,
                0u,
                sharedTextures_[index].get(),
                0u,
                &sourceBox);
        }
        copyDiagnostics_.copied(trackedDamage.pixels() * 4u);
        backBufferContentRects_[backBufferIndex] = contentRect;
        context_->End(queries_[index].get());
        queryPending_[index] = true;
        if (!cpuUpload_)
        {
            const HRESULT releaseResult = sharedMutexes_[index]->ReleaseSync(
                VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY);
            if (FAILED(releaseResult))
            {
                lastCompositionError =
                    "D3D11 keyed-mutex release failed (HRESULT " +
                    std::to_string(static_cast<std::int32_t>(releaseResult)) + ")";
                return VIBRANCE_COMPOSITION_PRESENT_FAILED;
            }
        }
        pendingPresentBackBuffer_ = backBufferIndex;
        pendingPresentDamage_ = copyRect;
        return VIBRANCE_COMPOSITION_PRESENTED;
    }

    bool set_regions(const VibranceCompositionRegion* regions, std::uint32_t count)
    {
        if (!regions_ || !compositor_) return false;
        if (count) pendingRegions_.assign(regions, regions + count);
        else pendingRegions_.clear();
        pendingRegionsValid_ = true;
        return true;
    }

    bool apply_regions(const VibranceCompositionRegion* regions, std::uint32_t count)
    {
        const auto windowsBuild = windows_build_number();
        std::vector<std::uint32_t> shaderSlots(count,
            vibrance::win32::liquidDwmRegionSlots);
        std::unordered_set<std::uint64_t> nativeIdentities;
        bool shaderCandidateSeen = false;
        const bool extensionDisabled = liquid_extension_disabled();
        for (std::uint32_t index = 0u; index < count; ++index)
        {
            if (!extensionDisabled && regions[index].material == 2u &&
                regions[index].liquidBackend == 2u &&
                regions[index].width > 0.0f && regions[index].height > 0.0f)
            {
                shaderCandidateSeen = true;
                if (regions[index].identity != 0u)
                    nativeIdentities.insert(regions[index].identity);
            }
        }
        const bool shaderReady = shaderCandidateSeen &&
            ensure_liquid_region_mapping() && liquid_extension_ready();



        if (shaderCandidateSeen && !shaderReady)
        {
            lastCompositionError = liquidRegionTable_ ?
                "Liquid Glass DWM extension is starting or unavailable" :
                "Liquid Glass region table is unavailable";
        }


        for (auto iterator = liquidRegionBindings_.begin();
             iterator != liquidRegionBindings_.end();)
        {
            if (!shaderReady || nativeIdentities.count(iterator->identity) == 0u)
            {
                release_liquid_region(*iterator);
                iterator = liquidRegionBindings_.erase(iterator);
            }
            else ++iterator;
        }
        bool hasShaderRegion = false;
        if (shaderReady)
        {
            std::unordered_set<std::uint64_t> publishedIdentities;
            for (std::uint32_t index = 0u; index < count; ++index)
            {
                const auto& region = regions[index];
                if (region.material != 2u || region.liquidBackend != 2u ||
                    region.width <= 0.0f || region.height <= 0.0f) continue;
                if (region.identity == 0u ||
                    !publishedIdentities.insert(region.identity).second)
                {
                    lastCompositionError =
                        "Liquid Glass regions require unique non-zero identities";
                    continue;
                }
                auto* binding = find_liquid_region_identity(region.identity);
                if (!binding) binding = claim_liquid_region(region.identity);
                if (!binding)
                {
                    lastCompositionError = "Liquid Glass region table is full";
                    continue;
                }
                shaderSlots[index] = binding->slot;
                publish_liquid_region(*binding, &region);
                hasShaderRegion = true;
            }
        }
        refresh_liquid_region_alias();



        try
        {
            if (contentHasShaderRegion_ != hasShaderRegion)
            {
                content_.Opacity(hasShaderRegion ? 0.999f : 1.0f);
                contentHasShaderRegion_ = hasShaderRegion;
            }
            bool canUpdateGeometry = regionVisuals_.size() == count;
            bool exactlyUnchanged = canUpdateGeometry;
            if (canUpdateGeometry)
            {
                for (std::uint32_t index = 0u; index < count; ++index)
                {
                    const bool shaderOnly =
                        shaderSlots[index] < vibrance::win32::liquidDwmRegionSlots;
                    if (regionVisuals_[index].shaderOnly != shaderOnly ||
                        regionVisuals_[index].shaderSlot != shaderSlots[index] ||
                        regionVisuals_[index].descriptor.identity !=
                            regions[index].identity)
                    {
                        canUpdateGeometry = false;
                        exactlyUnchanged = false;
                        break;
                    }
                    exactlyUnchanged = exactlyUnchanged &&
                        std::memcmp(
                            &regionVisuals_[index].descriptor,
                            &regions[index],
                            sizeof(regions[index])) == 0;
                    if (!vibrance::win32::same_composition_region_effect_graph(
                            regionVisuals_[index].descriptor, regions[index], shaderOnly, windowsBuild,
                            hostBackdropEnabled_))
                    {
                        canUpdateGeometry = false;
                        break;
                    }
                }
            }
            if (exactlyUnchanged)
            {
                return true;
            }
            if (canUpdateGeometry)
            {





                for (std::uint32_t index = 0u; index < count; ++index)
                {
                    if (std::memcmp(&regionVisuals_[index].descriptor,
                            &regions[index], sizeof(regions[index])) != 0)
                    {
                        update_region_geometry(regionVisuals_[index], regions[index]);
                    }
                }
                return true;
            }

            regions_.Children().RemoveAll();



            auto retainedVisuals = std::move(regionVisuals_);
            regionVisuals_.clear();
            regionVisuals_.reserve(count);
            if (windowsBuild >= 22621u)
            {
                const DWM_SYSTEMBACKDROP_TYPE disabled = DWMSBT_NONE;
                DwmSetWindowAttribute(window_, DWMWA_SYSTEMBACKDROP_TYPE,
                    &disabled, sizeof(disabled));
            }
            for (std::uint32_t index = 0u; index < count; ++index)
            {
                const bool shaderOnly = shaderSlots[index] < vibrance::win32::liquidDwmRegionSlots;
                const auto retained = std::find_if(retainedVisuals.begin(), retainedVisuals.end(),
                    [&](const auto& state) {
                        return state.container && state.descriptor.identity == regions[index].identity &&
                            state.shaderOnly == shaderOnly && state.shaderSlot == shaderSlots[index] &&
                            vibrance::win32::same_composition_region_effect_graph(
                                state.descriptor, regions[index], shaderOnly, windowsBuild, hostBackdropEnabled_);
                    });
                if (retained != retainedVisuals.end())
                {
                    if (std::memcmp(&retained->descriptor, &regions[index], sizeof(regions[index])) != 0)
                        update_region_geometry(*retained, regions[index]);
                    regions_.Children().InsertAtTop(retained->container);
                    regionVisuals_.push_back(std::move(*retained));
                    continue;
                }
                if (!add_region(regions[index], shaderOnly, shaderSlots[index], windowsBuild))
                {
                    continue;
                }
            }
            return true;
        }
        catch (const winrt::hresult_error& error)
        {
            set_last_error("set backdrop regions", error);
            const std::wstring message =
                L"vibranceUI: Windows Composition rejected backdrop regions (HRESULT " +
                std::to_wstring(static_cast<std::int32_t>(error.code())) +
                L"): " + error.message().c_str() + L"\n";
            OutputDebugStringW(message.c_str());
            return false;
        }
        catch (...)
        {
            lastCompositionError = "set backdrop regions: unknown exception";
            return false;
        }
    }

private:
    std::uint32_t finish_present()
    {
        const bool hasDamage = pendingPresentDamage_.right >
                pendingPresentDamage_.left &&
            pendingPresentDamage_.bottom > pendingPresentDamage_.top;
        if (surface_presentation_required())
        {
            try
            {
                return finish_surface_present(hasDamage);
            }
            catch (const winrt::hresult_error& error)
            {
                set_last_error("publish composition surface", error);
                if (!restore_swapchain_presentation()) return VIBRANCE_COMPOSITION_PRESENT_FAILED;
            }
        }
        DXGI_PRESENT_PARAMETERS parameters {};
        parameters.DirtyRectsCount = hasDamage ? 1u : 0u;
        parameters.pDirtyRects = hasDamage ? &pendingPresentDamage_ : nullptr;
        const HRESULT result = swapchain_->Present1(0u,
            DXGI_PRESENT_DO_NOT_WAIT, &parameters);
        if (result == DXGI_ERROR_WAS_STILL_DRAWING)
        {


            context_->Flush();
            return VIBRANCE_COMPOSITION_PRESENT_DEFERRED;
        }
        frameLatencyReady_ = false;
        if (SUCCEEDED(result))
        {
            const bool activateSurface = bool(pendingSurface_);
            if (activateSurface || pendingRegionsValid_)
            {
                try
                {
                    if (activateSurface)
                    {
                        root_.Size({ static_cast<float>(width_), static_cast<float>(height_) });
                        regions_.Size(root_.Size());
                        content_.Size(root_.Size());
                        content_.Brush().as<composition::CompositionSurfaceBrush>().Surface(pendingSurface_);
                    }
                    if (pendingRegionsValid_ && !apply_regions(pendingRegions_.data(),
                            static_cast<std::uint32_t>(pendingRegions_.size())))
                        return VIBRANCE_COMPOSITION_PRESENT_FAILED;
                    if (!commit_composition_changes()) return VIBRANCE_COMPOSITION_PRESENT_FAILED;
                    if (activateSurface)
                    {
                        visibleSwapchain_ = swapchain_;
                        pendingSurface_ = nullptr;
                    }
                    pendingRegions_.clear();
                    pendingRegionsValid_ = false;
                }
                catch (const winrt::hresult_error& error)
                {
                    set_last_error("publish composition frame", error);
                    return VIBRANCE_COMPOSITION_PRESENT_FAILED;
                }
            }
            presentDamage_.commit(pendingPresentBackBuffer_);
            copyDiagnostics_.presented(window_);
            return VIBRANCE_COMPOSITION_PRESENTED;
        }
        lastCompositionError =
            "IDXGISwapChain1::Present1 failed (HRESULT " +
            std::to_string(static_cast<std::int32_t>(result)) + ")";
        context_->Flush();
        return VIBRANCE_COMPOSITION_PRESENT_FAILED;
    }

    bool surface_presentation_required() const noexcept
    {
        return compositionDevice_ && !surfacePresentationFailed_ &&
            (drawingSurface_ || (pendingRegionsValid_ ? !pendingRegions_.empty() : !regionVisuals_.empty()));
    }

    std::uint32_t finish_surface_present(bool hasDamage)
    {
        const bool replaceSurface = !drawingSurface_ || drawingSurfaceWidth_ != width_ ||
            drawingSurfaceHeight_ != height_;
        if (!graphicsDevice_)
        {
            winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionGraphicsDevice> graphicsDevice;
            winrt::check_hresult(compositor_.as<ABI::Windows::UI::Composition::ICompositorInterop>()->
                CreateGraphicsDevice(device_.get(), graphicsDevice.put()));
            graphicsDevice_ = graphicsDevice.as<composition::CompositionGraphicsDevice>();
        }
        if (replaceSurface)
        {
            drawingSurface_ = graphicsDevice_.CreateDrawingSurface(
                { static_cast<float>(width_), static_cast<float>(height_) },
                winrt::Windows::Graphics::DirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized,
                winrt::Windows::Graphics::DirectX::DirectXAlphaMode::Premultiplied);
            drawingSurfaceWidth_ = width_;
            drawingSurfaceHeight_ = height_;
        }
        const RECT update = replaceSurface || !hasDamage ?
            RECT { 0, 0, static_cast<LONG>(width_), static_cast<LONG>(height_) } : pendingPresentDamage_;
        const auto drawing = drawingSurface_.as<ABI::Windows::UI::Composition::ICompositionDrawingSurfaceInterop>();
        winrt::com_ptr<ID3D11Texture2D> texture;
        POINT offset {};
        winrt::check_hresult(drawing->BeginDraw(&update, __uuidof(ID3D11Texture2D), texture.put_void(), &offset));
        const D3D11_BOX source { static_cast<UINT>(update.left), static_cast<UINT>(update.top), 0u,
            static_cast<UINT>(update.right), static_cast<UINT>(update.bottom), 1u };
        context_->CopySubresourceRegion(texture.get(), 0u, static_cast<UINT>(offset.x),
            static_cast<UINT>(offset.y), 0u, backBuffers_[pendingPresentBackBuffer_].get(), 0u, &source);
        winrt::check_hresult(drawing->EndDraw());
        if (replaceSurface)
        {
            root_.Size({ static_cast<float>(width_), static_cast<float>(height_) });
            regions_.Size(root_.Size());
            content_.Size(root_.Size());
            content_.Brush().as<composition::CompositionSurfaceBrush>().Surface(drawingSurface_);
        }
        if (pendingRegionsValid_ && !apply_regions(pendingRegions_.data(),
                static_cast<std::uint32_t>(pendingRegions_.size())))
            return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        if (!commit_composition_changes()) return VIBRANCE_COMPOSITION_PRESENT_FAILED;
        visibleSwapchain_ = swapchain_;
        pendingSurface_ = nullptr;
        pendingRegions_.clear();
        pendingRegionsValid_ = false;
        DCOMPOSITION_FRAME_STATISTICS statistics {};
        if (FAILED(compositionDevice_->GetFrameStatistics(&statistics))) statistics = {};
        LARGE_INTEGER now {}, frequency {};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        framePacing_.committed(now.QuadPart, statistics.nextEstimatedFrameTime.QuadPart, frequency.QuadPart,
            statistics.currentCompositionRate.Numerator, statistics.currentCompositionRate.Denominator);
        presentDamage_.commit(pendingPresentBackBuffer_);
        copyDiagnostics_.presented(window_);
        return VIBRANCE_COMPOSITION_PRESENTED;
    }

    bool restore_swapchain_presentation() noexcept
    {
        surfacePresentationFailed_ = true;
        drawingSurface_ = nullptr;
        graphicsDevice_ = nullptr;
        framePacing_ = {};
        if (pendingSurface_) return true;
        try
        {
            winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionSurface> surface;
            winrt::check_hresult(compositor_.as<ABI::Windows::UI::Composition::ICompositorInterop>()->
                CreateCompositionSurfaceForSwapChain(swapchain_.get(), surface.put()));
            pendingSurface_ = surface.as<composition::ICompositionSurface>();
            return true;
        }
        catch (const winrt::hresult_error& error)
        {
            set_last_error("restore composition swapchain", error);
            return false;
        }
    }

    void reset_liquid_ui_transport()
    {
        for (HANDLE& handle : uiMirrorHandles_)
        {
            if (handle) CloseHandle(handle);
            handle = nullptr;
        }
        uiMirrorMutexes_ = {};
        uiMirrorTextures_ = {};
        uiMirrorAttempted_ = false;
        if (uiCpuView_) UnmapViewOfFile(uiCpuView_);
        if (uiCpuMapping_) CloseHandle(uiCpuMapping_);
        uiCpuView_ = nullptr;
        uiCpuMapping_ = nullptr;
        uiCpuStaging_ = {};
        uiCpuPending_ = {};
        uiCpuSourceFrame_ = {};
        uiCpuLastScheduleTick_ = 0;
    }

    bool ensure_liquid_cpu_ui()
    {
        if (uiCpuView_) return true;
        const std::uint64_t pixels = static_cast<std::uint64_t>(width_) *
            height_ * 4u;
        if (!pixels || pixels > 64u * 1024u * 1024u) return false;
        D3D11_TEXTURE2D_DESC staging {};
        staging.Width = width_;
        staging.Height = height_;
        staging.MipLevels = 1;
        staging.ArraySize = 1;
        staging.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        staging.SampleDesc.Count = 1;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (auto& texture : uiCpuStaging_)
        {
            if (FAILED(device_->CreateTexture2D(&staging, nullptr,
                    texture.put()))) return false;
        }
        vibrance::win32::PublicReadSecurity security;
        const std::wstring name = vibrance::win32::liquid_dwm_cpu_ui_name(
            GetCurrentProcessId(), reinterpret_cast<std::uint64_t>(window_),
            width_, height_);
        const std::uint64_t size =
            sizeof(vibrance::win32::LiquidDwmCpuUiHeader) + pixels;
        uiCpuMapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE,
            security.get(), PAGE_READWRITE,
            static_cast<DWORD>(size >> 32), static_cast<DWORD>(size),
            name.c_str());
        if (!uiCpuMapping_) return false;
        uiCpuView_ = static_cast<vibrance::win32::LiquidDwmCpuUiHeader*>(
            MapViewOfFile(uiCpuMapping_, FILE_MAP_WRITE, 0, 0,
                static_cast<SIZE_T>(size)));
        if (!uiCpuView_) return false;
        uiCpuView_->version = vibrance::win32::liquidDwmProtocolVersion;
        uiCpuView_->width = width_;
        uiCpuView_->height = height_;
        uiCpuView_->rowPitch = width_ * 4u;
        uiCpuView_->ownerPid = GetCurrentProcessId();
        uiCpuView_->hwnd = reinterpret_cast<std::uint64_t>(window_);
        return true;
    }

    bool ensure_liquid_ui_transport()
    {
        if (!ensure_liquid_cpu_ui()) return false;
        if (!uiMirrorAttempted_)
        {
            uiMirrorAttempted_ = true;
            (void)ensure_liquid_ui_mirrors();
        }
        return true;
    }

    void publish_cpu_ui(ID3D11Texture2D* source) noexcept
    {
        if (!source || !uiCpuView_) return;
        for (std::size_t index = 0; index < uiCpuStaging_.size(); ++index)
        {
            if (!uiCpuPending_[index]) continue;
            D3D11_MAPPED_SUBRESOURCE mapped {};
            if (context_->Map(uiCpuStaging_[index].get(), 0,
                    D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT,
                    &mapped) != S_OK) continue;
            if (uiCpuSourceFrame_[index] > uiCpuLastPublishedSource_)
            {
                auto* sequence = reinterpret_cast<volatile LONG*>(
                    &uiCpuView_->sequence);
                InterlockedIncrement(sequence);
                auto* pixels = reinterpret_cast<std::uint8_t*>(
                    uiCpuView_ + 1);
                const auto* sourceBytes = static_cast<const std::uint8_t*>(
                    mapped.pData);
                for (std::uint32_t row = 0; row < height_; ++row)
                {
                    std::memcpy(pixels + static_cast<std::size_t>(row) *
                            width_ * 4u,
                        sourceBytes + static_cast<std::size_t>(row) *
                            mapped.RowPitch,
                        static_cast<std::size_t>(width_) * 4u);
                }
                uiCpuView_->frame = ++uiCpuFrame_;
                MemoryBarrier();
                InterlockedIncrement(sequence);
                uiCpuLastPublishedSource_ = uiCpuSourceFrame_[index];
            }
            context_->Unmap(uiCpuStaging_[index].get(), 0);
            uiCpuPending_[index] = false;
        }
        const ULONGLONG now = GetTickCount64();
        if (now - uiCpuLastScheduleTick_ < 33u) return;
        for (std::size_t index = 0; index < uiCpuStaging_.size(); ++index)
        {
            if (uiCpuPending_[index]) continue;
            context_->CopyResource(uiCpuStaging_[index].get(), source);
            uiCpuPending_[index] = true;
            uiCpuSourceFrame_[index] = ++uiCpuScheduleSerial_;
            uiCpuLastScheduleTick_ = now;
            return;
        }
    }

    bool ensure_liquid_ui_mirrors()
    {
        if (uiMirrorHandles_[0] && uiMirrorHandles_[1]) return true;
        vibrance::win32::PublicReadSecurity security;
        for (std::uint32_t index = 0;
             index < vibrance::win32::liquidDwmUiBuffers; ++index)
        {
            if (uiMirrorHandles_[index]) continue;
            D3D11_TEXTURE2D_DESC description {};
            description.Width = width_;
            description.Height = height_;
            description.MipLevels = 1;
            description.ArraySize = 1;
            description.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            description.SampleDesc.Count = 1;
            description.Usage = D3D11_USAGE_DEFAULT;
            description.BindFlags = D3D11_BIND_SHADER_RESOURCE |
                D3D11_BIND_RENDER_TARGET;
            description.MiscFlags = kSharedTextureMiscFlags;
            if (FAILED(device_->CreateTexture2D(&description, nullptr,
                    uiMirrorTextures_[index].put())) ||
                FAILED(uiMirrorTextures_[index]->QueryInterface(
                    uiMirrorMutexes_[index].put())))
            {
                return false;
            }
            winrt::com_ptr<IDXGIResource1> resource;
            const std::wstring name = vibrance::win32::liquid_dwm_ui_name(
                GetCurrentProcessId(),
                reinterpret_cast<std::uint64_t>(window_), index);
            if (FAILED(uiMirrorTextures_[index]->QueryInterface(resource.put())) ||
                FAILED(resource->CreateSharedHandle(security.get(),
                    DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                    name.c_str(), &uiMirrorHandles_[index])))
            {
                return false;
            }
        }
        return true;
    }

    void mirror_ui_frame(ID3D11Texture2D* source) noexcept
    {
        if (!source || !liquidRegionView_->active) return;
        for (std::uint32_t offset = 0;
             offset < vibrance::win32::liquidDwmUiBuffers; ++offset)
        {
            const std::uint32_t index =
                (uiFrame_ + offset) % vibrance::win32::liquidDwmUiBuffers;
            if (!uiMirrorMutexes_[index] ||
                uiMirrorMutexes_[index]->AcquireSync(0, 0) != S_OK)
            {
                continue;
            }
            context_->CopyResource(uiMirrorTextures_[index].get(), source);
            if (FAILED(uiMirrorMutexes_[index]->ReleaseSync(1)))
            {
                return;
            }
            std::lock_guard<std::mutex> lock(liquidRegionWriteMutex_);
            auto* sequence = reinterpret_cast<volatile LONG*>(
                &liquidRegionView_->sequence);
            InterlockedIncrement(sequence);
            liquidRegionView_->uiBufferIndex = index;
            liquidRegionView_->uiFrame = ++uiFrame_;
            MemoryBarrier();
            InterlockedIncrement(sequence);
            return;
        }
    }

    bool liquid_extension_ready()
    {
        const auto now = GetTickCount64();
        if (now >= liquidServiceNextSample_)
        {
            liquidServiceNextSample_ = now + 1000;
            liquidServiceOwnsSession_ = vibrance::win32::liquid_service_manages_session();
        }
        if (!liquidServiceOwnsSession_) return false;
        const HANDLE ready = OpenEventW(SYNCHRONIZE, FALSE,
            vibrance::win32::liquidDwmReadyName);
        if (!ready)
        {
            return false;
        }
        const bool signalled = WaitForSingleObject(ready, 0) == WAIT_OBJECT_0;
        CloseHandle(ready);
        return signalled;
    }

    std::uint32_t liquid_extension_capabilities() noexcept
    {
        const auto now = GetTickCount64();
        if (now < liquidCapabilityNextSample_) return liquidCapabilities_;
        liquidCapabilityNextSample_ = now + 1000u;
        liquidCapabilities_ = 0u;
        const HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE,
            vibrance::win32::liquidDwmStatusName);
        if (!mapping) return 0u;
        const auto* status = static_cast<const volatile LONG*>(MapViewOfFile(mapping,
            FILE_MAP_READ, 0, 0, vibrance::win32::liquidDwmStatusWords * sizeof(LONG)));
        if (status)
        {
            liquidCapabilities_ = static_cast<std::uint32_t>(
                status[vibrance::win32::liquidDwmRuntimeCapabilities]);
            UnmapViewOfFile(const_cast<LONG*>(status));
        }
        CloseHandle(mapping);
        return liquidCapabilities_;
    }

    bool ensure_liquid_region_mapping()
    {
        if (liquidRegionTable_)
        {
            return true;
        }
        vibrance::win32::PublicReadSecurity security;
        liquidRegionMapping_ = CreateFileMappingW(INVALID_HANDLE_VALUE,
            security.get(), PAGE_READWRITE, 0,
            sizeof(vibrance::win32::LiquidDwmRegionTable),
            vibrance::win32::liquidDwmRegionName);
        if (!liquidRegionMapping_)
        {
            return false;
        }
        liquidRegionTable_ = static_cast<vibrance::win32::LiquidDwmRegionTable*>(
            MapViewOfFile(liquidRegionMapping_, FILE_MAP_WRITE, 0, 0,
                sizeof(vibrance::win32::LiquidDwmRegionTable)));
        if (!liquidRegionTable_)
        {
            CloseHandle(liquidRegionMapping_);
            liquidRegionMapping_ = nullptr;
            return false;
        }
        return true;
    }

    LiquidRegionBinding* find_liquid_region_identity(std::uint64_t identity) noexcept
    {
        const auto found = std::find_if(liquidRegionBindings_.begin(),
            liquidRegionBindings_.end(), [identity](const auto& binding) {
                return binding.identity == identity;
            });
        return found == liquidRegionBindings_.end() ? nullptr : &*found;
    }

    LiquidRegionBinding* find_liquid_region_slot(std::uint32_t slot) noexcept
    {
        const auto found = std::find_if(liquidRegionBindings_.begin(),
            liquidRegionBindings_.end(), [slot](const auto& binding) {
                return binding.slot == slot;
            });
        return found == liquidRegionBindings_.end() ? nullptr : &*found;
    }

    void refresh_liquid_region_alias() noexcept
    {


        liquidRegionView_ = liquidRegionBindings_.empty() ? nullptr :
            liquidRegionBindings_.front().view;
    }

    LiquidRegionBinding* claim_liquid_region(std::uint64_t identity)
    {
        if (!identity || !ensure_liquid_region_mapping()) return nullptr;
        const auto hwnd = static_cast<LONG64>(
            reinterpret_cast<std::uintptr_t>(window_));
        for (std::uint32_t index = 0;
             index < vibrance::win32::liquidDwmRegionSlots; ++index)
        {
            if (find_liquid_region_slot(index)) continue;
            auto& slot = liquidRegionTable_->regions[index];
            LONG64 previous = InterlockedCompareExchange64(
                reinterpret_cast<volatile LONG64*>(&slot.hwnd), hwnd, 0);
            if (previous != 0 && previous != hwnd)
            {
                DWORD windowOwner = 0;
                if (IsWindow(reinterpret_cast<HWND>(previous)))
                    GetWindowThreadProcessId(
                        reinterpret_cast<HWND>(previous), &windowOwner);
                if (windowOwner == 0 ||
                    (slot.ownerPid != 0 && slot.ownerPid != windowOwner))
                {
                    if (InterlockedCompareExchange64(
                            reinterpret_cast<volatile LONG64*>(&slot.hwnd),
                            hwnd, previous) == previous)
                        previous = 0;
                }
            }
            if (previous == 0 || previous == hwnd)
            {


                static volatile LONG64 allocationSerial =
                    static_cast<LONG64>(GetTickCount64());
                std::uint64_t regionId = static_cast<std::uint64_t>(
                    InterlockedIncrement64(&allocationSerial));
                if (!regionId) regionId = static_cast<std::uint64_t>(
                    InterlockedIncrement64(&allocationSerial));
                try
                {
                    liquidRegionBindings_.push_back({ identity, regionId, &slot, index });
                }
                catch (...)
                {
                    InterlockedCompareExchange64(
                        reinterpret_cast<volatile LONG64*>(&slot.hwnd), 0, hwnd);
                    return nullptr;
                }
                auto* binding = &liquidRegionBindings_.back();
                publish_liquid_region(*binding, nullptr);
                return binding;
            }
        }
        return nullptr;
    }

    void release_liquid_region(const LiquidRegionBinding& binding) noexcept
    {
        if (!binding.view ||
            binding.view->hwnd != reinterpret_cast<std::uint64_t>(window_) ||
            binding.view->ownerPid != GetCurrentProcessId() ||
            binding.view->regionId != binding.regionId) return;
        publish_liquid_region(binding, nullptr);
        InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(
            &binding.view->hwnd), 0,
            static_cast<LONG64>(reinterpret_cast<std::uintptr_t>(window_)));
    }

    static float liquid_marker_padding(
        const VibranceCompositionRegion& region) noexcept
    {
        if (region.contourCount != 0u)
        {


            float padding = 0.0f;
            for (std::uint32_t index = 0u;
                index < std::min(region.contourCount, 3u); ++index)
            {
                const auto& contour = region.contours[index];
                VibranceCompositionRegion shape {};
                shape.shape = contour.shape;
                shape.height = contour.height;
                shape.notchAmount = contour.notchAmount;
                shape.notchDepth = contour.notchDepth;
                const float flare = liquid_marker_padding(shape);
                padding = std::max({ padding, flare - contour.x,
                    contour.x + contour.width + flare - region.width });
            }

            return padding > 0.01f ? std::ceil(padding) : 0.0f;
        }
        if (region.shape != 4u) return 0.0f;


        constexpr float morphThreshold = 0.85f;
        const float height = std::max(region.height, 1.0f);
        const float progress = std::clamp(
            (std::clamp(region.notchAmount, 0.0f, 1.0f) - morphThreshold) /
                (1.0f - morphThreshold),
            0.0f, 1.0f);
        const float depth = region.notchDepth > 0.5f ? region.notchDepth :
            std::clamp(height * 0.62f, 0.0f, 92.0f);
        const float flareTarget = std::clamp(depth * 0.18f,
            0.0f, height * 0.5f);
        const float sizeRatio = std::clamp(height * 0.5f /
            std::max(flareTarget, 0.001f), 0.0f, 1.0f);
        const float flareT = sizeRatio * progress;
        return std::ceil(flareTarget * flareT * flareT);
    }

    float liquid_lens_scale() const noexcept
    {
        return static_cast<float>(std::max(GetDpiForWindow(window_), 96u)) / 96.0f;
    }

    vibrance::glass::NativeLens liquid_lens(const VibranceCompositionRegion& region, bool arcLens) const noexcept
    {
        const float scale = liquid_lens_scale();
        if (region.contourCount == 0u)
            return arcLens ? vibrance::glass::native_lens(region.width, region.height,
                region.liquidRefraction, liquid_blur(region), scale) :
                vibrance::glass::legacy_native_lens(region.width, region.height,
                    region.liquidRefraction, liquid_blur(region), scale);
        vibrance::glass::NativeLens result {};
        for (std::uint32_t index = 0u; index < std::min(region.contourCount, 3u); ++index)
        {
            const auto lens = vibrance::glass::contour_native_lens(region.contours[index],
                region.liquidRefraction, liquid_blur(region), scale, arcLens);
            if (vibrance::glass::deeper_lens(lens, result)) result = lens;
        }
        return result;
    }

    float liquid_refraction(const VibranceCompositionRegion& region) const noexcept
    {
        return std::max(liquid_lens(region, true).depth, liquid_lens(region, false).depth);
    }

    static float liquid_blur(const VibranceCompositionRegion& region) noexcept
    {
        return vibrance::glass::blur_radius(region.liquidBlur);
    }

    static float liquid_dispersion(const VibranceCompositionRegion& region) noexcept
    {
        return vibrance::glass::glass_dispersion_strength(region.liquidDispersion);
    }

    float liquid_source_margin(const VibranceCompositionRegion& region) const noexcept
    {
        return std::ceil(std::max({ liquid_blur(region) * 5.0f,
            region.liquidRim > 0.0f ? std::min(std::min(region.width, region.height) * 1.6f, 120.0f) + 2.0f : 0.0f,
            liquid_refraction(region) + liquid_dispersion(region) + 2.0f, 4.0f }));
    }

    void publish_liquid_region(const LiquidRegionBinding& binding,
        const VibranceCompositionRegion* region) noexcept
    {
        if (!binding.view)
        {
            return;
        }
        vibrance::win32::LiquidDwmRegion next {};
        next.hwnd = reinterpret_cast<std::uint64_t>(window_);
        next.ownerPid = GetCurrentProcessId();
        next.regionId = binding.regionId;
        if (region && region->width > 0.0f && region->height > 0.0f)
        {
            const float top = std::clamp(region->verticalStart,
                0.0f, 0.98f) * region->height;
            next.x = static_cast<std::int32_t>(std::lround(region->x));
            next.y = static_cast<std::int32_t>(std::lround(region->y + top));
            next.width = static_cast<std::uint32_t>(std::lround(region->width));
            next.height = static_cast<std::uint32_t>(std::lround(
                region->height - top));
            next.cornerRadius = region->cornerRadius;
            next.shape = region->shape;
            next.squircleAmount = std::clamp(region->squircleAmount, 0.0f, 1.0f);
            next.notchAmount = std::clamp(region->notchAmount, 0.0f, 1.0f);
            next.notchDepth = std::max(region->notchDepth, 0.0f);
            const float maximumRadius = std::min(region->width,
                region->height) * 0.5f;
            const auto radius = [maximumRadius](float requested, float fallback) {
                return std::clamp(requested > 0.0f ? requested : fallback,
                    0.0f, maximumRadius);
            };
            next.topLeftRadius = radius(region->topLeftRadius, region->cornerRadius);
            next.topRightRadius = radius(region->topRightRadius, region->cornerRadius);
            next.bottomRightRadius = radius(region->bottomRightRadius, region->cornerRadius);
            next.bottomLeftRadius = radius(region->bottomLeftRadius, region->cornerRadius);
            next.markerInsetX = liquid_marker_padding(*region);
            const auto lens = liquid_lens(*region,
                (liquid_extension_capabilities() & vibrance::win32::liquidDwmArcLens) != 0u);
            next.edgeThickness = lens.edge;
            next.refractionStrength = lens.depth;
            next.lensScale = liquid_lens_scale();
            next.dispersionStrength = liquid_dispersion(*region);
            next.blurRadius = liquid_blur(*region);
            next.rimStrength = std::clamp(region->liquidRim, 0.0f, 1.0f);
            next.rimStatic = (region->flags & 2u) != 0u ? 1.0f : 0.0f;
            next.opacity = std::clamp(region->opacity, 0.0f, 1.0f);
            next.tintRed = std::clamp(region->liquidTintRed, 0.0f, 1.0f);
            next.tintGreen = std::clamp(region->liquidTintGreen, 0.0f, 1.0f);
            next.tintBlue = std::clamp(region->liquidTintBlue, 0.0f, 1.0f);
            next.tintAlpha = std::clamp(region->liquidTintAlpha, 0.0f, 1.0f);
            next.cornerExponent = std::clamp(region->squirclePower,
                2.0f, 5.0f);
            static_assert(sizeof(VibranceCompositionContour) ==
                sizeof(vibrance::win32::LiquidDwmContour));
            next.contourCount = std::min(region->contourCount, 3u);
            next.hasExclusion = region->hasExclusion != 0u ? 1u : 0u;
            next.paintCapGradient = vibrance::win32::composition_supported_material_flags(
                region->paintCapGradient, liquid_extension_capabilities());
            std::copy_n(region->capGradient, 4u, next.capGradient);
            std::copy_n(region->viewportRect, 4u, next.viewportRect);
            std::copy_n(region->viewportFade, 4u, next.viewportFade);
            next.viewportRect[0] -= static_cast<float>(next.x);
            next.viewportRect[1] -= static_cast<float>(next.y);
            next.rimStrength *= vibrance::win32::composition_hide_glass_under_content(*region, top,
                next.markerInsetX, next.viewportRect, next.viewportFade);
            std::memcpy(next.contours, region->contours, sizeof(next.contours));
            std::memcpy(&next.exclusion, &region->exclusion, sizeof(next.exclusion));



            for (std::uint32_t index = 0u; index < next.contourCount; ++index)
                next.contours[index].y -= top;
            if (next.hasExclusion != 0u) next.exclusion.y -= top;
            POINT origin {};
            MONITORINFO monitor { sizeof(monitor) };
            if (ClientToScreen(window_, &origin) &&
                GetMonitorInfoW(MonitorFromWindow(window_,
                    MONITOR_DEFAULTTONEAREST), &monitor))
            {
                next.screenX = origin.x;
                next.screenY = origin.y;
                next.monitorLeft = monitor.rcMonitor.left;
                next.monitorTop = monitor.rcMonitor.top;
                next.monitorWidth = static_cast<std::uint32_t>(
                    monitor.rcMonitor.right - monitor.rcMonitor.left);
                next.monitorHeight = static_cast<std::uint32_t>(
                    monitor.rcMonitor.bottom - monitor.rcMonitor.top);
                next.clientWidth = width_;
                next.clientHeight = height_;
                next.active = 1;
            }
        }
        std::lock_guard<std::mutex> lock(liquidRegionWriteMutex_);
        if (next.active)
        {
            next.uiBufferIndex = binding.view->uiBufferIndex;
            next.uiFrame = binding.view->uiFrame;
        }


        const auto* publishedPayload = reinterpret_cast<const char*>(
            binding.view) + sizeof(binding.view->sequence);
        const auto* nextPayload = reinterpret_cast<const char*>(&next) +
            sizeof(next.sequence);
        const std::size_t payloadSize = sizeof(next) - sizeof(next.sequence);
        if (std::memcmp(publishedPayload, nextPayload, payloadSize) == 0)
        {
            return;
        }
        auto* sequence = reinterpret_cast<volatile LONG*>(
            &binding.view->sequence);
        InterlockedIncrement(sequence);
        std::memcpy(reinterpret_cast<char*>(binding.view) +
            sizeof(binding.view->sequence), nextPayload, payloadSize);
        MemoryBarrier();
        InterlockedIncrement(sequence);
    }

    bool validate_window_redirection_for_transparency()
    {
        if (!transparentFramebuffer_)
        {
            return true;
        }

        SetLastError(ERROR_SUCCESS);
        const LONG_PTR extendedStyle = GetWindowLongPtrW(window_, GWL_EXSTYLE);
        const DWORD styleReadError = GetLastError();
        if (extendedStyle == 0 && styleReadError != ERROR_SUCCESS)
        {
            lastCompositionError =
                "could not read the HWND extended style before enabling transparent Composition";
            return false;
        }

        if ((extendedStyle & WS_EX_NOREDIRECTIONBITMAP) != 0)
        {
            return true;
        }




        lastCompositionError =
            "transparent Composition HWND was not created with WS_EX_NOREDIRECTIONBITMAP";
        return false;
    }

    bool commit_composition_changes()
    {




        if (!compositionDevice_)
        {
            return true;
        }
        const HRESULT result = compositionDevice_->Commit();
        if (FAILED(result))
        {
            lastCompositionError =
                "commit backdrop geometry: HRESULT " +
                std::to_string(static_cast<std::int32_t>(result));
            return false;
        }
        return true;
    }

    bool initialise_liquid_pipeline()
    {
        if (liquidShaderProbeDone_)
        {
            return liquidShaderProbeResult_;
        }
        liquidShaderProbeDone_ = true;
        wchar_t executablePath[32768] {};
        const DWORD pathLength = GetModuleFileNameW(
            nullptr, executablePath, ARRAYSIZE(executablePath));
        if (pathLength == 0u || pathLength >= ARRAYSIZE(executablePath))
        {
            return false;
        }
        std::wstring directory(executablePath, pathLength);
        const auto separator = directory.find_last_of(L"\\/");
        if (separator == std::wstring::npos)
        {
            return false;
        }
        directory.resize(separator + 1u);

        liquidShaderProbeResult_ = liquidRenderer_.initialise(device_.get(), directory);
        return liquidShaderProbeResult_;
    }

    static float liquid_sample_coordinate(float coordinate, float extent, float strength) noexcept
    {
        const float half = std::max(extent * 0.5f, 1.0f);
        const float u = std::clamp((coordinate - half) / half, -1.0f, 1.0f);
        const float edge = std::pow(std::abs(u), 6.0f);


        const float depth = std::min(extent * 0.125f, 34.0f) * strength;
        return coordinate - depth * u * (0.55f + 0.45f * edge);
    }

    static void update_liquid_tiles(RegionVisualState& state,
        const VibranceCompositionRegion& region, float height)
    {
        if (state.liquidTiles.size() != liquidColumns * liquidRows)
        {
            return;
        }
        const float width = region.width;
        const float strength = state.liquidLensContainer ? std::clamp(region.liquidRefraction, 0.0f, 1.0f) : 1.0f;
        if (state.liquidLensContainer)
        {
            const float blend = std::clamp(strength / 0.20f, 0.0f, 1.0f);
            state.liquidLensContainer.Opacity(blend * blend * (3.0f - 2.0f * blend));
        }
        for (std::size_t row = 0u; row < liquidRows; ++row)
        {
            const float top = height * static_cast<float>(row) / static_cast<float>(liquidRows);
            const float bottom = height * static_cast<float>(row + 1u) / static_cast<float>(liquidRows);
            const float sourceTop = liquid_sample_coordinate(top, height, strength);
            const float sourceBottom = liquid_sample_coordinate(bottom, height, strength);
            for (std::size_t column = 0u; column < liquidColumns; ++column)
            {
                const float left = width * static_cast<float>(column) / static_cast<float>(liquidColumns);
                const float right = width * static_cast<float>(column + 1u) / static_cast<float>(liquidColumns);
                const float sourceLeft = liquid_sample_coordinate(left, width, strength);
                const float sourceRight = liquid_sample_coordinate(right, width, strength);
                const float xScale = (right - left) /
                    std::max(sourceRight - sourceLeft, 0.01f);
                const float yScale = (bottom - top) /
                    std::max(sourceBottom - sourceTop, 0.01f);
                auto& tile = state.liquidTiles[row * liquidColumns + column];
                tile.visual.Offset({ left, top, 0.0f });
                tile.visual.Size({ right - left, bottom - top });
                tile.brush.Scale({ xScale, yScale });
                tile.brush.Offset({ -sourceLeft * xScale, -sourceTop * yScale });
            }
        }
    }

    void update_region_geometry(
        RegionVisualState& state,
        const VibranceCompositionRegion& region)
    {
        const VibranceCompositionRegion& previous = state.descriptor;
        const bool positionChanged =
            previous.x != region.x ||
            previous.y != region.y;
        const bool sizeChanged =
            previous.width != region.width ||
            previous.height != region.height;
        const bool opacityChanged = previous.opacity != region.opacity;
        const bool materialGeometryChanged =
            sizeChanged ||
            previous.verticalStart != region.verticalStart;
        const bool maskGeometryChanged =
            previous.contourCount != region.contourCount ||
            previous.hasExclusion != region.hasExclusion ||
            std::memcmp(previous.contours, region.contours,
                sizeof(region.contours)) != 0 ||
            std::memcmp(&previous.exclusion, &region.exclusion,
                sizeof(region.exclusion)) != 0;
        const bool rawContourGeometryChanged =
            previous.contourCount != region.contourCount ||
            std::memcmp(previous.contours, region.contours, sizeof(region.contours)) != 0;
        const bool markerGeometryChanged = materialGeometryChanged ||
            (state.shaderOnly &&
                (maskGeometryChanged || previous.shape != region.shape ||
                    previous.notchAmount != region.notchAmount ||
                    previous.notchDepth != region.notchDepth));
        const bool sourceFootprintChanged = markerGeometryChanged ||
            previous.liquidRim != region.liquidRim ||
            previous.liquidRefraction != region.liquidRefraction ||
            previous.liquidBlur != region.liquidBlur ||
            previous.liquidDispersion != region.liquidDispersion;
        const bool rawBackdropVisibilityChanged =
            vibrance::win32::composition_raw_backdrop_required(previous) !=
            vibrance::win32::composition_raw_backdrop_required(region);
        const bool clipChanged =
            sizeChanged ||
            previous.shape != region.shape ||
            previous.cornerRadius != region.cornerRadius ||
            previous.topLeftRadius != region.topLeftRadius ||
            previous.topRightRadius != region.topRightRadius ||
            previous.bottomRightRadius != region.bottomRightRadius ||
            previous.bottomLeftRadius != region.bottomLeftRadius ||
            previous.squircleAmount != region.squircleAmount ||
            previous.squirclePower != region.squirclePower ||
            previous.notchAmount != region.notchAmount ||
            previous.notchDepth != region.notchDepth || previous.flags != region.flags;

        if (state.container)
        {
            if (positionChanged)
            {
                state.container.Offset({ region.x, region.y, 0.0f });
            }
            if (sizeChanged)
            {
                state.container.Size({ region.width, region.height });
            }
            if (opacityChanged)
            {
                state.container.Opacity(std::clamp(region.opacity, 0.0f, 1.0f));
            }
            if ((clipChanged || maskGeometryChanged) && !state.shaderOnly)
            {



                state.container.Clip(make_clip(region));
            }
        }

        const float materialTop =
            std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
        const float materialHeight = std::max(region.height - materialTop, 1.0f);
        if (materialGeometryChanged && state.materialContainer)
        {
            if (state.materialInset)
            {
                state.materialContainer.Offset({ 0.0f, materialTop, 0.0f });
            }
            state.materialContainer.Size({ region.width, materialHeight });
        }
        if (materialGeometryChanged && state.rawBackdropContainer)
            state.rawBackdropContainer.Size({ region.width, materialHeight });
        const bool viewportChanged = positionChanged || materialGeometryChanged ||
            std::memcmp(previous.viewportRect, region.viewportRect, sizeof(region.viewportRect)) != 0 ||
            std::memcmp(previous.viewportFade, region.viewportFade, sizeof(region.viewportFade)) != 0;
        if (viewportChanged) sync_viewport_mask(state, region);
        if (markerGeometryChanged && state.materialVisual)
        {
            const float padding = state.shaderOnly ?
                liquid_marker_padding(region) : 0.0f;
            state.materialVisual.Offset({ -padding, 0.0f, 0.0f });
            state.materialVisual.Size({ region.width + padding * 2.0f,
                materialHeight });
        }
        if ((sourceFootprintChanged || clipChanged || rawBackdropVisibilityChanged) && state.rawBackdropVisual)
        {


            const float margin = liquid_source_margin(region);
            const float horizontalMargin = margin + liquid_marker_padding(region);
            state.rawBackdropVisual.Offset({ -horizontalMargin, -margin, 0.0f });
            state.rawBackdropVisual.Size({ region.width + horizontalMargin * 2.0f,
                materialHeight + margin * 2.0f });
            sync_raw_backdrop_clip(state, region,
                materialGeometryChanged || rawContourGeometryChanged || clipChanged);
        }
        if (materialGeometryChanged && state.liquidSourceVisual)
        {
            state.liquidSourceVisual.Size({ region.width, materialHeight });
        }
        if (materialGeometryChanged && state.liquidLensContainer)
            state.liquidLensContainer.Size({ region.width, materialHeight });
        if (materialGeometryChanged && state.liquidSurface)
        {
            state.liquidSurface.SourceSize({ region.width, materialHeight });
        }
        if (state.liquidSurface && (materialGeometryChanged || previous.liquidRefraction != region.liquidRefraction))
            update_liquid_tiles(state, region, materialHeight);
        if (materialGeometryChanged && state.tintVisual)
        {
            state.tintVisual.Size({ region.width, materialHeight });
        }
        sync_liquid_rim_clock(state, region);
        state.descriptor = region;
    }

    void initialise_dispatcher()
    {
        try
        {
            winrt::init_apartment(winrt::apartment_type::single_threaded);
            apartmentOwned_ = true;
        }
        catch (const winrt::hresult_error& error)
        {
            if (error.code() != RPC_E_CHANGED_MODE)
            {
                throw;
            }
        }




        if (winrt::Windows::System::DispatcherQueue::GetForCurrentThread())
        {
            return;
        }

        DispatcherQueueOptions options {
            sizeof(DispatcherQueueOptions),
            DQTYPE_THREAD_CURRENT,
            apartmentOwned_ ? DQTAT_COM_STA : DQTAT_COM_NONE
        };
        winrt::check_hresult(CreateDispatcherQueueController(
            options,
            reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(
                winrt::put_abi(dispatcherController_))));
    }

    bool initialise_d3d()
    {
        winrt::com_ptr<IDXGIFactory4> factory;
        if (FAILED(CreateDXGIFactory2(0u, __uuidof(IDXGIFactory4), factory.put_void())))
        {
            lastCompositionError = "CreateDXGIFactory2 failed";
            return false;
        }

        winrt::com_ptr<IDXGIAdapter1> adapter;
        for (UINT index = 0u;
             factory->EnumAdapters1(index, adapter.put()) != DXGI_ERROR_NOT_FOUND;
             ++index)
        {
            DXGI_ADAPTER_DESC1 description {};
            if (SUCCEEDED(adapter->GetDesc1(&description)) &&
                description.AdapterLuid.LowPart == adapterLuid_.LowPart &&
                description.AdapterLuid.HighPart == adapterLuid_.HighPart)
            {
                break;
            }
            adapter = nullptr;
        }
        if (!adapter)
        {



            if (!cpuUpload_ ||
                factory->EnumAdapters1(0u, adapter.put()) ==
                    DXGI_ERROR_NOT_FOUND ||
                !adapter)
            {
                lastCompositionError = "DXGI adapter matching the Vulkan device LUID was not found";
                return false;
            }
        }

        DXGI_ADAPTER_DESC1 adapterDescription {};
        if (FAILED(adapter->GetDesc1(&adapterDescription)))
        {
            lastCompositionError = "DXGI adapter description query failed";
            return false;
        }
        const LUID luid = adapterDescription.AdapterLuid;
        static thread_local std::vector<std::weak_ptr<CompositionDevice>> devices;
        std::erase_if(devices, [](const auto& entry) { return entry.expired(); });
        for (const auto& entry : devices)
        {
            const auto existing = entry.lock();
            if (existing && existing->adapter.LowPart == luid.LowPart &&
                existing->adapter.HighPart == luid.HighPart &&
                SUCCEEDED(existing->device->GetDeviceRemovedReason()))
            {
                sharedDevice_ = existing;
                device_ = existing->device;
                context_ = existing->context;
                return initialise_buffers(factory.get());
            }
        }

        UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;
#if defined(_DEBUG)
        flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
        D3D_FEATURE_LEVEL featureLevel {};
        winrt::com_ptr<ID3D11Device> baseDevice;
        winrt::com_ptr<ID3D11DeviceContext> baseContext;
        HRESULT result = D3D11CreateDevice(
            adapter.get(),
            D3D_DRIVER_TYPE_UNKNOWN,
            nullptr,
            flags,
            nullptr,
            0u,
            D3D11_SDK_VERSION,
            baseDevice.put(),
            &featureLevel,
            baseContext.put());
#if defined(_DEBUG)
        if (result == DXGI_ERROR_SDK_COMPONENT_MISSING)
        {
            flags &= ~D3D11_CREATE_DEVICE_DEBUG;
            result = D3D11CreateDevice(
                adapter.get(),
                D3D_DRIVER_TYPE_UNKNOWN,
                nullptr,
                flags,
                nullptr,
                0u,
                D3D11_SDK_VERSION,
                baseDevice.put(),
                &featureLevel,
                baseContext.put());
        }
#endif
        if (FAILED(result) || FAILED(baseDevice->QueryInterface(device_.put())) ||
            FAILED(baseContext->QueryInterface(context_.put())))
        {
            lastCompositionError = "D3D11CreateDevice or D3D11.4 interface query failed";
            return false;
        }

        sharedDevice_ = std::make_shared<CompositionDevice>(CompositionDevice {luid, device_, context_});
        devices.push_back(sharedDevice_);
        return initialise_buffers(factory.get());
    }

    bool create_source_texture(std::uint32_t index)
    {
        D3D11_TEXTURE2D_DESC textureDescription {};
        textureDescription.Width = width_;
        textureDescription.Height = height_;
        textureDescription.MipLevels = 1u;
        textureDescription.ArraySize = 1u;
        textureDescription.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        textureDescription.SampleDesc.Count = 1u;
        textureDescription.Usage = D3D11_USAGE_DEFAULT;
        textureDescription.BindFlags = D3D11_BIND_SHADER_RESOURCE |
            D3D11_BIND_RENDER_TARGET;
        textureDescription.MiscFlags = cpuUpload_ ?
            0u : kSharedTextureMiscFlags;
        const HRESULT textureResult = device_->CreateTexture2D(
            &textureDescription,
            nullptr,
            sharedTextures_[index].put());
        if (FAILED(textureResult))
        {
            lastCompositionError =
                "D3D11 shared texture creation failed (HRESULT " +
                std::to_string(static_cast<std::int32_t>(textureResult)) + ")";
            return false;
        }
        return true;
    }

    bool initialise_shared_source(std::uint32_t index)
    {
        if (!create_source_texture(index)) return false;
        auto& texture = sharedTextures_[index];
        auto& mutex = sharedMutexes_[index];
        if (FAILED(texture->QueryInterface(mutex.put())))
        {
            lastCompositionError = "D3D11 shared texture does not expose IDXGIKeyedMutex";
            return false;
        }
        const HRESULT acquired = mutex->AcquireSync(VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY,
            VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_TIMEOUT_MS);
        if (acquired != S_OK)
        {
            lastCompositionError = "D3D11 shared texture initial acquire failed (HRESULT " +
                std::to_string(static_cast<std::int32_t>(acquired)) + ")";
            return false;
        }

        winrt::com_ptr<ID3D11RenderTargetView> initialTarget;
        const HRESULT target = device_->CreateRenderTargetView(texture.get(), nullptr, initialTarget.put());
        if (SUCCEEDED(target))
        {
            constexpr float transparent[4] {};
            context_->ClearRenderTargetView(initialTarget.get(), transparent);
            context_->Flush();
        }
        const HRESULT released = mutex->ReleaseSync(VIBRANCE_COMPOSITION_VULKAN_ACQUIRE_KEY);
        if (FAILED(target) || FAILED(released))
        {
            lastCompositionError = FAILED(target) ?
                "D3D11 shared texture transparent initialisation failed" :
                "D3D11 shared texture initial release failed";
            return false;
        }

        winrt::com_ptr<IDXGIResource1> resource;
        if (FAILED(texture->QueryInterface(resource.put())) ||
            FAILED(resource->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE,
                nullptr, &sharedHandles_[index])))
        {
            lastCompositionError = "D3D11 NT shared-handle creation failed";
            return false;
        }
        return true;
    }

    bool initialise_buffers(IDXGIFactory2* factory)
    {
        DXGI_SWAP_CHAIN_DESC1 swapchainDescription {};
        swapchainDescription.Width = width_;
        swapchainDescription.Height = height_;
        swapchainDescription.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        swapchainDescription.SampleDesc.Count = 1u;
        swapchainDescription.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swapchainDescription.BufferCount = 2u;
        swapchainDescription.Scaling = DXGI_SCALING_STRETCH;
        swapchainDescription.SwapEffect = DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL;
        swapchainDescription.AlphaMode = DXGI_ALPHA_MODE_PREMULTIPLIED;
        swapchainDescription.Flags =
            DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT;
        HRESULT swapchainResult = factory->CreateSwapChainForComposition(
                device_.get(),
                &swapchainDescription,
                nullptr,
                swapchain_.put());
        if (FAILED(swapchainResult))
        {


            swapchainDescription.Flags = 0u;
            swapchainResult = factory->CreateSwapChainForComposition(
                device_.get(),
                &swapchainDescription,
                nullptr,
                swapchain_.put());
        }
        if (FAILED(swapchainResult))
        {
            lastCompositionError = "IDXGIFactory2::CreateSwapChainForComposition failed";
            return false;
        }
        if (winrt::com_ptr<IDXGISwapChain2> lowLatencySwapchain;
            SUCCEEDED(swapchain_->QueryInterface(lowLatencySwapchain.put())))
        {


            (void)lowLatencySwapchain->SetMaximumFrameLatency(1u);
            frameLatencyWaitableObject_ =
                lowLatencySwapchain->GetFrameLatencyWaitableObject();
        }
        if (FAILED(swapchain_->QueryInterface(swapchain3_.put())))
        {
            lastCompositionError = "IDXGISwapChain3 interface query failed";
            return false;
        }
        backBuffers_.resize(swapchainDescription.BufferCount);
        backBufferContentRects_.assign(swapchainDescription.BufferCount, RECT {});
        presentDamage_.reset();
        for (std::uint32_t index = 0u;
            index < swapchainDescription.BufferCount; ++index)
        {
            if (FAILED(swapchain_->GetBuffer(
                    index,
                    __uuidof(ID3D11Texture2D),
                    backBuffers_[index].put_void())))
            {
                lastCompositionError = "D3D11 swapchain back-buffer query failed";
                return false;
            }
        }

        sharedTextures_.resize(bufferCount_);
        sharedMutexes_.resize(bufferCount_);
        sharedHandles_.resize(bufferCount_, nullptr);
        queries_.resize(bufferCount_);
        queryPending_.resize(bufferCount_, false);
        for (std::uint32_t index = 0u; index < bufferCount_; ++index)
        {
            if (!cpuUpload_ && !initialise_shared_source(index)) return false;

            D3D11_QUERY_DESC queryDescription { D3D11_QUERY_EVENT, 0u };
            if (FAILED(device_->CreateQuery(
                    &queryDescription,
                    queries_[index].put())))
            {
                lastCompositionError = "D3D11 completion-query creation failed";
                return false;
            }
        }
        return true;
    }

    bool initialise_private_compositor()
    {
        if (windows_build_number() < private_composition::minimumSupportedBuild)
        {
            return false;
        }

        try
        {
            winrt::com_ptr<IDXGIDevice> dxgiDevice;
            if (FAILED(device_->QueryInterface(dxgiDevice.put())))
            {
                return false;
            }

            D2D1_FACTORY_OPTIONS factoryOptions {};
            winrt::com_ptr<ID2D1Factory2> d2dFactory;
            if (FAILED(D2D1CreateFactory(
                    D2D1_FACTORY_TYPE_MULTI_THREADED,
                    __uuidof(ID2D1Factory2),
                    &factoryOptions,
                    d2dFactory.put_void())))
            {
                return false;
            }
            winrt::com_ptr<ID2D1Device> d2dDevice;
            if (FAILED(d2dFactory->CreateDevice(dxgiDevice.get(), d2dDevice.put())))
            {
                return false;
            }

            const auto factory = winrt::get_activation_factory<
                composition::Compositor,
                private_composition::IInteropCompositorFactoryPartner>();
            winrt::com_ptr<private_composition::IInteropCompositorPartner> partner;
            if (FAILED(factory->CreateInteropCompositor(
                    d2dDevice.get(),
                    nullptr,
                    __uuidof(private_composition::IInteropCompositorPartner),
                    partner.put_void())))
            {
                return false;
            }

            auto compositor = partner.as<composition::Compositor>();
            auto compositionDevice = partner.try_as<IDCompositionDesktopDevice>();
            if (!compositionDevice)
            {
                return false;
            }
            winrt::com_ptr<IDCompositionTarget> compositionTarget;
            HRESULT targetResult = compositionDevice->CreateTargetForHwnd(
                window_,
                TRUE,
                compositionTarget.put());
            if (targetResult == windowAlreadyComposed)
            {



                targetResult = compositionDevice->CreateTargetForHwnd(
                    window_,
                    FALSE,
                    compositionTarget.put());
            }
            if (FAILED(targetResult))
            {
                return false;
            }
            auto target = compositionTarget.try_as<composition::CompositionTarget>();
            if (!target)
            {



                (void)compositionTarget->SetRoot(nullptr);
                (void)compositionDevice->Commit();
                (void)compositionDevice->WaitForCommitCompletion();
                compositionTarget = nullptr;
                DwmFlush();
                return false;
            }

            d2dFactory_ = std::move(d2dFactory);
            d2dDevice_ = std::move(d2dDevice);
            privateCompositorPartner_ = std::move(partner);
            compositionDevice_ = std::move(compositionDevice);
            compositionTarget_ = std::move(compositionTarget);
            compositor_ = std::move(compositor);
            target_ = std::move(target);
            OutputDebugStringW(
                L"vibranceUI: private Windows 19041 InteropCompositor enabled.\n");
            return true;
        }
        catch (const winrt::hresult_error& error)
        {
            const std::wstring message =
                L"vibranceUI: private InteropCompositor unavailable (HRESULT " +
                std::to_wstring(static_cast<std::int32_t>(error.code())) +
                L"); using the public Composition backend.\n";
            OutputDebugStringW(message.c_str());
            return false;
        }
        catch (...)
        {
            OutputDebugStringW(
                L"vibranceUI: private InteropCompositor unavailable; using the public Composition backend.\n");
            return false;
        }
    }

    bool initialise_composition()
    {



        const BOOL enabled = TRUE;
        hostBackdropEnabled_ = vibrance::win32::system_backdrop_uses_host_brush(windows_build_number()) &&
            SUCCEEDED(DwmSetWindowAttribute(
            window_,
            DWMWA_USE_HOSTBACKDROPBRUSH,
            &enabled,
            sizeof(enabled)));

        if (!initialise_private_compositor())
        {
            compositor_ = composition::Compositor();
            const auto desktopInterop = compositor_.as<
                ABI::Windows::UI::Composition::Desktop::ICompositorDesktopInterop>();
            composition::Desktop::DesktopWindowTarget desktopTarget { nullptr };
            HRESULT targetResult = desktopInterop->CreateDesktopWindowTarget(
                window_,
                true,
                reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(
                    winrt::put_abi(desktopTarget)));
            if (targetResult == windowAlreadyComposed)
            {
                desktopTarget = nullptr;
                targetResult = desktopInterop->CreateDesktopWindowTarget(
                    window_,
                    false,
                    reinterpret_cast<ABI::Windows::UI::Composition::Desktop::IDesktopWindowTarget**>(
                        winrt::put_abi(desktopTarget)));
            }
            winrt::check_hresult(targetResult);
            target_ = desktopTarget.as<composition::CompositionTarget>();
        }

        winrt::com_ptr<ABI::Windows::UI::Composition::ICompositionSurface>
            compositionSurface;
        const auto compositorInterop =
            compositor_.as<ABI::Windows::UI::Composition::ICompositorInterop>();
        winrt::check_hresult(compositorInterop->CreateCompositionSurfaceForSwapChain(
            swapchain_.get(),
            compositionSurface.put()));

        auto surface = compositionSurface.as<composition::ICompositionSurface>();
        auto surfaceBrush = compositor_.CreateSurfaceBrush(surface);
        surfaceBrush.Stretch(composition::CompositionStretch::Fill);

        root_ = compositor_.CreateContainerVisual();
        root_.Size({ static_cast<float>(width_), static_cast<float>(height_) });
        regions_ = compositor_.CreateContainerVisual();
        regions_.Size(root_.Size());
        content_ = compositor_.CreateSpriteVisual();
        content_.Size(root_.Size());
        content_.Brush(surfaceBrush);
        visibleSwapchain_ = swapchain_;
        root_.Children().InsertAtBottom(regions_);
        root_.Children().InsertAtTop(content_);
        target_.Root(root_);
        return true;
    }

    void release_composition_target() noexcept
    {
        try
        {
            if (regions_)
            {
                regions_.Children().RemoveAll();
            }
            if (target_)
            {
                target_.Root(nullptr);
            }
        }
        catch (...)
        {
        }
        if (compositionTarget_)
        {
            (void)compositionTarget_->SetRoot(nullptr);
        }
        if (compositionDevice_)
        {
            (void)compositionDevice_->Commit();
            (void)compositionDevice_->WaitForCommitCompletion();
        }
        target_ = nullptr;
        compositionTarget_ = nullptr;
        compositionDevice_ = nullptr;


        if (window_)
        {
            DwmFlush();
        }
    }

    composition::CompositionEffectBrush make_effect_brush(
        const VibranceCompositionRegion& region, bool useHostBackdrop = false)
    {
        auto sourceParameter =
            composition::CompositionEffectSourceParameter(L"backdrop");
        const float blurRadius = region.material == 2u ?
            liquid_blur(region) :
            std::max(region.blurRadius, 0.0f);
        auto blur = winrt::make<GaussianBlurEffect>(
            sourceParameter, blurRadius);
        effects::IGraphicsEffect graph = blur;
        if (std::abs(region.saturation - 1.0f) > 0.001f)
        {
            graph = winrt::make<SaturationEffect>(
                graph.as<effects::IGraphicsEffectSource>(),
                region.saturation);
        }
        auto factory = compositor_.CreateEffectFactory(graph);
        auto brush = factory.CreateBrush();
        const bool hostBrush = (region.material != 2u || useHostBackdrop) && hostBackdropEnabled_ &&
            vibrance::win32::system_backdrop_uses_host_brush(windows_build_number());
        brush.SetSourceParameter(L"backdrop", hostBrush ?
            compositor_.CreateHostBackdropBrush() : compositor_.CreateBackdropBrush());
        return brush;
    }

    void sync_raw_backdrop_clip(RegionVisualState& state,
        const VibranceCompositionRegion& region, bool geometryChanged = true)
    {
        if (!state.rawBackdropVisual) return;
        if (geometryChanged) state.rawBackdropClip = nullptr;
        if ((region.flags & 1u) == 0u ||
            !vibrance::win32::composition_raw_backdrop_required(region))
        {
            state.rawBackdropVisual.Clip(nullptr);
            return;
        }
        if (!state.rawBackdropClip)
        {
            auto local = vibrance::win32::composition_raw_backdrop_source_region(region);
            const float top = std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
            local.height = std::max(region.height - top, 1.0f);
            for (unsigned index = 0; index < std::min(local.contourCount, 3u); ++index)
                local.contours[index].y -= top;
            const bool complex = local.contourCount != 0u ||
                local.shape == 5u || (local.shape == 4u && local.notchAmount > 0.85f);
            if (complex)
            {
                auto source = winrt::make<BackdropGeometrySource>(local, liquid_marker_padding(region));
                state.rawBackdropClip = compositor_.CreateGeometricClip(
                    compositor_.CreatePathGeometry(composition::CompositionPath(source)));
            }
            else if (local.shape == 0u)
            {
                auto rectangle = compositor_.CreateRectangleGeometry();
                rectangle.Size({ local.width, local.height });
                state.rawBackdropClip = compositor_.CreateGeometricClip(rectangle);
            }
            else state.rawBackdropClip = make_clip(local);
        }
        auto clip = state.rawBackdropClip;
        if (clip)
        {
            const float margin = liquid_source_margin(region);
            const float horizontal = margin + liquid_marker_padding(region);
            clip.TransformMatrix({ 1.0f, 0.0f, 0.0f, 1.0f, horizontal, margin });
        }
        state.rawBackdropVisual.Clip(clip);
    }

    void sync_viewport_mask(RegionVisualState& state, const VibranceCompositionRegion& region)
    {
        const bool enabled = region.viewportFade[3] != 0.0f;
        const float materialTop = std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
        const float originY = region.y + materialTop;





        auto clipped = state.shaderOnly ? state.rawBackdropContainer : state.materialContainer;
        if (clipped && (state.shaderOnly || state.materialInset))
        {
            if (enabled)
            {
                clipped.Clip(compositor_.CreateInsetClip(
                    std::max(region.viewportRect[0] - region.x, 0.0f),
                    std::max(region.viewportRect[1] - originY, 0.0f),
                    std::max(region.x + region.width - region.viewportRect[0] - region.viewportRect[2], 0.0f),
                    std::max(originY + region.height - materialTop -
                        region.viewportRect[1] - region.viewportRect[3], 0.0f)));
            }
            else clipped.Clip(nullptr);
        }
        if (!state.viewportMaskBrush) return;
        const float height = std::max(region.height - materialTop, 1.0f);
        update_viewport_gradient(state.viewportMaskBrush, region, originY, height);
        for (std::size_t row = 0; row < state.liquidViewportMasks.size(); ++row)
        {
            const float top = height * static_cast<float>(row) / static_cast<float>(liquidRows);
            const float bottom = height * static_cast<float>(row + 1u) / static_cast<float>(liquidRows);
            update_viewport_gradient(state.liquidViewportMasks[row], region, originY + top, bottom - top);
        }
    }

    void update_viewport_gradient(const composition::CompositionLinearGradientBrush& gradient,
        const VibranceCompositionRegion& region, float originY, float height)
    {
        auto stops = gradient.ColorStops();
        stops.Clear();
        const auto add = [&](float absoluteY, float alpha) {
            stops.Append(compositor_.CreateColorGradientStop(
                std::clamp((absoluteY - originY) / height, 0.0f, 1.0f),
                color(1.0f, 1.0f, 1.0f, alpha)));
        };
        const float top = region.viewportRect[1], bottom = top + region.viewportRect[3];
        const auto opacity = [&](float y) {
            if (region.viewportFade[3] == 0.0f) return 1.0f;
            const auto smooth = [](float distance, float extent) {
                if (extent <= 0.0f) return 1.0f;
                const float t = std::clamp(distance / extent, 0.0f, 1.0f);
                return t * t * (3.0f - 2.0f * t);
            };
            return region.viewportFade[2] + (1.0f - region.viewportFade[2]) *
                std::min(smooth(y - top, region.viewportFade[0]), smooth(bottom - y, region.viewportFade[1]));
        };
        std::vector<float> positions { originY, originY + height };

        for (unsigned index = 0; index <= 16; ++index)
            for (float y : { top + region.viewportFade[0] * index / 16.0f,
                bottom - region.viewportFade[1] * index / 16.0f })
                if (y > originY && y < originY + height) positions.push_back(y);
        std::sort(positions.begin(), positions.end());
        positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
        for (float y : positions) add(y, opacity(y));
    }

    composition::CompositionBrush mask_viewport_brush(RegionVisualState& state,
        composition::CompositionBrush source)
    {
        if (!state.viewportMaskBrush) return source;
        auto masked = compositor_.CreateMaskBrush();
        masked.Source(source); masked.Mask(state.viewportMaskBrush);
        return masked;
    }

    composition::CompositionClip make_clip(
        const VibranceCompositionRegion& region)
    {
        if (region.contourCount != 0u || region.hasExclusion != 0u || region.shape == 5u)
        {
            const auto source = winrt::make<BackdropGeometrySource>(region, 0.0f);
            return compositor_.CreateGeometricClip(compositor_.CreatePathGeometry(composition::CompositionPath(source)));
        }
        if (region.shape == 0u)
        {
            return nullptr;
        }
        if (region.shape == 2u)
        {
            auto geometry = compositor_.CreateEllipseGeometry();
            geometry.Center({ region.width * 0.5f, region.height * 0.5f });
            geometry.Radius({ region.width * 0.5f, region.height * 0.5f });
            return compositor_.CreateGeometricClip(geometry);
        }
        const float maximum = std::min(region.width, region.height) * 0.5f;
        const auto radius = [maximum](float requested, float fallback) {
            return std::clamp(requested > 0.0f ? requested : fallback, 0.0f, maximum);
        };
        const float topLeft = radius(region.topLeftRadius, region.cornerRadius);
        const float topRight = radius(region.topRightRadius, region.cornerRadius);
        const float bottomRight = radius(region.bottomRightRadius, region.cornerRadius);
        const float bottomLeft = radius(region.bottomLeftRadius, region.cornerRadius);
        if (region.shape == 3u || region.shape == 4u)
        {
            float clippedTopLeft = topLeft;
            float clippedTopRight = topRight;
            float amount = region.shape == 4u ?
                std::clamp(region.notchAmount, 0.0f, 1.0f) : 0.0f;
            if (region.shape == 4u)
            {
                constexpr float morphThreshold = 0.85f;
                const float topScale = std::clamp(
                    1.0f - amount / morphThreshold,
                    0.0f,
                    1.0f);
                clippedTopLeft *= topScale;
                clippedTopRight *= topScale;
            }
            auto source = winrt::make<SquircleGeometrySource>(
                region.width,
                region.height,
                clippedTopLeft,
                clippedTopRight,
                bottomRight,
                bottomLeft,
                std::max(region.squircleAmount, amount),
                region.squirclePower);
            auto path = composition::CompositionPath(source);
            return compositor_.CreateGeometricClip(
                compositor_.CreatePathGeometry(path));
        }
        try
        {
            return compositor_.CreateRectangleClip(
                0.0f,
                0.0f,
                region.width,
                region.height,
                { topLeft, topLeft },
                { topRight, topRight },
                { bottomRight, bottomRight },
                { bottomLeft, bottomLeft });
        }
        catch (...)
        {
            auto geometry = compositor_.CreateRoundedRectangleGeometry();
            geometry.Size({ region.width, region.height });
            const float uniform = std::max(
                std::max(topLeft, topRight),
                std::max(bottomRight, bottomLeft));
            geometry.CornerRadius({ uniform, uniform });
            return compositor_.CreateGeometricClip(geometry);
        }
    }

    void sync_liquid_rim_clock(RegionVisualState& state,
        const VibranceCompositionRegion& region)
    {
        const bool rawDependency = vibrance::win32::liquid_dwm_uses_raw_backdrop_dependency(windows_build_number());
        auto clockVisual = rawDependency ? state.rawBackdropVisual : state.materialVisual;
        const bool animate = state.shaderOnly && clockVisual &&
            vibrance::win32::composition_liquid_rim_clock_required(region);
        const float stoppedOpacity = rawDependency ?
            (vibrance::win32::composition_raw_backdrop_required(region) ? 0.99f : 0.0f) : 0.9999f;
        if (animate == state.rimClockRunning &&
            (animate || state.stoppedClockOpacity == stoppedOpacity)) return;
        if (animate)
        {





            auto clock = compositor_.CreateScalarKeyFrameAnimation();
            auto linear = compositor_.CreateLinearEasingFunction();







            const float high = rawDependency ? 0.99f : 0.9999f;
            const float low = rawDependency ? 0.98f : 0.9998f;
            clock.InsertKeyFrame(0.0f, high, linear);
            clock.InsertKeyFrame(0.5f, low, linear);
            clock.InsertKeyFrame(1.0f, high, linear);
            clock.Duration(std::chrono::seconds(4));
            clock.IterationBehavior(composition::AnimationIterationBehavior::Forever);
            clockVisual.StartAnimation(L"Opacity", clock);
            state.stoppedClockOpacity = -1.0f;
        }
        else if (clockVisual)
        {
            clockVisual.StopAnimation(L"Opacity");





            clockVisual.Opacity(stoppedOpacity);
            state.stoppedClockOpacity = stoppedOpacity;
        }
        state.rimClockRunning = animate;
    }

    bool add_region(const VibranceCompositionRegion& region, bool shaderOnly,
        std::uint32_t shaderSlot, std::uint32_t windowsBuild)
    {

        if ((region.material != 1u && region.material != 2u) ||
            region.width <= 0.0f ||
            region.height <= 0.0f)
        {
            return false;
        }

        if (shaderOnly)
        {


            RegionVisualState state;
            state.descriptor = region;
            state.shaderOnly = true;
            state.shaderSlot = shaderSlot;
            state.container = compositor_.CreateContainerVisual();
            state.container.Offset({ region.x, region.y, 0.0f });
            state.container.Size({ region.width, region.height });
            state.container.Opacity(std::clamp(region.opacity, 0.0f, 1.0f));
            const float top = std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
            state.materialContainer = compositor_.CreateContainerVisual();
            state.materialContainer.Offset({ 0.0f, top, 0.0f });
            state.materialContainer.Size({ region.width, region.height - top });
            state.materialInset = true;







            if (vibrance::win32::liquid_dwm_uses_raw_backdrop_dependency(windowsBuild))
            {
                if (!rawBackdropEffectFactory_)
                {
                    auto rawSource = composition::CompositionEffectSourceParameter(
                        L"rawBackdrop");
                    auto rawEffect = winrt::make<SaturationEffect>(rawSource, 1.0f);
                    rawBackdropEffectFactory_ = compositor_.CreateEffectFactory(rawEffect);
                }
                auto rawBrush = rawBackdropEffectFactory_.CreateBrush();
                rawBrush.SetSourceParameter(L"rawBackdrop",
                    compositor_.CreateBackdropBrush());
                state.rawBackdropVisual = compositor_.CreateSpriteVisual();
                state.rawBackdropVisual.Opacity(
                    vibrance::win32::composition_raw_backdrop_required(region) ? 0.99f : 0.0f);
                const float margin = liquid_source_margin(region);
                const float horizontalMargin = margin + liquid_marker_padding(region);
                state.rawBackdropVisual.Offset({ -horizontalMargin, -margin, 0.0f });
                state.rawBackdropVisual.Size({ region.width + horizontalMargin * 2.0f,
                    region.height - top + margin * 2.0f });
                state.rawBackdropVisual.Brush(rawBrush);
                sync_raw_backdrop_clip(state, region);
                state.rawBackdropContainer = compositor_.CreateContainerVisual();
                state.rawBackdropContainer.Size(state.materialContainer.Size());
                state.rawBackdropContainer.Children().InsertAtBottom(state.rawBackdropVisual);
                state.materialContainer.Children().InsertAtBottom(state.rawBackdropContainer);
            }
            sync_viewport_mask(state, region);
            const float markerPadding = liquid_marker_padding(region);
            state.materialVisual = compositor_.CreateSpriteVisual();
            state.materialVisual.Opacity(0.9999f);
            state.materialVisual.Offset({ -markerPadding, 0.0f, 0.0f });
            state.materialVisual.Size({ region.width + markerPadding * 2.0f,
                region.height - top });
            state.materialVisual.Brush(compositor_.CreateColorBrush(
                winrt::Windows::UI::Color { vibrance::win32::liquidMarkerAlpha,
                    static_cast<std::uint8_t>(vibrance::win32::liquidMarkerRed + shaderSlot), vibrance::win32::liquidMarkerGreen,
                    vibrance::win32::liquidMarkerBlue }));
            state.materialContainer.Children().InsertAtTop(state.materialVisual);
            sync_liquid_rim_clock(state, region);
            state.container.Children().InsertAtBottom(state.materialContainer);
            regions_.Children().InsertAtTop(state.container);
            regionVisuals_.push_back(std::move(state));
            return true;
        }





        const auto implementation = vibrance::win32::system_backdrop_implementation(
            region.provider, windowsBuild);
        if (implementation != vibrance::win32::SystemBackdropImplementation::eCompositionAcrylic)
        {
            const bool coversWindow =
                region.x <= 0.5f && region.y <= 0.5f &&
                region.width >= static_cast<float>(width_) - 1.0f &&
                region.height >= static_cast<float>(height_) - 1.0f;
            if (!coversWindow || region.shape != 0u ||
                region.verticalStart > 0.001f)
            {
                OutputDebugStringW(
                    L"vibranceUI: Windows Acrylic/Mica requires a full-window rectangle in the raw Win32 backend; request resolved to off.\n");
                return false;
            }
            const DWM_SYSTEMBACKDROP_TYPE type =
                implementation == vibrance::win32::SystemBackdropImplementation::eDwmAcrylic ?
                DWMSBT_TRANSIENTWINDOW : DWMSBT_MAINWINDOW;
            if (FAILED(DwmSetWindowAttribute(
                    window_,
                    DWMWA_SYSTEMBACKDROP_TYPE,
                    &type,
                    sizeof(type))))
            {
                return false;
            }
            RegionVisualState state;
            state.descriptor = region;
            regionVisuals_.push_back(std::move(state));
            return true;
        }

        auto container = compositor_.CreateContainerVisual();
        container.Offset({ region.x, region.y, 0.0f });
        container.Size({ region.width, region.height });
        container.Opacity(std::clamp(region.opacity, 0.0f, 1.0f));
        if (auto clip = make_clip(region))
        {
            container.Clip(clip);
        }

        RegionVisualState state;
        state.descriptor = region;
        state.container = container;

        const float materialTop =
            std::clamp(region.verticalStart, 0.0f, 0.98f) * region.height;
        VibranceCompositionRegion materialRegion = region;
        materialRegion.y += materialTop;
        materialRegion.height = std::max(region.height - materialTop, 1.0f);
        composition::ContainerVisual materialContainer = container;
        if (materialTop > 0.01f || region.viewportFade[3] != 0.0f)
        {
            materialContainer = compositor_.CreateContainerVisual();
            materialContainer.Offset({ 0.0f, materialTop, 0.0f });
            materialContainer.Size({ region.width, materialRegion.height });
            container.Children().InsertAtTop(materialContainer);
            state.materialInset = true;

        }
        state.materialContainer = materialContainer;
        if (region.viewportFade[3] != 0.0f)
        {
            state.viewportMaskBrush = compositor_.CreateLinearGradientBrush();
            state.viewportMaskBrush.StartPoint({ 0.0f, 0.0f });
            state.viewportMaskBrush.EndPoint({ 0.0f, 1.0f });
        }
        auto backdrop = compositor_.CreateSpriteVisual();
        backdrop.Size(materialContainer.Size());
        backdrop.Brush(mask_viewport_brush(state, make_effect_brush(materialRegion)));
        materialContainer.Children().InsertAtBottom(backdrop);
        state.materialVisual = backdrop;
        using vibrance::win32::CompositionLensSource;
        const auto lens = vibrance::win32::composition_fallback_lens_source(region, windowsBuild, hostBackdropEnabled_);
        if (lens != CompositionLensSource::eNone)
        {
            const bool hostLens = lens == CompositionLensSource::eHost;
            try
            {



                auto lensSource = compositor_.CreateSpriteVisual();
                lensSource.Size(materialContainer.Size());
                VibranceCompositionRegion lensRegion = materialRegion;
                lensRegion.blurRadius = 0.75f;
                lensSource.Brush(mask_viewport_brush(state, make_effect_brush(lensRegion, hostLens)));
                const auto lensContainer = hostLens ? compositor_.CreateContainerVisual() : materialContainer;
                if (hostLens) lensContainer.Size(materialContainer.Size());
                lensContainer.Children().InsertAtBottom(lensSource);
                auto surface = compositor_.CreateVisualSurface();
                surface.SourceVisual(lensSource);
                surface.SourceSize({ region.width, materialRegion.height });
                state.liquidSourceVisual = lensSource;
                state.liquidSurface = surface;
                if (hostLens && state.viewportMaskBrush)
                {
                    state.liquidViewportMasks.reserve(liquidRows);
                    for (std::size_t row = 0; row < liquidRows; ++row)
                    {
                        auto mask = compositor_.CreateLinearGradientBrush();
                        mask.StartPoint({ 0.0f, 0.0f });
                        mask.EndPoint({ 0.0f, 1.0f });
                        state.liquidViewportMasks.push_back(std::move(mask));
                    }
                }
                constexpr std::size_t tileCount = liquidColumns * liquidRows;
                state.liquidTiles.reserve(tileCount);
                for (std::size_t index = 0u; index < tileCount; ++index)
                {
                    auto brush = compositor_.CreateSurfaceBrush(surface);
                    brush.Stretch(composition::CompositionStretch::None);
                    brush.HorizontalAlignmentRatio(0.0f);
                    brush.VerticalAlignmentRatio(0.0f);
                    auto visual = compositor_.CreateSpriteVisual();
                    if (state.liquidViewportMasks.empty()) visual.Brush(brush);
                    else
                    {
                        auto masked = compositor_.CreateMaskBrush();
                        masked.Source(brush);
                        masked.Mask(state.liquidViewportMasks[index / liquidColumns]);
                        visual.Brush(masked);
                    }
                    visual.Opacity(0.92f);
                    lensContainer.Children().InsertAtTop(visual);
                    state.liquidTiles.push_back({ brush, visual });
                }
                if (hostLens) state.liquidLensContainer = lensContainer;
                update_liquid_tiles(state, region, materialRegion.height);
                if (hostLens) materialContainer.Children().InsertAtTop(lensContainer);
            }
            catch (const winrt::hresult_error&)
            {
                state.liquidViewportMasks.clear();
                OutputDebugStringW(
                    L"vibranceUI: liquid refraction unavailable; retaining shaped backdrop blur.\n");
            }
        }
        sync_viewport_mask(state, region);

        const auto fallbackTint = vibrance::win32::composition_fallback_tint(region);
        if (fallbackTint[3] > 0.0001f)
        {
            auto tint = compositor_.CreateSpriteVisual();
            tint.Size(materialContainer.Size());
            tint.Brush(mask_viewport_brush(state, compositor_.CreateColorBrush(color(
                fallbackTint[0], fallbackTint[1], fallbackTint[2], fallbackTint[3]))));
            materialContainer.Children().InsertAtTop(tint);
            state.tintVisual = tint;
        }

        regions_.Children().InsertAtTop(container);
        regionVisuals_.push_back(std::move(state));
        return true;
    }

    HWND window_ = nullptr;
    std::uint32_t width_ = 0u;
    std::uint32_t height_ = 0u;
    std::uint32_t bufferCount_ = 0u;
    LUID adapterLuid_ {};
    bool apartmentOwned_ = false;
    bool hostBackdropEnabled_ = false;
    bool transparentFramebuffer_ = false;
    bool cpuUpload_ = false;
    bool windowClaimed_ = false;

    winrt::Windows::System::DispatcherQueueController dispatcherController_ { nullptr };
    std::shared_ptr<CompositionDevice> sharedDevice_;
    winrt::com_ptr<ID3D11Device5> device_;
    vibrance::win32::LiquidGlassD3D11 liquidRenderer_;
    bool liquidShaderProbeDone_ = false;
    bool liquidShaderProbeResult_ = false;
    ULONGLONG liquidServiceNextSample_ = 0u;
    bool liquidServiceOwnsSession_ = false;
    ULONGLONG liquidCapabilityNextSample_ = 0u;
    std::uint32_t liquidCapabilities_ = 0u;
    HANDLE liquidRegionMapping_ = nullptr;
    vibrance::win32::LiquidDwmRegionTable* liquidRegionTable_ = nullptr;
    std::vector<LiquidRegionBinding> liquidRegionBindings_;
    vibrance::win32::LiquidDwmRegion* liquidRegionView_ = nullptr;
    std::mutex liquidRegionWriteMutex_;
    std::uint32_t uiFrame_ = 0;
    std::array<winrt::com_ptr<ID3D11Texture2D>,
        vibrance::win32::liquidDwmUiBuffers> uiMirrorTextures_;
    std::array<winrt::com_ptr<IDXGIKeyedMutex>,
        vibrance::win32::liquidDwmUiBuffers> uiMirrorMutexes_;
    std::array<HANDLE, vibrance::win32::liquidDwmUiBuffers>
        uiMirrorHandles_ {};
    bool uiMirrorAttempted_ = false;
    HANDLE uiCpuMapping_ = nullptr;
    vibrance::win32::LiquidDwmCpuUiHeader* uiCpuView_ = nullptr;
    std::array<winrt::com_ptr<ID3D11Texture2D>, 3> uiCpuStaging_;
    std::array<bool, 3> uiCpuPending_ {};
    std::array<std::uint32_t, 3> uiCpuSourceFrame_ {};
    std::uint32_t uiCpuScheduleSerial_ = 0;
    std::uint32_t uiCpuLastPublishedSource_ = 0;
    std::uint32_t uiCpuFrame_ = 0;
    ULONGLONG uiCpuLastScheduleTick_ = 0;
    winrt::com_ptr<ID3D11DeviceContext4> context_;
    winrt::com_ptr<IDXGISwapChain1> swapchain_;
    winrt::com_ptr<IDXGISwapChain1> visibleSwapchain_;
    winrt::com_ptr<IDXGISwapChain3> swapchain3_;
    std::vector<winrt::com_ptr<ID3D11Texture2D>> backBuffers_;
    std::vector<RECT> backBufferContentRects_;
    vibrance::win32::CompositionPresentDamageHistory presentDamage_;
    vibrance::win32::CompositionCopyDiagnostics copyDiagnostics_;
    vibrance::win32::CompositionPresentRetry presentRetry_;
    vibrance::win32::CompositionPresentStall presentStall_;
    std::uint32_t pendingPresentBackBuffer_ = 0u;
    RECT pendingPresentDamage_ {};
    HANDLE frameLatencyWaitableObject_ = nullptr;
    bool frameLatencyReady_ = false;
    vibrance::win32::CompositionLatencyHint latencyHint_;
    vibrance::win32::CompositionFramePacing framePacing_;
    std::vector<winrt::com_ptr<ID3D11Texture2D>> sharedTextures_;
    std::vector<winrt::com_ptr<IDXGIKeyedMutex>> sharedMutexes_;
    std::vector<HANDLE> sharedHandles_;
    std::vector<winrt::com_ptr<ID3D11Query>> queries_;
    std::vector<bool> queryPending_;

    winrt::com_ptr<ID2D1Factory2> d2dFactory_;
    winrt::com_ptr<ID2D1Device> d2dDevice_;
    winrt::com_ptr<private_composition::IInteropCompositorPartner>
        privateCompositorPartner_;
    winrt::com_ptr<IDCompositionDesktopDevice> compositionDevice_;
    winrt::com_ptr<IDCompositionTarget> compositionTarget_;

    composition::Compositor compositor_ { nullptr };
    composition::CompositionTarget target_ { nullptr };
    composition::ContainerVisual root_ { nullptr };
    composition::ContainerVisual regions_ { nullptr };
    composition::SpriteVisual content_ { nullptr };
    composition::ICompositionSurface pendingSurface_ { nullptr };
    composition::CompositionGraphicsDevice graphicsDevice_ { nullptr };
    composition::CompositionDrawingSurface drawingSurface_ { nullptr };
    std::uint32_t drawingSurfaceWidth_ = 0u;
    std::uint32_t drawingSurfaceHeight_ = 0u;
    bool surfacePresentationFailed_ = false;
    std::vector<VibranceCompositionRegion> pendingRegions_;
    bool pendingRegionsValid_ = false;
    composition::CompositionEffectFactory rawBackdropEffectFactory_ { nullptr };
    bool contentHasShaderRegion_ = false;
    std::vector<RegionVisualState> regionVisuals_;
    std::vector<std::uint8_t> cpuUploadPixels_;
    vibrance::win32::CompositionUploadDamage cpuUploadDamage_;
    vibrance::win32::CompositionUploadPixels cpuUploadConverter_;
};
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_abi_version()
{
    return VIBRANCE_COMPOSITION_ABI_VERSION;
}

extern "C" __declspec(dllexport) const char* __cdecl
vibrance_composition_last_error()
{
    return lastCompositionError.c_str();
}

extern "C" __declspec(dllexport) VibranceCompositionHandle __cdecl
vibrance_composition_create(
    const VibranceCompositionCreateInfo* createInfo,
    VibranceCompositionBuffer* buffers,
    std::uint32_t bufferCount)
{
    if (!createInfo || createInfo->structSize < sizeof(*createInfo) ||
        !buffers || bufferCount == 0u)
    {
        return nullptr;
    }
    try
    {
        auto bridge = std::make_unique<CompositionBridge>(*createInfo);
        if (!bridge->initialise(buffers, bufferCount))
        {
            return nullptr;
        }
        return bridge.release();
    }
    catch (...)
    {
        return nullptr;
    }
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_set_shared_sources(VibranceCompositionHandle handle, void* const* handles, std::uint32_t count)
{
    try
    {
        return handle && static_cast<CompositionBridge*>(handle)->set_shared_sources(handles, count) ? 1u : 0u;
    }
    catch (...)
    {
        return 0u;
    }
}

extern "C" __declspec(dllexport) void __cdecl
vibrance_composition_destroy(VibranceCompositionHandle handle)
{
    delete static_cast<CompositionBridge*>(handle);
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_resize(VibranceCompositionHandle handle,
    std::uint32_t width, std::uint32_t height,
    VibranceCompositionBuffer* buffers, std::uint32_t bufferCount)
{
    auto* bridge = static_cast<CompositionBridge*>(handle);
    return bridge && bridge->resize(width, height, buffers, bufferCount) ? 1u : 0u;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_acquire(
    VibranceCompositionHandle handle,
    std::uint32_t index)
{
    auto* bridge = static_cast<CompositionBridge*>(handle);
    return bridge && bridge->acquire(index) ? 1u : 0u;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_present(
    VibranceCompositionHandle handle,
    std::uint32_t index,
    const VibranceCompositionPresentInfo* presentInfo)
{
    auto* bridge = static_cast<CompositionBridge*>(handle);
    return bridge ?
        bridge->present(index, presentInfo) :
        VIBRANCE_COMPOSITION_PRESENT_FAILED;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_upload(
    VibranceCompositionHandle handle,
    std::uint32_t index,
    const VibranceCompositionUploadInfo* uploadInfo)
{
    auto* bridge = static_cast<CompositionBridge*>(handle);
    return bridge && bridge->upload(index, uploadInfo) ? 1u : 0u;
}

extern "C" __declspec(dllexport) std::uint32_t __cdecl
vibrance_composition_set_regions(
    VibranceCompositionHandle handle,
    const VibranceCompositionRegion* regions,
    std::uint32_t count)
{
    auto* bridge = static_cast<CompositionBridge*>(handle);
    if (!bridge || (count > 0u && !regions))
    {
        return 0u;
    }
    return bridge->set_regions(regions, count) ? 1u : 0u;
}

#endif
