// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#include "themed_looks.h"

#include <algorithm>
#include <cmath>

#include <ecore/math.h>
#include <eio/strip_projection.h>

using namespace generic;
using namespace ecore;
using namespace eanim;

namespace
{
    constexpr float kTwoPi = 6.28318531f;

    /// FastNoiseLite's -1..1, as 0..1.
    float unitNoise(float value)
    {
        return std::clamp(value * 0.5f + 0.5f, 0.0f, 1.0f);
    }

    /// `color` with its brightness scaled by `level`.
    HSV dimmed(HSV color, float level)
    {
        color.setBrightnessAlpha(color.getValFloat() * std::clamp(level, 0.0f, 1.0f));
        return color;
    }

    float wrapPhase(float phase)
    {
        return std::fmod(phase, kTwoPi);
    }
}

//
// Pattern_Themed
//

void Pattern_Themed::setColors(const HSV& inPrimary, const HSV& inAccent)
{
    primary = inPrimary;
    accent = inAccent;
    onColorsChanged();
}

Coord Pattern_Themed::place(const HSVStripNode* node) const
{
    Coord at;
    if (node->GetStripNodeType() == StripNodeType::MAPPED2D)
    {
        at = static_cast<const HSVStripNode_Mapped2D*>(node)->coord;
    }
    else
    {
        at = Coord(0.0f, static_cast<float>(node->getStripIdx()));
    }

    if (!bSeenAny)
    {
        seenMinX = seenMaxX = at.x;
        seenMinY = seenMaxY = at.y;
        bSeenAny = true;
    }
    else
    {
        seenMinX = std::min(seenMinX, at.x); seenMaxX = std::max(seenMaxX, at.x);
        seenMinY = std::min(seenMinY, at.y); seenMaxY = std::max(seenMaxY, at.y);
    }

    // neighbours on the strip, for the pixel spacing: the first frame's worth
    const int idx = node->getStripIdx();
    if (!bSpacingKnown && spacingCount < kSpacingSamples && idx == lastIdx + 1)
    {
        const float gap = std::hypot(at.x - lastAt.x, at.y - lastAt.y);
        if (gap > 1e-6f)
        {
            spacings[spacingCount++] = gap;
        }
    }
    lastIdx = idx;
    lastAt = at;

    return at;
}

void Pattern_Themed::tick(float /*deltaTime*/)
{
    if (!bSeenAny)
    {
        return;
    }

    if (!bSpacingKnown && spacingCount > 0)
    {
        // the median, so a jump between runs of the strip does not count
        std::nth_element(spacings.begin(), spacings.begin() + spacingCount / 2, spacings.begin() + spacingCount);
        shape.pixel = spacings[spacingCount / 2];
        bSpacingKnown = true;
    }

    // a canvas with no extent on an axis gets one pixel of it
    const float halfPixel = shape.pixel * 0.5f;
    shape.minX = seenMinX; shape.maxX = seenMaxX;
    shape.minY = seenMinY; shape.maxY = seenMaxY;
    if (shape.width() < 1e-6f) { shape.minX -= halfPixel; shape.maxX += halfPixel; }
    if (shape.height() < 1e-6f) { shape.minY -= halfPixel; shape.maxY += halfPixel; }
}

void Pattern_Themed::reflect(PropertyBag& bag)
{
    bag.add("primary", primary, [this] { onColorsChanged(); });
    bag.add("accent", accent, [this] { onColorsChanged(); });
}

//
// Surge
//

Surge::Surge(float inMinGap, float inMaxGap, float inRise, float inMinHold, float inMaxHold, float inFall)
    : minGap(inMinGap), maxGap(inMaxGap), rise(inRise), minHold(inMinHold), maxHold(inMaxHold), fall(inFall)
{
    level.setEasing(getEasingFunction(easing_functions::EaseInOutCubic));
    level.reset(0.0f);
    countdown = get_random_float_in_range(minGap, maxGap);
}

