#include "layout.hpp"
#include "lc1/game/continent/continent.hpp"

namespace lc1 {

void add_mill_walk(ContinentData &data)
{
    using enum ContinentSurface;
    auto block = [&](glm::vec3 a, glm::vec3 b, ContinentSurface finish, bool solid = true,
                     bool walkable = false, BlockShape shape = BlockShape::Box) {
        data.blocks.push_back({a, b, finish, solid, walkable, shape});
    };
    auto lantern = [&](float x, float z, float height) {
        block({x - .155F, height, z - .155F}, {x + .155F, height + .36F, z + .155F}, Canvas, false,
              false, BlockShape::CylinderY);
        for (float y : {height - .045F, height + .36F})
            block({x - .18F, y, z - .18F}, {x + .18F, y + .05F, z + .18F}, Roof, false);
    };

    // Leave the western elevation open to the falls. The two roof tiers
    // share a ridge line and can be identified from the road junction.
    auto first = data.blocks.size();
    data.patches.push_back({{{-29, 21}, {-21, 33}}, Stone});
    block({-28, 0, 22}, {-22, .22F, 28}, Stone, true, true);
    for (float x : {-27.6F, -22.4F})
        for (float z : {22.4F, 27.6F}) {
            block({x - .22F, .22F, z - .22F}, {x + .22F, .58F, z + .22F}, Stone);
            block({x - .12F, .58F, z - .12F}, {x + .12F, 3.55F, z + .12F}, Roof, true, false,
                  BlockShape::CylinderY);
            for (float y : {.6F, 3.1F})
                block({x - .17F, y, z - .17F}, {x + .17F, y + .14F, z + .17F}, Wood, false);
            lantern(x, z + (z < 25 ? -.55F : .55F), 2.95F);
        }
    for (float z : {22.35F, 27.65F})
        block({-28.7F, 3.35F, z - .13F}, {-21.3F, 3.62F, z + .13F}, Wood);
    block({-28.75F, 3.62F, 21.2F}, {-21.25F, 5.35F, 28.8F}, Roof, true, false, BlockShape::GableX);
    block({-27, 4.8F, 23}, {-23, 5.6F, 27}, Wood);
    block({-27.65F, 5.6F, 22.5F}, {-22.35F, 6.95F, 27.5F}, Roof, true, false, BlockShape::GableX);
    block({-27.3F, .22F, 22.55F}, {-22.7F, .72F, 23}, Wood);
    block({-23, .22F, 23}, {-22.55F, .72F, 26.8F}, Wood);
    finish_building(data, first, {{{-28, 22}, {-22, 28}}, 0, {"pavilion", 3.62F, 3.33F}});

    // The axle projects from the plaster mill through the bank to the paddles.
    first = data.blocks.size();
    data.patches.push_back({{{-30, 43}, {-23, 52}}, Stone});
    block({-30.5F, -.6F, 44}, {-25.5F, .8F, 50}, Stone);
    block({-30.4F, .8F, 44.1F}, {-25.6F, 4.5F, 49.9F}, Plaster);
    for (float x : {-30.45F, -25.55F})
        for (float z : {44.15F, 47.F, 49.85F})
            block({x - .1F, .8F, z - .11F}, {x + .1F, 4.6F, z + .11F}, Wood, false);
    for (float y : {.8F, 3.F, 4.28F})
        block({-30.55F, y, 43.95F}, {-25.45F, y + .14F, 50.05F}, Wood, false);
    block({-31.15F, 4.5F, 43.4F}, {-24.85F, 6.9F, 50.6F}, Roof, true, false, BlockShape::GableZ);
    block({-28.8F, .15F, 49.85F}, {-27.2F, 2.85F, 50.12F}, Wood, false);
    for (float z : {45.6F, 48.4F})
        block({-25.62F, 1.6F, z - .56F}, {-25.49F, 2.66F, z + .56F}, Window, false);
    block({-28.7F, 4.85F, 49.93F}, {-27.3F, 5.8F, 50.05F}, Window, false);
    block({-33.55F, 1.63F, 47.83F}, {-30.4F, 1.97F, 48.17F}, Wood, true, false,
          BlockShape::CylinderX);
    data.anchors.emplace("MillWheel", glm::vec3{-32.8F, 1.8F, 48});
    finish_building(data, first, {{{-30.5F, 44}, {-25.5F, 50}}, -.6F, {"mill", 4.5F, 2.4F}});

    // Flush deck: each plank ends at the same support height as both approaches.
    first = data.blocks.size();
    block({-36, -.26F, 53.25F}, {-27, 0, 56.75F}, Wood, true, true);
    for (int i = 0; i < 30; ++i) {
        float const x = -36 + i * .3F;
        block({x, .001F, 53.25F}, {x + .289F, .025F, 56.75F}, i % 4 == 0 ? Wood : Canvas, false);
    }
    for (float z : {53.38F, 56.62F}) {
        for (int i = 0; i <= 8; ++i) {
            float const x = -36 + i * 1.125F;
            bool const end = i == 0 || i == 8;
            float const h = end ? 1.85F : 1.06F;
            block({x - .1F, -.3F, z - .1F}, {x + .1F, h, z + .1F}, Wood);
            block({x - .14F, h, z - .14F}, {x + .14F, h + .09F, z + .14F}, Roof, false);
            if (end) {
                block({x - .26F, -.65F, z - .26F}, {x + .26F, .33F, z + .26F}, Stone);
                lantern(x, z, h + .09F);
            }
        }
        for (float y : {.32F, .86F})
            block({-36, y, z - .07F}, {-27, y + .11F, z + .07F}, Roof);
    }
    finish_building(data, first, {{{-36, 53.25F}, {-27, 56.75F}}, -.26F});

    // A paired banner motif marks both places where the loop meets the main route.
    for (auto p : {glm::vec2{-6, 19}, glm::vec2{-6, 79}}) {
        block({p.x - .25F, 0, p.y - .25F}, {p.x + .25F, .52F, p.y + .25F}, Stone);
        block({p.x - .08F, .52F, p.y - .08F}, {p.x + .08F, 3.65F, p.y + .08F}, Wood);
        block({p.x - 1.3F, 3.34F, p.y - .08F}, {p.x + .3F, 3.45F, p.y + .08F}, Wood, false);
        block({p.x - 1.1F, 1.21F, p.y - .03F}, {p.x - .35F, 3.34F, p.y + .03F}, Roof, false);
        for (float y : {1.46F, 2.95F})
            block({p.x - 1.1F, y, p.y - .04F}, {p.x - .35F, y + .09F, p.y + .04F}, Canvas, false);
    }
    // The same red and ochre motif leads uphill, even in the snow.
    for (std::size_t i = 1; i < data.pilgrim_path.size(); ++i) {
        auto const a = data.pilgrim_path[i - 1], b = data.pilgrim_path[i];
        auto const side = glm::normalize(glm::vec3{a.z - b.z, 0, b.x - a.x});
        int const count = 1 + int(glm::distance(a, b) / 13);
        for (int k = 0; k < count; ++k) {
            auto const foot = glm::mix(a, b, (k + .5F) / count) + side * 1.48F;
            block(foot - glm::vec3{.22F, .35F, .22F}, foot + glm::vec3{.22F, .8F, .22F}, Stone);
            block(foot + glm::vec3{-.26F, .8F, -.26F}, foot + glm::vec3{.26F, 1, .26F}, Roof,
                  false);
            if (k == 0) {
                block(foot + glm::vec3{-.06F, 1, -.06F}, foot + glm::vec3{.06F, 2.7F, .06F}, Wood,
                      false);
                block(foot + glm::vec3{0, 1.6F, -.025F}, foot + glm::vec3{.67F, 2.6F, .025F}, Roof,
                      false);
                block(foot + glm::vec3{0, 1.71F, -.03F}, foot + glm::vec3{.67F, 1.79F, .03F},
                      Canvas, false);
            }
        }
    }

    // The aqueduct's centre span is missing. The last intact arch straddles
    // the path, with the old channel left high above the present falls.
    for (float z : {54.F, 64.F, 85.F, 96.F, 107.F}) {
        float const top = z == 64 ? 92.F : z == 107 ? 83.F : 101.F;
        block({-135, -1, z - 1.85F}, {-129, top - 16, z + 1.85F}, Stone);
        for (float y = 8; y < top - 17; y += 8) {
            block({-135.22F, y, z - 2.12F}, {-128.78F, y + .68F, z + 2.12F}, Stone, false);
            for (float side : {-1.F, 1.F}) {
                float const edge = z + 1.45F * side;
                block({-129.02F, y + .68F, edge - .24F}, {-128.62F, y + 8, edge + .24F}, Stone,
                      false);
            }
        }
        block({-134.4F, top - 16, z - 1.32F}, {-129.6F, top, z + 1.32F}, Stone);
        for (float y = top - 14; y < top; y += 6.F)
            block({-135, y, z - 1.8F}, {-129, y + .7F, z + 1.8F}, Window, false);
        block({-135, top, z - 2.4F}, {-129, top + 1, z + 2.4F}, Stone);
        if (z == 85 || z == 96) {
            block({-129.55F, top - 14, z - .85F}, {-129.39F, top - 2, z + .85F}, Roof, false);
            for (float y : {top - 13, top - 4})
                block({-129.4F, y, z - .86F}, {-129.32F, y + .35F, z + .86F}, Canvas, false);
            for (float side : {-1.F, 1.F})
                for (int course = 0; course < 5; ++course) {
                    float const end = z + side * (1.5F + .19F * course * course);
                    block({-134.6F, 95 + course, std::min(z, end)},
                          {-129.4F, 96 + course, std::max(z, end)}, Stone);
                }
        }
    }
    for (int i = 0; i < 6; ++i) {
        float const reach = 1.5F + .15F * i * i;
        block({-134.7F, 85.F + i, 54}, {-129.3F, 86.F + i, 54 + reach}, Stone);
        block({-134.7F, 85.F + i, 64 - reach}, {-129.3F, 86.F + i, 64}, Stone);
    }
    block({-135, 91, 52}, {-129, 92.5F, 68}, Stone);
    for (int i = 0; i < 4; ++i) {
        block({-134.5F, 92.5F + i, 55.F + i * 1.6F}, {-129.5F, 93.5F + i, 57.F + i * 1.6F}, Stone,
              false);
    }
    block({-135, 100, 80}, {-129, 102, 101}, Stone);
    for (float x : {-135.F, -129.6F})
        block({x, 102, 80}, {x + .6F, 103.5F, 101}, Window);

    // Four battered piers and a fractured roof frame the abandoned alarm bell.
    first = data.blocks.size();
    for (float x : {-219.F, -209.F})
        for (float z : {92.5F, 100.F}) {
            bool const fallen = x == -209.F && z == 100.F;
            float const top = fallen ? 170.F : 184.F;
            block({x - 1.38F, 150, z - 1.38F}, {x + 1.38F, 167, z + 1.38F}, Stone);
            block({x - .77F, 167, z - .77F}, {x + .77F, top, z + .77F}, Roof, true, false,
                  BlockShape::CylinderY);
            for (float y : {167.F, top - 1.5F, top - .55F})
                block({x - .93F, y, z - .93F}, {x + .93F, y + .48F, z + .93F}, Canvas, false);
            block({x - 1.6F, top, z - 1.6F}, {x + 1.6F, top + .86F, z + 1.6F}, Wood);
        }
    block({-220.5F, 165.3F, 90.5F}, {-207.5F, 166.12F, 101.5F}, Stone, true, true);
    for (float x : {-219.F, -209.F}) {
        for (float y : {182.F, 183.F}) {
            float const reach = y - 181;
            block({x - reach, y, 91.75F}, {x + reach, y + .64F, 93.25F}, Wood);
            block({x - .72F, y, 92.5F - reach}, {x + .72F, y + .55F, 92.5F + reach}, Wood);
        }
        block({x + .78F, 172, 92}, {x + .88F, 182, 93}, Roof, false);
        for (float y : {172.5F, 181.2F})
            block({x + .88F, y, 92}, {x + .92F, y + .19F, 93}, Canvas, false);
    }
    block({-219.4F, 183.5F, 91.5F}, {-218.6F, 184.5F, 101.6F}, Wood);
    for (float z : {92.5F, 96.F})
        block({-222, 184, z - .42F}, {-206, 185.25F, z + .42F}, Wood);
    block({-222, 185, 89}, {-206, 191, 98}, Roof, true, false, BlockShape::GableX);
    block({-219, 190, 93}, {-209, 191.25F, 94}, Wood);
    block({-214.28F, 180, 95.72F}, {-213.72F, 184, 96.28F}, Wood);
    for (int ring = 0; ring < 8; ++ring) {
        float const r = 1.45F + 0.12F * ring + (ring == 7 ? .6F : 0.F);
        float const y = 181.F - ring * .9F;
        block({-214 - r, y, 96 - r}, {-214 + r, y + .95F, 96 + r},
              ring == 1 || ring == 7 ? Canvas : Window, true, false, BlockShape::CylinderY);
    }
    block({-214.4F, 173, 95.6F}, {-213.6F, 175, 96.4F}, Wood);
    for (float x : {-221.F, -207.F}) {
        block({x - .22F, 185, 93.25F}, {x + .22F, 192, 93.75F}, Wood, false);
        block({x - .33F, 191.6F, 93.18F}, {x + .33F, 192.3F, 93.82F}, Canvas, false);
    }
    for (float z : {90.85F, 101.1F}) {
        for (int i = 0; i < 6; ++i) {
            float const x = -220.2F + i * 2.F;
            block({x, 166.12F, z - .2F}, {x + 1.93F, 166.58F, z + .2F}, Stone);
        }
    }
    finish_building(data, first, {{{-220, 92}, {-208, 101}}, 164});
    data.labels.push_back({"When the bell rings, leave the river.", {-40, 2.4F, 65}, .32F, 0, 10});
    data.labels.push_back(
        {"The flood took the span. The watch kept ringing.", {-132, 72, 90.5F}, .38F, 0, 13});
    data.labels.push_back({"The village survived. No keeper came down.",
                           {-214, 169.5F, 96},
                           .46F,
                           static_cast<std::uint32_t>(data.foundations.size()),
                           17});
}
} // namespace lc1
