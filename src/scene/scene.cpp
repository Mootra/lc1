#include "lc1/scene/scene.hpp"
#include "lc1/error.hpp"
#include "lc1/vk/resources/gpu-mesh.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <functional>
#include <future>
#include <limits>
#include <mutex>
#include <thread>

namespace lc1::scene {
struct Scene::SkinningWorkers {
    std::mutex mutex;
    std::condition_variable_any ready;
    std::vector<std::packaged_task<void()>> jobs;
    // Destroy/join workers before their queue and synchronization objects.
    std::vector<std::jthread> threads;

    explicit SkinningWorkers(unsigned count) : jobs(count)
    {
        threads.reserve(count);
        for (unsigned i = 0; i < count; ++i)
            threads.emplace_back([this, i](std::stop_token stop) {
                for (;;) {
                    std::packaged_task<void()> job;
                    {
                        std::unique_lock lock{mutex};
                        if (!ready.wait(lock, stop, [&] { return jobs[i].valid(); }))
                            return;
                        job = std::move(jobs[i]);
                    }
                    job();
                }
            });
    }

    void run(std::function<void()> const &deform)
    {
        std::vector<std::packaged_task<void()>> batch;
        std::vector<std::future<void>> results;
        batch.reserve(threads.size() + 1);
        results.reserve(threads.size() + 1);
        // Finish all potentially throwing allocations before publishing borrowed work.
        for (std::size_t i = 0; i <= threads.size(); ++i) {
            batch.emplace_back(deform);
            results.push_back(batch.back().get_future());
        }
        {
            std::lock_guard lock{mutex};
            for (std::size_t i = 0; i < threads.size(); ++i)
                jobs[i] = std::move(batch[i]);
        }
        ready.notify_all();
        batch.back()();
        // Join the whole batch before propagating any worker's exception.
        for (auto &result : results)
            result.wait();
        for (auto &result : results)
            result.get();
    }
};

Scene::Scene() = default;
Scene::~Scene() = default;
Scene::Scene(Scene &&) noexcept = default;
Scene &Scene::operator=(Scene &&) noexcept = default;

namespace {
template <typename Collection, typename T> void remove_owned(Collection &entries, T const *entry)
{
    auto const found = entries.find(entry);
    if (found == entries.end())
        fail("object does not belong to this scene");
    entries.erase(found);
}
} // namespace

void Scene::set_diffuse_gi(std::optional<DiffuseGi> settings)
{
    if (settings) {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(settings->center[axis]) ||
                !std::isfinite(settings->sky_radiance[axis]) || settings->sky_radiance[axis] < 0)
                fail("diffuse GI requires a finite center and finite nonnegative sky radiance");
    }
    diffuse_gi_ = settings;
}

std::optional<DiffuseGi> const &Scene::diffuse_gi() const
{
    return diffuse_gi_;
}

void Scene::set_sky(std::optional<Sky> sky)
{
    if (sky) {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(sky->color[axis]) || sky->color[axis] < 0)
                fail("sky colour must be finite and nonnegative");
    }
    sky_ = sky;
}

std::optional<Sky> const &Scene::sky() const
{
    return sky_;
}

void Scene::set_fog(std::optional<DistanceFog> settings)
{
    if (settings) {
        if (!std::isfinite(settings->start) || !std::isfinite(settings->end) ||
            settings->start < 0 || settings->end <= settings->start)
            fail("fog requires finite distances with 0 <= start < end");
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(settings->radiance[axis]) || settings->radiance[axis] < 0 ||
                settings->radiance[axis] > 65504)
                fail("fog radiance must be finite and inside the nonnegative HDR range");
    }
    fog_ = settings;
}

std::optional<DistanceFog> const &Scene::fog() const
{
    return fog_;
}

SceneLight *Scene::add_light(Light light)
{
    auto owned = std::make_unique<SceneLight>(SceneLight{light});
    auto *pointer = owned.get();
    lights_.emplace(pointer, std::move(owned));
    return pointer;
}

void Scene::remove_light(SceneLight const *light)
{
    remove_owned(lights_, light);
}

Model *Scene::add_model(Model model)
{
    if (!model.asset || &model.state.definition() != &model.asset->definition())
        fail("scene model pose does not match its GPU model");
    if (!model.material && !model.asset->has_embedded_materials())
        fail("scene model requires a material");
    if (!model.state.view_hidden_nodes.empty() &&
        model.state.view_hidden_nodes.size() != model.state.definition().nodes().size())
        throw Error("view visibility mask must match the model nodes");
    auto owned = std::make_unique<ModelEntry>(ModelEntry{.model = std::move(model)});
    auto *pointer = &owned->model;
    models_.emplace(pointer, std::move(owned));
    return pointer;
}