bool Surge::tick(float deltaTime)
{
    level.tick(deltaTime);
    countdown -= deltaTime;
    if (countdown > 0.0f)
    {
        return false;
    }

    bUp = !bUp;
    if (bUp)
    {
        level.startLerp(1.0f, rise);
        countdown = rise + get_random_float_in_range(minHold, maxHold);
    }
    else
    {
        level.startLerp(0.0f, fall);
        countdown = fall + get_random_float_in_range(minGap, maxGap);
    }
    return bUp;
}

//
// Pattern_Themed_DigitalVoid
//

Pattern_Themed_DigitalVoid::Pattern_Themed_DigitalVoid()
{
    // narrow across, tall up the canvas
    lightNoise.noise.SetNoiseType(FastNoiseLite::NoiseType_Perlin);
    lightNoise.imageScaleY = 0.25f;
    lightNoise.timeScale = 1.7f;

    driftNoise.noise.SetNoiseType(FastNoiseLite::NoiseType_Perlin);
    driftNoise.noise.SetFrequency(0.05f);
    driftNoise.imageScaleY = 0.2f;
    driftNoise.timeScale = 0.5f;
}

void Pattern_Themed_DigitalVoid::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);
    lightNoise.noise.SetFrequency(1.0f / std::max(streakWidth, 0.5f));
    lightNoise.tick(deltaTime);
    driftNoise.tick(deltaTime);
}

void Pattern_Themed_DigitalVoid::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const float px = at.x / canvas().pixel, py = at.y / canvas().pixel;

    const float light = std::clamp((unitNoise(lightNoise.evaluate(px, py)) - 0.5f) * contrast + 0.5f, 0.0f, 1.0f);
    const float drift = unitNoise(driftNoise.evaluate(px, py));
    inOutColor = dimmed(mix(drift * accentReach), floorLevel + light * (1.0f - floorLevel));
}

void Pattern_Themed_DigitalVoid::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("accent_reach", accentReach, 0.0f, 1.0f);
    bag.add("floor", floorLevel, 0.0f, 1.0f);
    bag.add("streak_width", streakWidth, 0.5f, 20.0f);
    bag.add("contrast", contrast, 0.5f, 4.0f);
    bag.add("speed", lightNoise.timeScale, 0.0f, 6.0f);
}

//
// Pattern_Themed_CyberToxin
//

Pattern_Themed_CyberToxin::Pattern_Themed_CyberToxin()
{
    veinNoise.noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2S);
    veinNoise.noise.SetFractalType(FastNoiseLite::FractalType_Ridged);
    veinNoise.imageScaleY = 0.5f;
    veinNoise.timeScale = 0.4f;
}

void Pattern_Themed_CyberToxin::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);
    veinNoise.noise.SetFrequency(1.0f / std::max(veinSpacing, 1.0f));
    veinNoise.tick(deltaTime);
}

void Pattern_Themed_CyberToxin::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const float vein = unitNoise(veinNoise.evaluate(at.x / canvas().pixel, at.y / canvas().pixel));

    // ridges are the primary
    inOutColor = dimmed(mix(1.0f - vein), floorLevel + vein * (1.0f - floorLevel));
}

void Pattern_Themed_CyberToxin::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("floor", floorLevel, 0.0f, 1.0f);
    bag.add("vein_spacing", veinSpacing, 2.0f, 60.0f);
    bag.add("speed", veinNoise.timeScale, 0.0f, 3.0f);
}

//
// Pattern_Themed_SystemOverload
//

Pattern_Themed_SystemOverload::Pattern_Themed_SystemOverload()
{
    // fine enough that neighbours are strangers: static
    staticNoise.noise.SetNoiseType(FastNoiseLite::NoiseType_Perlin);
    staticNoise.noise.SetFrequency(1.0f);
    staticNoise.imageScaleX = 7.3f;
    staticNoise.imageScaleY = 7.3f;
    staticNoise.timeScale = 8.0f;

    boltNoise.timeScale = 3.0f;
}

void Pattern_Themed_SystemOverload::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);
    overload.tick(deltaTime);
    boltNoise.noise.SetFrequency(1.0f / std::max(boltSize, 1.0f));
    staticNoise.tick(deltaTime);
    boltNoise.tick(deltaTime);
}

