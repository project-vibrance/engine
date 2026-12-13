// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/glfw/panel_window.h>
#include <vibranceUI/core/logger.h>

#include <array>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace
{
void expect(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string log_text(Logger& logger)
{
    logger.flush_file_output();
    std::ifstream file(logger.output_path());
    return { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };
}

std::size_t occurrences(const std::string& text, const std::string& needle)
{
    std::size_t count = 0u;
    for (auto index = text.find(needle); index != text.npos; index = text.find(needle, index + needle.size())) ++count;
    return count;
}
}

int main(int argc, char** argv)
{
    if (argc < 2 || argc > 3) return 2;
    const bool directx12 = argc == 3 && std::string_view(argv[2]) == "--directx12";
    const auto directory = std::filesystem::absolute(argv[1]);
    std::filesystem::create_directories(directory);
    LoggerOutputOptions logging;
    logging.directory = directory / "logs";
    Logger::configure_output(logging);
    auto& logger = *Logger::fetch_logger();
    logger.set_vulkan_validation_mode(true);
    try
    {
        GlfwPanelWindowHostOptions options;
        options.renderBackend = directx12 ? default_render_backend() : RenderBackend::eVulkan;
        options.width = options.height = 80;
        options.enableAudio = false;
        options.msaaSamples = directx12 ? 4u : 1u;
        options.transparentFramebuffer = false;
        options.focusOnShow = options.showInTaskbar = options.showInAltTab = false;
        options.configureEngine = [](EngineCreateInfo& info) {
            set_glfw_window_visible(static_cast<GLFWwindow*>(info.surfaceUserData), false);
        };
        options.makeTemplateOptions = [](Engine&) {
            GlfwPanelWindowTemplateOptions panel;
            panel.title.clear();
            panel.trafficLights.visible = false;
            panel.buildContent = [](GlfwPanelWindowTemplateContext&) {};
            return panel;
        };
        GlfwPanelWindowHost host(options);
        if (!host.open())
        {
            if (!directx12) return 77;
            throw std::runtime_error("The default Windows renderer must initialise its presentation and compute pipelines");
        }
        if (directx12)
            expect(host.engine()->render_backend() == RenderBackend::eDirectX12,
                "Windows must select DirectX 12 by default");
        expect(host.engine() && host.engine()->ready(), "The 2D renderer must become ready before any model is requested");
        const auto draw = [&] {


            Engine::begin_externally_paced_frame(60u);
            host.engine()->draw();
            Engine::end_externally_paced_frame();
        };
        draw();
        const auto startupLog = log_text(logger);
        const char* forcedApi = std::getenv("VIBRANCE_FORCE_VULKAN_12");
        if (forcedApi && std::string_view(forcedApi) == "1")
        {
            expect(startupLog.find("effective Vulkan 1.2;") != startupLog.npos &&
                startupLog.find("compatibility shaders (SPIR-V 1.5)") != startupLog.npos,
                "Forced Vulkan 1.2 must use the negotiated API and its compatible shader profile");
        }
        expect(startupLog.find("pipeline creation: rasterise_small.") == startupLog.npos &&
            startupLog.find("pipeline creation: hosted_3d_composite.") == startupLog.npos &&
            startupLog.find("pipeline creation: model_3d.") == startupLog.npos,
            "A pure 2D window must not invoke the 3D shader compiler during startup");

        if (directx12)
        {
            expect(startupLog.find("BEGIN DirectX 12 model pipeline") == startupLog.npos &&
                startupLog.find("BEGIN DirectX 12 pipeline hosted_3d_composite.comp") == startupLog.npos &&
                startupLog.find("BEGIN DirectX 12 pipeline media_2d.comp") == startupLog.npos,
                "An ordinary DirectX 12 window must defer its model and media pipelines");
        }

        if (argc == 3 && !directx12)
        {


            host.engine()->renderer2d_scene().create_model({ 40.0f, 40.0f }, { 60.0f, 60.0f });
            draw();
            expect(log_text(logger).find("pipeline creation: rasterise_small.") != std::string::npos,
                "A scene-authored model must initialise its pipelines before command recording");
        }



        const std::array<float, 9> positions { -0.5f, -0.5f, 0.0f, 0.5f, -0.5f, 0.0f, 0.0f, 0.5f, 0.0f };
        const std::array<std::uint16_t, 3> indices { 0u, 1u, 2u };
        {
            std::ofstream buffer(directory / "triangle.bin", std::ios::binary);
            buffer.write(reinterpret_cast<const char*>(positions.data()), sizeof(positions));
            buffer.write(reinterpret_cast<const char*>(indices.data()), sizeof(indices));
            std::ofstream model(directory / "triangle.gltf");
            model << R"({"asset":{"version":"2.0"},"buffers":[{"uri":"triangle.bin","byteLength":42}],"bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[-0.5,-0.5,0],"max":[0.5,0.5,0]},{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}],"nodes":[{"mesh":0}],"scenes":[{"nodes":[0]}],"scene":0})";
        }
        const auto model = host.engine()->load_model_3d(directory / "triangle.gltf");
        expect(model.valid() && model.triangleCount == 1u, "The first model request must still upload valid geometry");
        Model3DComponent component;
        component.set_model(model);
        host.engine()->renderer2d_scene().create_model({ 40.0f, 40.0f }, { 60.0f, 60.0f }, component);
        for (unsigned frame = 0u; frame < 3u; ++frame) draw();
        const auto again = host.engine()->load_model_3d(directory / "triangle.gltf");
        expect(again.id == model.id, "Repeated model requests must retain the existing asset cache");
        expect(host.engine()->ready(), "The renderer must remain ready after drawing a hosted model");
        const auto modelLog = log_text(logger);
        if (!directx12)
        {
            for (const auto* name : { "rasterise_small", "hosted_3d_composite", "model_3d" })
                expect(occurrences(modelLog, std::string("pipeline creation: ") + name + ".") == 1u,
                    "Deferred 3D pipelines must compile once, including after repeated model loads");
        }
        host.close();
        if (directx12)
        {
            expect(host.open(), "The DirectX 12 window must reopen after releasing its previous renderer");
            draw();
            expect(host.engine()->ready(), "The reopened window must draw using the shared pipelines");
            host.close();
            const auto reopenedLog = log_text(logger);
            expect(occurrences(reopenedLog, "BEGIN DirectX 12 pipeline shape_2d.comp") == 1u &&
                occurrences(reopenedLog, "BEGIN DirectX 12 model pipeline") == 1u,
                "DirectX 12 windows on the same adapter must share compiled pipelines");
        }
        terminate_glfw();
        const auto completedLog = log_text(logger);
        expect(completedLog.find("D3D12 debug layer:") == completedLog.npos &&
            completedLog.find("Validation Error") == completedLog.npos &&
            completedLog.find("VUID-") == completedLog.npos,
            "Renderer startup, model upload, drawing and teardown must not produce validation errors");
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        terminate_glfw();
        return 1;
    }
}
