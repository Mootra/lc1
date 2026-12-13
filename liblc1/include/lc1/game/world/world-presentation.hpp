#pragma once

#include "lc1/game/continent/view.hpp"
#include "lc1/game/debug/pbr-showcase.hpp"
#include "lc1/game/world/audio-presentation.hpp"
#include "lc1/game/world/character-presentation.hpp"
#include "lc1/vk/render/output-settings.hpp"
#include "lc1/vk/resources/gpu-font.hpp"

namespace lc1 {

class DialogCatalog;

struct WorldPresentationInput {
    bool cycle_lighting = false;
    bool toggle_showcase_motion = false;
    int exposure_steps = 0;
    bool first_person = false;
};

struct GameLocation {
    std::string_view region;
    std::string_view place;
};

// Manages GPU resources.
//
// Owns presentation resources. Device, continent and snapshot outlive this presentation;
// submitted GPU work must complete before teardown. Character transforms live only in GameWorld.
class WorldPresentation {
  public:
    WorldPresentation(Device const &device, std::filesystem::path const &asset_root,
                      std::filesystem::path const &presentation_root, Continent const &continent,
                      WorldSnapshot const &world, OutputSettings output, PlayerId observer,
                      DialogCatalog const &dialogs);

    WorldPresentation(WorldPresentation const &) = delete;
    WorldPresentation &operator=(WorldPresentation const &) = delete;
    WorldPresentation(WorldPresentation &&) = delete;
    WorldPresentation &operator=(WorldPresentation &&) = delete;

    ~WorldPresentation() = default;

    scene::Model const &character_model(std::uint32_t keyid) const;
    scene::Model const *weapon_model(std::uint32_t keyid) const;

    // Advance animation before the camera reads its mount.
    // Time is the finite, nonnegative render delta accepted by GameSession.
    void update(float delta_seconds, WorldPresentationInput const &input);
    // Called after the camera has read the final animated pose.
    void update_listener(scene::FpsCamera const &camera);
    void set_volume(float volume_percent);
    audio::AudioContext const &audio_context() const;
    glm::mat4 observer_eye_transform() const;
    scene::Scene const &scene() const;
    // Shares GPU assets; returned poses include the selected character and current equipment.
    CharacterPreview character_preview(CharacterId id, float yaw, float zoom) const;
    CharacterPreview item_preview(std::uint32_t resource, float yaw, float zoom) const;
    std::vector<WorldTextItem> world_labels(scene::FpsCamera const &camera) const;

    OutputSettings const &output() const;

    GpuFont const &font() const;

    GameLocation location() const;
    std::string_view lighting_name() const;

    bool showcase_animated() const;
    double time_of_day() const;
    float time_rate() const;
    // Finite multiplier in [0.01, 100], validated by the UI.
    void set_time_rate(float rate);
    int grass_density() const;
    // UI-validated density level in [0, 8], where 4 is the default.
    void set_grass_density(int density);
    FogSettings &fog_settings();

    std::uint32_t object_capacity() const;

  private:
    void update_scene(float delta_seconds, bool first_person);
    // Main-thread snapshot and immutable continent borrows; both outlive this presentation.
    WorldSnapshot const *world_;
    Continent const *continent_;
    PlayerId observer_;

    struct TreeModels {
        std::array<scene::Model *, 10> stages;
        std::array<scene::Model *, 3> logs;
        std::size_t fall_animation;
        std::size_t fall_pivot;
    };

    std::map<std::uint32_t, TreeModels> tree_models_;
    std::map<std::uint32_t, std::array<scene::Model *, 4>> ore_models_;
    GpuFont const font_;
    GpuTexture const white_;
    ContinentView const continent_view_;
    demo::PbrShowcase showcase_;

    Environment environment_;
    ParticleSystem particles_;
    ModelResources resources_;
    // Scene instances borrow the assets above. The presentation components below borrow scene
    // entries.
    scene::Scene scene_;
    ItemPresentation items_;
    CharacterPresentation characters_;
    // Required scene-owned borrows, valid until scene_ is destroyed.
    std::vector<scene::Model *> showcase_models_;
    std::vector<scene::SceneLight *> lights_;
    OutputSettings output_;
    std::size_t lighting_mode_ = 0;
    bool showcase_animated_ = true;
    float showcase_time_ = 0.0F;
    int grass_density_ = 4;
    std::vector<std::pair<scene::Model *, int>> grass_models_;
    scene::SceneLight *sun_ = nullptr; // Scene-owned, valid until scene_ is destroyed.
    AudioPresentation audio_;
};

} // namespace lc1
