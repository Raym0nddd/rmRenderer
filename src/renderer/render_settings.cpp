#include "renderer/render_settings.hpp"
#include "renderer/forward_renderer.hpp"

#include <nlohmann/json.hpp>
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <type_traits>

namespace rmRenderer
{
    namespace
    {
        using Json = nlohmann::json;

        void checkFields(const Json &object, std::initializer_list<std::string_view> names, const char *section)
        {
            if (!object.is_object())
            {
                throw std::invalid_argument(std::string(section) + " must be an object");
            }
            for (const auto &[key, value] : object.items())
            {
                if (std::find(names.begin(), names.end(), key) == names.end())
                {
                    throw std::invalid_argument(std::string("Unknown field in ") + section + ": " + key);
                }
            }
        }

        template <typename T>
        T number(const Json &value, const char *name, T low, T high)
        {
            if (!value.is_number() || (std::is_integral_v<T> && !value.is_number_integer()))
            {
                throw std::invalid_argument(std::string("Invalid number for ") + name);
            }
            const double raw = value.get<double>();
            // Compare floats at their runtime precision, but validate integers before narrowing.
            using Comparison = std::conditional_t<std::is_integral_v<T>, double, T>;
            if (!std::isfinite(raw) || static_cast<Comparison>(raw) < low || static_cast<Comparison>(raw) > high)
            {
                throw std::invalid_argument(std::string("Out of range: ") + name);
            }
            return static_cast<T>(raw);
        }

        template <typename T>
        void readNumber(const Json &object, const char *key, T &field, T low, T high)
        {
            if (object.contains(key))
            {
                field = number(object.at(key), key, low, high);
            }
        }

        glm::vec3 vector3(const Json &object, const char *name, float low = -std::numeric_limits<float>::max(),
            float high = std::numeric_limits<float>::max())
        {
            const auto &values = object.at(name);
            if (!values.is_array() || values.size() != 3)
            {
                throw std::invalid_argument(std::string(name) + " must contain three numbers");
            }
            glm::vec3 result;
            for (int i = 0; i < 3; ++i)
            {
                result[i] = number(values.at(i), name, low, high);
            }
            return result;
        }

        CameraView parseCamera(const Json &json)
        {
            checkFields(json, {"eye", "target", "up", "verticalFovDegrees", "near", "far"}, "camera");
            CameraView view;
            view.eye = vector3(json, "eye");
            view.target = vector3(json, "target");
            view.up = vector3(json, "up");
            const float fov = number(json.at("verticalFovDegrees"), "verticalFovDegrees", 0.0f, 180.0f);
            view.verticalFov = glm::radians(fov);
            view.nearPlane = number(json.at("near"), "near", 0.0f, std::numeric_limits<float>::max());
            view.farPlane = number(json.at("far"), "far", 0.0f, std::numeric_limits<float>::max());
            const auto front = view.target - view.eye;
            const float rightLength = glm::length(glm::cross(front, view.up));
            if (!(rightLength > 0.0f) || !std::isfinite(rightLength) || fov <= 0.0f || fov >= 180.0f ||
                view.nearPlane <= 0.0f || view.nearPlane >= view.farPlane)
            {
                throw std::invalid_argument("Invalid camera basis, field of view or clipping planes");
            }
            return view;
        }

        EnvironmentSettings parseEnvironment(const Json &json, const std::filesystem::path &directory)
        {
            checkFields(json, {"ibl", "showSkybox", "backgroundSrgb"}, "environment");
            EnvironmentSettings settings;
            if (json.contains("ibl"))
            {
                const auto path = json.at("ibl").get<std::string>();
                settings.iblPath = directory / std::filesystem::path(std::u8string(path.begin(), path.end()));
                if (!std::filesystem::is_regular_file(*settings.iblPath))
                {
                    throw std::invalid_argument("IBL file not found: " + settings.iblPath->string());
                }
            }
            settings.showSkybox = json.value("showSkybox", false);
            if (settings.showSkybox && !settings.iblPath)
            {
                throw std::invalid_argument("showSkybox requires an IBL file");
            }
            if (json.contains("backgroundSrgb"))
            {
                settings.backgroundSrgb = vector3(json, "backgroundSrgb", 0.0f, 1.0f);
            }
            return settings;
        }

