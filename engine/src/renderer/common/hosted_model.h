// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/common/render_types.h>
#include <vibranceUI/renderer/common/renderer2d_components.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>

namespace vibrance::renderer
{
    inline glm::mat4 make_model_matrix(const Renderer3DModelBatch& model)
    {
        glm::mat4 matrix { 1.0f };
        matrix = glm::translate(matrix, model.position);
        matrix = glm::rotate(matrix, model.rotationRadians.x, glm::vec3 { 1.0f, 0.0f, 0.0f });
        matrix = glm::rotate(matrix, model.rotationRadians.y, glm::vec3 { 0.0f, 1.0f, 0.0f });
        matrix = glm::rotate(matrix, model.rotationRadians.z, glm::vec3 { 0.0f, 0.0f, 1.0f });
        matrix = glm::scale(matrix, model.scale);
        return matrix;
    }

    struct HostedModelConstants
    {
        RasterPushConstants raster;
        Model3DPushConstants graphics;
    };

    inline glm::mat3 make_normal_matrix(const glm::mat4& modelMatrix)
    {
        const glm::mat3 model3 = glm::mat3(modelMatrix);
        const float determinant = glm::determinant(model3);
        if (std::abs(determinant) <= 0.000001f)
        {
            return glm::mat3 { 1.0f };
        }
        return glm::transpose(glm::inverse(model3));
    }

    inline HostedModelConstants make_hosted_model_constants(const Renderer3DModelBatch& model, bool invertY)
    {

        const float width = std::max(model.viewportRect.z, 1.0f);
        const float height = std::max(model.viewportRect.w, 1.0f);
        const float aspect = width / height;
        const float nearPlane = std::max(model.nearPlane, 0.0001f);
        const float farPlane = std::max(model.farPlane, nearPlane + 0.0001f);
        const float fov = std::clamp(model.fieldOfViewRadians, 0.01f, 3.0f);

        glm::mat4 projection = glm::perspectiveRH_ZO(fov, aspect, nearPlane, farPlane);
        if (invertY) projection[1][1] *= -1.0f;

        const glm::vec3 viewDirection = model.cameraTarget - model.cameraPosition;
        const glm::vec3 safeTarget = glm::length(viewDirection) > 0.0001f
            ? model.cameraTarget
            : model.cameraPosition + glm::vec3 { 0.0f, 0.0f, -1.0f };
        const glm::mat4 view = glm::lookAt(model.cameraPosition, safeTarget, glm::vec3 { 0.0f, 1.0f, 0.0f });
        const glm::mat4 modelMatrix = make_model_matrix(model);
        const glm::mat3 normalMatrix = make_normal_matrix(modelMatrix);
        const glm::vec3 lightDirection = glm::length2(model.lightDirection) > 0.0001f
            ? glm::normalize(model.lightDirection)
            : glm::normalize(glm::vec3 { -0.35f, 0.65f, 0.68f });

        HostedModelConstants constants = {};
        constants.raster.worldToClip = projection * view * modelMatrix;
        constants.raster.viewportRect = model.viewportRect;
        constants.raster.clipRect = model.clipRect;
        constants.raster.materialColor = model.materialColor;

        constants.graphics.worldToClip = constants.raster.worldToClip;
        constants.graphics.normalToWorld0 = glm::vec4(normalMatrix[0], lightDirection.x);
        constants.graphics.normalToWorld1 = glm::vec4(normalMatrix[1], lightDirection.y);
        constants.graphics.normalToWorld2 = glm::vec4(normalMatrix[2], lightDirection.z);
        constants.graphics.materialColor = model.materialColor;
        return constants;
    }

}