void Pattern_Themed_SystemOverload::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const float px = at.x / canvas().pixel, py = at.y / canvas().pixel;

    const float bolt = boltNoise.evaluate(px, py);
    if (bolt > std::lerp(calmThreshold, overloadThreshold, overload.value()))
    {
        inOutColor = HSV(accent.getHueFloat(), accent.getSatFloat(), bolt);
        return;
    }

    const float crackle = unitNoise(staticNoise.evaluate(px, py));
    inOutColor = dimmed(primary, 0.2f + crackle * 0.3f);
}

void Pattern_Themed_SystemOverload::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("calm_threshold", calmThreshold, 0.0f, 1.0f);
    bag.add("overload_threshold", overloadThreshold, 0.0f, 1.0f);
    bag.add("bolt_size", boltSize, 1.0f, 30.0f);
}

//
// Pattern_Themed_Datamine
//

void Pattern_Themed_Datamine::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);

    if (transfer.tick(deltaTime))
    {
        bUploading = get_random_float_in_range(0.0f, 1.0f) < 0.5f;
    }

    const float rush = transfer.value();
    const float rushSpeed = bUploading ? transferSpeed : -transferSpeed;
    const float period = std::max(dashLength, 1.0f);
    for (int lane = 0; lane < kLanes; ++lane)
    {
        // idle, each lane its own pace and way
        const float pace = 0.6f + 0.8f * hash01(static_cast<uint32_t>(lane) * 2654435761u);
        const float way = hash01(static_cast<uint32_t>(lane) + 977u) < 0.5f ? -1.0f : 1.0f;
        const float speed = std::lerp(idleSpeed * pace * way, rushSpeed, rush);
        travelled[lane] = std::fmod(travelled[lane] + speed * deltaTime + period, period);
    }
}

void Pattern_Themed_Datamine::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const Canvas& shape = canvas();

    const int lane = std::max(0, static_cast<int>((at.y - shape.minY) / (std::max(laneHeight, 0.25f) * shape.pixel)));
    const float along = (at.x - shape.minX) / shape.pixel - travelled[lane % kLanes];
    const float dash = 0.5f + 0.5f * std::sin(along / std::max(dashLength, 1.0f) * kTwoPi);

    const HSV idle = mix(hash01(static_cast<uint32_t>(lane) * 7919u + 13u));
    const HSV color = HSV::blend(idle, bUploading ? primary : accent, transfer.value());
    inOutColor = dimmed(color, 0.08f + 0.92f * dash * dash);
}

void Pattern_Themed_Datamine::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("lane_height", laneHeight, 0.5f, 10.0f);
    bag.add("dash_length", dashLength, 1.0f, 30.0f);
    bag.add("idle_speed", idleSpeed, 0.0f, 20.0f);
    bag.add("transfer_speed", transferSpeed, 0.0f, 80.0f);
}

//
// Pattern_Themed_RedRum
//

Pattern_Themed_RedRum::Pattern_Themed_RedRum()
{
    pulse.width = 4.0f;   // canvases a cycle: one pulse, leaning
    pulse.amplitude = 0.85f;
    pulse.yOffset = 0.15f;
    onColorsChanged();
}

void Pattern_Themed_RedRum::onColorsChanged()
{
    HSV pale = primary;
    pale.setSaturationAlpha(primary.getSatFloat() * 0.45f);
    pale.setBrightnessAlpha(std::min(1.0f, primary.getValFloat() * 1.15f));
    ramp = HSVPalette{dimmed(accent, 0.45f), accent, primary, pale};
}

void Pattern_Themed_RedRum::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);
    pulse.tick(deltaTime);
}

void Pattern_Themed_RedRum::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    inOutColor = ramp.getColor(pulse.evaluate(canvas().across(at.x)));
}

void Pattern_Themed_RedRum::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("speed", pulse.speed, 0.0f, 6.0f);
    bag.add("lean", pulse.width, 1.0f, 20.0f);
}

//
// Pattern_Themed_WarpTurbines
//

Pattern_Themed_WarpTurbines::Pattern_Themed_WarpTurbines()
{
    blades.width = 0.3f;   // canvases a blade
    blades.bUseEasingFunction = true;
    blades.easingFunction = easing_functions::EaseInOutCirc;
    blades.bShouldReflect = true;
    onColorsChanged();
}