        constexpr const char *aaModes[] = {"none", "msaa", "fxaa", "taa"};
        constexpr const char *aoModes[] = {"none", "ssao", "gtao"};
        constexpr const char *reflectionModes[] = {"off", "linear-ssr", "hierarchical-ssr", "sssr"};

        template <typename Mode, size_t N>
        Mode parseMode(const Json &json, const char *const (&names)[N])
        {
            const auto mode = json.at("mode").get<std::string>();
            for (size_t i = 0; i < N; ++i)
            {
                if (mode == names[i])
                {
                    return static_cast<Mode>(i);
                }
            }
            throw std::invalid_argument("Unknown render mode: " + mode);
        }

        AntiAliasingSettings parseAntiAliasing(const Json &json)
        {
            checkFields(json, {"mode", "taa", "fxaa", "msaaSamples"}, "antiAliasing");
            AntiAliasingSettings aa;
            aa.mode = parseMode<AntiAliasingMode>(json, aaModes);
            if (json.contains("taa"))
            {
                const auto &taa = json.at("taa");
                checkFields(taa, {"historyWeight", "reactiveStrength"}, "taa");
                readNumber(taa, "historyWeight", aa.taa.historyWeight, 0.0f, 1.0f);
                readNumber(taa, "reactiveStrength", aa.taa.reactiveStrength, 0.0f, 1.0f);
            }
            if (json.contains("fxaa"))
            {
                const auto &fxaa = json.at("fxaa");
                checkFields(fxaa, {"edgeThreshold", "edgeThresholdMin", "subpixelQuality"}, "fxaa");
                readNumber(fxaa, "edgeThreshold", aa.fxaa.edgeThreshold, 0.0f, 1.0f);
                readNumber(fxaa, "edgeThresholdMin", aa.fxaa.edgeThresholdMin, 0.0f, 1.0f);
                readNumber(fxaa, "subpixelQuality", aa.fxaa.subpixelQuality, 0.0f, 1.0f);
            }
            if (json.contains("msaaSamples"))
            {
                const int samples = number(json.at("msaaSamples"), "msaaSamples", 2, 4);
                if (samples != 2 && samples != 4)
                {
                    throw std::invalid_argument("msaaSamples must be 2 or 4");
                }
                aa.msaaSamples = static_cast<vk::SampleCountFlagBits>(samples);
            }
            return aa;
        }

        AmbientOcclusionSettings parseAmbientOcclusion(const Json &json)
        {
            checkFields(json, {"mode", "ssao", "gtao"}, "ambientOcclusion");
            AmbientOcclusionSettings ao;
            ao.mode = parseMode<AmbientOcclusionMode>(json, aoModes);
            if (json.contains("ssao"))
            {
                const auto &ssao = json.at("ssao");
                checkFields(ssao, {"radius", "falloffStart", "bias", "intensity", "sampleCount"}, "ssao");
                readNumber(ssao, "radius", ao.ssao.radius, 0.05f, 10.0f);
                readNumber(ssao, "falloffStart", ao.ssao.falloffStart, 0.0f, 0.99f);
                readNumber(ssao, "bias", ao.ssao.bias, 0.0f, 1.0f);
                readNumber(ssao, "intensity", ao.ssao.intensity, 0.0f, 4.0f);
                readNumber(ssao, "sampleCount", ao.ssao.sampleCount, 1u, 32u);
            }
            if (json.contains("gtao"))
            {
                const auto &gtao = json.at("gtao");
                checkFields(gtao, {"radius", "falloffStart", "thickness", "intensity", "sliceCount", "stepsPerSlice"}, "gtao");
                readNumber(gtao, "radius", ao.gtao.radius, 0.05f, 10.0f);
                readNumber(gtao, "falloffStart", ao.gtao.falloffStart, 0.0f, 0.99f);
                readNumber(gtao, "thickness", ao.gtao.thickness, 0.0f, 2.0f);
                readNumber(gtao, "intensity", ao.gtao.intensity, 0.0f, 4.0f);
                readNumber(gtao, "sliceCount", ao.gtao.sliceCount, 1u, 8u);
                readNumber(gtao, "stepsPerSlice", ao.gtao.stepsPerSlice, 1u, 8u);
            }
            return ao;
        }