void Scene::remove_model(Model const *model)
{
    remove_owned(models_, model);
}

void Scene::update_animations(float delta_seconds)
{
    if (!std::isfinite(delta_seconds) || delta_seconds < 0.0F)
        fail("scene animation delta must be finite and nonnegative");
    for (auto const &[pointer, entry] : models_)
        entry->model.state.update_animation(delta_seconds);
}

void Scene::set_particles(std::vector<Particle> particles)
{
    for (auto const &particle : particles) {
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(particle.position[axis]) ||
                !std::isfinite(particle.radiance[axis]) || particle.radiance[axis] < 0)
                fail("particle position and radiance must be finite, radiance nonnegative");
        if (!std::isfinite(particle.size.x) || !std::isfinite(particle.size.y) ||
            particle.size.x <= 0 || particle.size.y <= 0 || !std::isfinite(particle.opacity) ||
            particle.opacity < 0 || particle.opacity > 1 || !std::isfinite(particle.rotation))
            fail("particle size must be positive, opacity in [0, 1], and rotation finite");
    }
    if (particles.empty())
        particles_.reset();
    else
        particles_ = std::make_shared<std::vector<Particle> const>(std::move(particles));
}

std::span<Particle const> Scene::particles() const
{
    return particles_ ? std::span<Particle const>{*particles_} : std::span<Particle const>{};
}

std::vector<Light> Scene::lights() const
{
    std::vector<Light> result;
    result.reserve(lights_.size());
    for (auto const &[pointer, light] : lights_)
        if (light->enabled)
            result.push_back(light->parameters);
    return result;
}

namespace {
bool outside_frustum(glm::mat4 const &projection, std::array<glm::vec3, 2> const &bounds)
{
    auto const &[lower, upper] = bounds;
    unsigned outside = 0x3f;
    for (unsigned corner = 0; corner < 8 && outside != 0; ++corner) {
        auto const clip =
            projection * glm::vec4{corner & 1 ? upper.x : lower.x, corner & 2 ? upper.y : lower.y,
                                   corner & 4 ? upper.z : lower.z, 1};
        auto const flags = static_cast<unsigned>(clip.x < -clip.w) |
                           (static_cast<unsigned>(clip.x > clip.w) << 1) |
                           (static_cast<unsigned>(clip.y < -clip.w) << 2) |
                           (static_cast<unsigned>(clip.y > clip.w) << 3) |
                           (static_cast<unsigned>(clip.z < 0) << 4) |
                           (static_cast<unsigned>(clip.z > clip.w) << 5);
        outside &= flags;
    }
    return outside != 0;
}
} // namespace

