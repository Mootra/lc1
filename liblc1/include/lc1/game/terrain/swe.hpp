#pragma once
#include <algorithm>
#include <cmath>

namespace lc1::swe {
struct Cell {
    double h{}, u{}, v{}, c{};
};

struct Flux {
    double mass{}, x{}, z{};
};

// Hydrostatic reconstruction on each face, with a local Lax-Friedrichs
// flux. Subtract the cell's own hydrostatic pressure from both opposite
// faces so a lake at rest stays at rest even across a partially dry step.
inline Flux face(Cell a, Cell b, double bed_drop, double g, double nx, double nz)
{
    if (a.h == 0 && b.h == 0)
        return {};
    double const l = std::clamp(a.h + bed_drop, 0., a.h);
    double const r = std::clamp(b.h - bed_drop, 0., b.h);
    double const va = a.u * nx + a.v * nz;
    double const vb = b.u * nx + b.v * nz;
    double const speed = std::max(std::abs(va) + a.c, std::abs(vb) + b.c);
    double const left = .5 * l * (va + speed);
    double const right = .5 * r * (vb - speed);
    double const pressure = .25 * g * (r - l) * (r + l);
    return {left + right, left * a.u + right * b.u + nx * pressure,
            left * a.v + right * b.v + nz * pressure};
}

} // namespace lc1::swe