        ReflectionSettings parseReflections(const Json &json)
        {
            checkFields(json, {"mode", "maxDistance", "thickness", "normalBias", "roughnessThreshold",
                "historyWeight", "maxSteps", "temporalDenoising"}, "reflections");
            ReflectionSettings settings;
            settings.mode = parseMode<ReflectionMode>(json, reflectionModes);
            readNumber(json, "maxDistance", settings.maxDistance, 0.1f, 1000.0f);
            readNumber(json, "thickness", settings.thickness, 0.001f, 10.0f);
            readNumber(json, "normalBias", settings.normalBias, 0.0f, 1.0f);
            readNumber(json, "roughnessThreshold", settings.roughnessThreshold, 0.05f, 1.0f);
            readNumber(json, "historyWeight", settings.historyWeight, 0.0f, 0.98f);
            readNumber(json, "maxSteps", settings.maxSteps, 8u, 1024u);
            settings.temporalDenoising = json.value("temporalDenoising", settings.temporalDenoising);
            return settings;
        }
    }

    RenderSettingsFile loadRenderSettings(const std::filesystem::path &path)
    {
        std::ifstream input(path);
        if (!input)
        {
            throw std::runtime_error("Cannot open settings: " + path.string());
        }
        const auto json = Json::parse(input);
        checkFields(json, {"dimensions", "camera", "environment", "antiAliasing", "ambientOcclusion",
            "reflections", "capture"}, "settings");
        RenderSettingsFile file;
        if (json.contains("dimensions"))
        {
            const auto &size = json.at("dimensions");
            checkFields(size, {"width", "height"}, "dimensions");
            file.dimensions = glm::ivec2(
                number(size.at("width"), "width", 1, std::numeric_limits<int>::max()),
                number(size.at("height"), "height", 1, std::numeric_limits<int>::max()));
        }
        if (json.contains("capture"))
        {
            const auto &capture = json.at("capture");
            checkFields(capture, {"frames", "fixedTimestepSeconds"}, "capture");
            if (capture.contains("frames"))
            {
                file.frameCount = number(capture.at("frames"), "frames", 1u, std::numeric_limits<uint32_t>::max());
            }
            if (capture.contains("fixedTimestepSeconds"))
            {
                file.fixedTimestepSeconds = number(capture.at("fixedTimestepSeconds"), "fixedTimestepSeconds",
                    std::numeric_limits<double>::min(), std::numeric_limits<double>::max());
            }
        }
        if (json.contains("camera"))
        {
            file.settings.camera = parseCamera(json.at("camera"));
        }
        if (json.contains("environment"))
        {
            file.settings.environment = parseEnvironment(json.at("environment"), path.parent_path());
        }
        if (json.contains("antiAliasing"))
        {
            file.settings.antiAliasing = parseAntiAliasing(json.at("antiAliasing"));
        }
        if (json.contains("ambientOcclusion"))
        {
            file.settings.ambientOcclusion = parseAmbientOcclusion(json.at("ambientOcclusion"));
        }
        if (json.contains("reflections"))
        {
            file.settings.reflections = parseReflections(json.at("reflections"));
        }
        return file;
    }

    void exportRenderSettings(const std::filesystem::path &path, const ForwardRenderer &renderer)
    {
        const Json settings = {
            {"antiAliasing", {{"mode", aaModes[static_cast<size_t>(renderer.getActiveAntiAliasingSettings().mode)]}}},
            {"ambientOcclusion", {{"mode", aoModes[static_cast<size_t>(renderer.getActiveAmbientOcclusionSettings().mode)]}}},
            {"reflections", {{"mode", reflectionModes[static_cast<size_t>(renderer.getActiveReflectionSettings().mode)]}}},
        };
        std::ofstream output(path);
        output.exceptions(std::ios::failbit | std::ios::badbit);
        output << settings.dump(4) << '\n';
        output.close();
    }
}