void Pattern_Themed_WarpTurbines::onColorsChanged()
{
    // each colour, out to a dim near-white
    bladesA = HSVPalette{primary, HSV(primary.getHueFloat(), 0.05f, primary.getValFloat() * 0.55f)};
    bladesB = HSVPalette{accent, HSV(accent.getHueFloat(), 0.05f, accent.getValFloat() * 0.55f)};
}

void Pattern_Themed_WarpTurbines::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);
    spool.tick(deltaTime);
    blades.speed = std::lerp(cruiseSpeed, warpSpeed, spool.value());
    blades.tick(deltaTime);
}

void Pattern_Themed_WarpTurbines::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const int bandCount = std::max(1, static_cast<int>(bands));
    const int band = std::clamp(static_cast<int>(canvas().up(at.y) * bandCount), 0, bandCount - 1);
    const bool bTurbineA = band % 2 == 0;

    const float across = canvas().across(at.x);
    const float blade = blades.evaluate(bTurbineA ? -across : across);
    inOutColor = (bTurbineA ? bladesA : bladesB).getColor(1.0f - blade);
}

void Pattern_Themed_WarpTurbines::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("bands", bands, 1.0f, 12.0f);
    bag.add("cruise_speed", cruiseSpeed, 0.0f, 20.0f);
    bag.add("warp_speed", warpSpeed, 0.0f, 30.0f);
    bag.add("blade_width", blades.width, 0.05f, 2.0f);
}

//
// Pattern_Themed_Ripples
//

void Pattern_Themed_Ripples::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);

    for (Ripple& ripple : ripples)
    {
        if (!ripple.bAlive) continue;
        ripple.age += deltaTime;
        ripple.bAlive = ripple.age < lifetime;
    }

    dropDebt += dropRate * deltaTime;
    while (dropDebt >= 1.0f)
    {
        dropDebt -= 1.0f;
        // the oldest gives way when they are all out
        Ripple* slot = &ripples[0];
        for (Ripple& ripple : ripples)
        {
            if (!ripple.bAlive) { slot = &ripple; break; }
            if (ripple.age > slot->age) slot = &ripple;
        }

        const Canvas& shape = canvas();
        slot->at = Coord(get_random_float_in_range(shape.minX, shape.maxX), get_random_float_in_range(shape.minY, shape.maxY));
        slot->age = 0.0f;
        slot->bAlive = true;
        slot->bAccent = (dropsMade++ % 2) == 1;
    }
}

void Pattern_Themed_Ripples::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const float pixel = canvas().pixel;
    const float halfWidth = std::max(ringWidth, 0.2f) * 0.5f;

    float best = 0.0f;
    bool bBestAccent = true;
    for (const Ripple& ripple : ripples)
    {
        if (!ripple.bAlive) continue;

        const float distance = std::hypot(at.x - ripple.at.x, at.y - ripple.at.y) / pixel;
        const float radius = ripple.age * spreadSpeed;
        const float off = std::fabs(distance - radius) / halfWidth;
        if (off >= 1.0f) continue;

        const float life = 1.0f - ripple.age / lifetime;
        const float edge = 1.0f - off * off;
        const float level = edge * life * life;
        if (level > best) { best = level; bBestAccent = ripple.bAccent; }
    }

    const float wash = ambient * (1.0f - best);
    const HSV ring = bBestAccent ? HSV(accent.getHueFloat(), accent.getSatFloat(), 1.0f) : primary;
    inOutColor = best > wash ? dimmed(ring, best) : dimmed(accent, wash);
}

void Pattern_Themed_Ripples::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("drop_rate", dropRate, 0.0f, 6.0f);
    bag.add("spread_speed", spreadSpeed, 1.0f, 40.0f);
    bag.add("ring_width", ringWidth, 0.3f, 8.0f);
    bag.add("lifetime", lifetime, 0.3f, 8.0f);
    bag.add("ambient", ambient, 0.0f, 0.5f);
}

//
// Pattern_Themed_Fireflies
//