std::vector<DrawItem> Scene::draws(std::optional<glm::mat4> view_projection, DrawScope scope) const
{
    struct SkinWork {
        ModelEntry *entry;
        std::size_t index;
        bool gpu_skin;
        std::size_t count;
    };

    struct Snapshot {
        SkinResult const *skin;
        std::size_t draw;
    };

    bool const raster = scope == DrawScope::RasterOnly;
    std::vector<DrawItem> result;
    result.reserve(draw_count());
    std::vector<SkinWork> work;
    std::vector<Snapshot> snapshots;
    std::size_t vertex_count = 0;
    std::size_t next_slot = 0;
    for (auto const &[pointer, entry] : models_) {
        auto const &model = entry->model;
        auto const &state = model.state;
        auto const first_slot = next_slot;
        next_slot += state.definition().draw_count();
        if (!state.visible)
            continue;
        if (!model.asset || &state.definition() != &model.asset->definition() ||
            (!model.material && !model.asset->has_embedded_materials()))
            throw Error("scene model has invalid resource bindings");
        if (raster && !state.view_visible)
            continue;
        bool const outside =
            view_projection && state.local_bounds &&
            outside_frustum(*view_projection * state.world_transform, *state.local_bounds);
        if (raster && outside)
            continue;

        auto matrices = state.model_matrices();
        auto const instances = state.mesh_placements(matrices);
        auto const skins = model.asset->skins();
        if (!skins.empty() &&
            (entry->skin_source != model.asset || entry->skin_matrices != matrices)) {
            entry->skinned_vertices.assign(skins.size(), {});
            entry->skin_matrices = std::move(matrices);
            entry->skin_source = model.asset;
        }

        std::size_t draw_index = 0;
        auto const nodes = state.definition().nodes();
        for (std::size_t node = 0; node < nodes.size(); ++node) {
            if (!nodes[node].mesh_index)
                continue;
            auto const slot = first_slot + draw_index;
            auto const &placement = instances[draw_index++];
            auto const &mesh = model.asset->meshes()[placement.mesh];
            auto const skin = model.asset->skin_index(node);
            std::optional<std::uint32_t> count;
            if (!state.view_visible ||
                (state.use_view_indices && !state.view_hidden_nodes.empty() &&
                 state.view_hidden_nodes[node]))
                count = 0;
            else if (skin && state.use_view_indices)
                count = skins[*skin].view_index_count;
            if (raster && count == 0)
                continue;
            bool culled = outside;
            std::array<glm::vec3, 2> bounds{};
            if (scope != DrawScope::Full) {
                bounds =
                    skin ? model.asset->skin_bounds(*skin, entry->skin_matrices) : mesh.bounds();
                if (view_projection && !state.local_bounds)
                    culled = outside_frustum(*view_projection * placement.model_matrix, bounds);
                if (raster && culled)
                    continue;
            }
            auto &draw = result.emplace_back(DrawItem{
                .mesh = &mesh,
                .material = model.material ? model.material
                                           : &model.asset->embedded_material(placement.mesh),
                .model_matrix = placement.model_matrix,
                .casts_shadow = state.casts_shadow,
                .depth_bias = state.depth_bias,
                .view_index_count = count,
                .geometry_slot = slot,
                .outside_view = culled});
            if (skin) {
                auto const &cached = entry->skinned_vertices[*skin];
                auto const &groups = model.asset->skin_groups(*skin);
                bool const gpu_skin = scope != DrawScope::Full;
                if (gpu_skin ? !cached.transforms : !cached.vertices) {
                    auto const size =
                        gpu_skin ? groups.representatives.size() : skins[*skin].vertices.size();
                    work.push_back({entry.get(), *skin, gpu_skin, size});
                    vertex_count += size;
                }
                if (gpu_skin) {
                    if (groups.alternate_mesh)
                        draw.mesh = groups.alternate_mesh.get();
                    draw.skin_groups = groups.indices;
                    draw.skinned_bounds = bounds;
                }
                draw.skin_indices = skins[*skin].indices;
                snapshots.push_back({&cached, result.size() - 1});
            }
        }
    }
    // Start the largest meshes first so a late heavy mesh does not delay the whole batch.
    std::ranges::sort(work, std::greater{}, &SkinWork::count);
    std::atomic_size_t next{0};
    auto deform = [&] {
        for (auto i = next.fetch_add(1, std::memory_order_relaxed); i < work.size();
             i = next.fetch_add(1, std::memory_order_relaxed)) {
            auto &item = work[i];
            auto const &model = item.entry->model;
            if (item.gpu_skin) {
                auto const &groups = model.asset->skin_groups(item.index);
                item.entry->skinned_vertices[item.index].transforms =
                    std::make_shared<std::vector<glm::mat4x3> const>(model.state.skin_transforms(
                        model.asset->skins()[item.index], item.entry->skin_matrices,
                        groups.representatives));
                continue;
            }
            auto vertices = std::make_shared<std::vector<Vertex> const>(model.state.skin_vertices(
                model.asset->skins()[item.index], item.entry->skin_matrices));
            std::array bounds{glm::vec3{std::numeric_limits<float>::max()},
                              glm::vec3{std::numeric_limits<float>::lowest()}};
            bool has_tangents = true;
            for (auto const &vertex : *vertices) {
                bounds[0] = glm::min(bounds[0], vertex.position);
                bounds[1] = glm::max(bounds[1], vertex.position);
                has_tangents = has_tangents && valid_tangent_frame(vertex);
            }
            item.entry->skinned_vertices[item.index] = {std::move(vertices), bounds, has_tangents};
        }
    };
    // Small previews stay serial; independent meshes share a bounded batch of workers.
    auto const workers = std::min(4U, std::max(1U, std::thread::hardware_concurrency()));
    if (vertex_count >= 32768 && work.size() > 1 && workers > 1) {
        if (!skinning_workers_)
            skinning_workers_ = std::make_unique<SkinningWorkers>(workers - 1);
        skinning_workers_->run(deform);
    }
    else
        deform();

    for (auto const &[skin, index] : snapshots) {
        auto &draw = result[index];
        if (draw.skin_groups) {
            draw.skin_transforms = skin->transforms;
            continue;
        }
        draw.skinned_vertices = skin->vertices;
        draw.skinned_bounds = skin->bounds;
        draw.skinned_has_tangents = skin->has_tangents;
    }
    return result;
}

std::size_t Scene::draw_count() const
{
    std::size_t count = 0;
    for (auto const &[pointer, entry] : models_)
        count += entry->model.state.definition().draw_count();
    return count;
}

} // namespace lc1::scene
