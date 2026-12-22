#pragma once

#include "lc1/scene/camera.hpp"
#include "lc1/scene/lights/light.hpp"
#include "lc1/scene/scene.hpp"
#include "lc1/vk/render/draw-item.hpp"
#include "lc1/vk/render/graphics-settings.hpp"

#include "lc1/vk/render/render-data.hpp"
#include <vector>

namespace lc1 {

// Immutable CPU inputs shared by the callbacks registered for one frame.
// DrawItem's mesh and material pointers still borrow GPU resource owners.
struct FrameScene {
    scene::FpsCamera camera;
    std::vector<scene::Light> lights;

    std::span<scene::Light const> shadow_lights() const
    {
        return std::span{lights}.first(std::min<std::size_t>(lights.size(), max_shadow_lights));
    }

    std::vector<DrawItem> draws;
    // One update per unique pose. Palette spans borrow immutable snapshots owned by draws.
    std::vector<MeshDeformation> deformations;
    std::optional<scene::DiffuseGi> diffuse_gi;
    glm::vec3 sky_radiance;
    // Resolved at registration: scenes without their own sky keep the neutral default,
    // and both the clear colour and the cloud ambient read this one value.
    glm::vec3 sky_color;
    float sky_seconds = 0;
    std::optional<scene::DistanceFog> fog;
    std::vector<scene::Particle> particles;
    GraphicsSettings graphics;
    std::shared_ptr<WaterField const> water_field;
};

} // namespace lc1