Pattern_Themed_Fireflies::Pattern_Themed_Fireflies()
{
    for (int idx = 0; idx < kMaxFlies; ++idx)
    {
        Fly& fly = flies[idx];
        fly.phaseX1 = get_random_float_in_range(0.0f, kTwoPi);
        fly.phaseX2 = get_random_float_in_range(0.0f, kTwoPi);
        fly.phaseY1 = get_random_float_in_range(0.0f, kTwoPi);
        fly.phaseY2 = get_random_float_in_range(0.0f, kTwoPi);
        fly.blink = get_random_float_in_range(0.0f, 1.0f);
    }
}

void Pattern_Themed_Fireflies::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);

    const int out = std::clamp(static_cast<int>(count), 0, kMaxFlies);
    for (int idx = 0; idx < kMaxFlies; ++idx)
    {
        Fly& fly = flies[idx];
        const uint32_t seed = static_cast<uint32_t>(idx) * 2654435761u;

        // each fly its own pair of slow frequencies, so no two trace the same loop
        const float drift = wander * deltaTime;
        fly.phaseX1 = wrapPhase(fly.phaseX1 + drift * (0.05f + 0.07f * hash01(seed + 1u)));
        fly.phaseX2 = wrapPhase(fly.phaseX2 + drift * (0.13f + 0.11f * hash01(seed + 2u)));
        fly.phaseY1 = wrapPhase(fly.phaseY1 + drift * (0.04f + 0.06f * hash01(seed + 3u)));
        fly.phaseY2 = wrapPhase(fly.phaseY2 + drift * (0.11f + 0.13f * hash01(seed + 4u)));
        fly.at = Coord(0.5f + 0.38f * std::sin(fly.phaseX1) + 0.12f * std::sin(fly.phaseX2),
                       0.5f + 0.38f * std::sin(fly.phaseY1) + 0.12f * std::sin(fly.phaseY2));

        // a 3 to 7 second rhythm: a smooth swell for the lit share, dark the rest
        const float period = 3.0f + 4.0f * hash01(seed + 5u);
        fly.blink = std::fmod(fly.blink + deltaTime / period, 1.0f);
        const float share = std::clamp(litShare, 0.05f, 1.0f);
        fly.glow = (idx < out && fly.blink < share) ? std::sin(fly.blink / share * 3.14159265f) : 0.0f;
    }
}

void Pattern_Themed_Fireflies::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    const Canvas& shape = canvas();
    const float radius = std::max(glowRadius, 0.3f);

    float best = 0.0f;
    int bestIdx = 0;
    for (int idx = 0; idx < kMaxFlies; ++idx)
    {
        const Fly& fly = flies[idx];
        if (fly.glow <= 0.0f) continue;

        const float dx = (at.x - (shape.minX + fly.at.x * shape.width())) / shape.pixel;
        const float dy = (at.y - (shape.minY + fly.at.y * shape.height())) / shape.pixel;
        const float reach = 1.0f - std::hypot(dx, dy) / radius;
        if (reach <= 0.0f) continue;

        const float level = reach * reach * fly.glow;
        if (level > best) { best = level; bestIdx = idx; }
    }

    // a third of them glow in the accent, at full brightness so they show
    const bool bAccent = hash01(static_cast<uint32_t>(bestIdx) * 2654435761u + 6u) < 0.33f;
    const HSV color = bAccent ? HSV(accent.getHueFloat(), accent.getSatFloat(), 1.0f) : primary;
    inOutColor = dimmed(color, best);
}

void Pattern_Themed_Fireflies::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("count", count, 0.0f, static_cast<float>(kMaxFlies));
    bag.add("glow_radius", glowRadius, 0.3f, 6.0f);
    bag.add("lit_share", litShare, 0.05f, 1.0f);
    bag.add("wander", wander, 0.0f, 5.0f);
}

//
// Pattern_Themed_Life
//

void Pattern_Themed_Life::resize(int inColumns, int inRows)
{
    columns = inColumns;
    rows = inRows;
    alive.assign(columns * rows, 0);
    wasAlive.assign(columns * rows, 0);
    age.assign(columns * rows, 0);
    reseed();
}

void Pattern_Themed_Life::reseed()
{
    for (size_t idx = 0; idx < alive.size(); ++idx)
    {
        alive[idx] = get_random_float_in_range(0.0f, 1.0f) < seedDensity ? 1 : 0;
        age[idx] = alive[idx];
    }
    history.fill(0);
    generations = 0;
}

void Pattern_Themed_Life::step()
{
    wasAlive = alive;

    int population = 0;
    for (int row = 0; row < rows; ++row)
    {
        for (int column = 0; column < columns; ++column)
        {
            // the world wraps at its edges
            int neighbours = 0;
            for (int dy = -1; dy <= 1; ++dy)
            {
                for (int dx = -1; dx <= 1; ++dx)
                {
                    if (dx == 0 && dy == 0) continue;
                    const int x = (column + dx + columns) % columns;
                    const int y = (row + dy + rows) % rows;
                    neighbours += wasAlive[y * columns + x];
                }
            }

            const int idx = row * columns + column;
            const bool bLives = neighbours == 3 || (wasAlive[idx] && neighbours == 2);
            alive[idx] = bLives ? 1 : 0;
            age[idx] = bLives ? static_cast<uint8_t>(std::min(age[idx] + 1, 255)) : 0;
            population += alive[idx];
        }
    }

    // a dead world or a loop (a still life, a blinker) gets a fresh start
    // once it has been on show a while
    uint32_t hash = 2166136261u;
    for (uint8_t cell : alive)
    {
        hash = (hash ^ cell) * 16777619u;
    }
    const bool bLoops = std::find(history.begin(), history.end(), hash) != history.end();
    history[generations % kHistory] = hash;
    ++generations;

    if (population == 0 || bLoops)
    {
        if (++staleGenerations >= 8) { staleGenerations = 0; reseed(); }
    }
    else
    {
        staleGenerations = 0;
    }
}

int Pattern_Themed_Life::cellAt(const Coord& at) const
{
    const Canvas& shape = canvas();
    const int column = std::clamp(static_cast<int>((at.x - shape.minX) / cell), 0, columns - 1);
    const int row = std::clamp(static_cast<int>((at.y - shape.minY) / cell), 0, rows - 1);
    return row * columns + column;
}

void Pattern_Themed_Life::tick(float deltaTime)
{
    Pattern_Themed::tick(deltaTime);

    // a cell per cellSize pixels, coarser if the canvas would need too many
    const Canvas& shape = canvas();
    cell = std::max(cellSize, 0.25f) * shape.pixel;
    int wantColumns = static_cast<int>(shape.width() / cell) + 1;
    int wantRows = static_cast<int>(shape.height() / cell) + 1;
    while (wantColumns * wantRows > kMaxCells)
    {
        cell *= 1.25f;
        wantColumns = static_cast<int>(shape.width() / cell) + 1;
        wantRows = static_cast<int>(shape.height() / cell) + 1;
    }
    if (wantColumns != columns || wantRows != rows)
    {
        resize(wantColumns, wantRows);
    }

    clock += deltaTime;
    const float period = std::max(stepSeconds, 0.05f);
    if (clock >= period)
    {
        clock = std::fmod(clock, period);
        step();
    }
}

void Pattern_Themed_Life::render(HSVStripNode* node, HSV& inOutColor) const
{
    const Coord at = place(node);
    if (alive.empty())
    {
        inOutColor = HSV(0.0f, 0.0f, 0.0f);
        return;
    }

    const int idx = cellAt(at);

    // births and deaths fade over the first half of the generation
    const float fade = std::clamp(clock / (std::max(stepSeconds, 0.05f) * 0.5f), 0.0f, 1.0f);
    float level = 0.0f;
    if (alive[idx]) level = wasAlive[idx] ? 1.0f : fade;
    else if (wasAlive[idx]) level = 1.0f - fade;

    // newborns are the accent, settling into the primary over three generations
    const float settled = alive[idx] ? std::min(1.0f, (age[idx] - 1 + fade) / 3.0f) : 1.0f;
    inOutColor = dimmed(mix(1.0f - settled), level);
}

void Pattern_Themed_Life::reflect(PropertyBag& bag)
{
    Pattern_Themed::reflect(bag);
    bag.add("cell_size", cellSize, 0.25f, 8.0f);
    bag.add("step_seconds", stepSeconds, 0.05f, 4.0f);
    bag.add("seed_density", seedDensity, 0.05f, 0.9f);
}
