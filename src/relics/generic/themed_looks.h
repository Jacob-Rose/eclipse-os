// Copyright 2024 | Jake Rose
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include <eanim/generator_hsv.h>
#include <eanim/lfo.h>
#include <eanim/noise.h>
#include <eanim/processor_float.h>
#include <ecore/hsv.h>
#include <ecore/property.h>

///
/// Looks drawn in two colours, `primary` and `accent`, that someone else
/// picks: Home Assistant on the whiteboard, a property on the desk. Each one
/// is a different shape of motion, so changing the colours keeps the look,
/// and each still reads when both colours are the same.
///
/// They run on any 2d map. A look measures the nodes it draws (their extent,
/// and how far apart neighbouring pixels sit) and sizes itself from that, so
/// the same look fits a 30 pixel whiteboard and the stage. Distances in the
/// knobs are in pixels (the measured spacing) unless they say otherwise.
///

namespace generic
{
    /* @brief The area a look's nodes cover, and the gap between neighbouring
    * pixels. Learned from the nodes as they are drawn; see Pattern_Themed.
    */
    struct Canvas
    {
        float minX{0.0f}, maxX{1.0f}, minY{0.0f}, maxY{1.0f};
        /// distance between pixels that sit next to each other on the strip
        float pixel{1.0f};

        float width() const { return maxX - minX; }
        float height() const { return maxY - minY; }
        /// 0 at the left edge, 1 at the right
        float across(float x) const { return (x - minX) / width(); }
        /// 0 at the foot, 1 at the top
        float up(float y) const { return (y - minY) / height(); }
    };

    /* @brief The base of every look here: the two colours, and the canvas.
    *
    * A subclass gets each node's position from place(), which also teaches
    * the canvas where the nodes are, and calls Pattern_Themed::tick() first
    * from its own tick(). The canvas settles after the first frame.
    *
    *     look->setColors(primary, accent);   // or "primary" / "accent" through reflect()
    */
    class Pattern_Themed : public eanim::GeneratorHSV
    {
    public:
        ecore::HSV primary{300.0f, 0.92f, 0.98f};
        ecore::HSV accent{260.0f, 1.0f, 0.39f};

        void setColors(const ecore::HSV& inPrimary, const ecore::HSV& inAccent);

        virtual void tick(float deltaTime) override;
        virtual void reflect(ecore::PropertyBag& bag) override;

        const Canvas& canvas() const { return shape; }

    protected:
        /// Called after either colour changes, for a look that builds from them.
        virtual void onColorsChanged() {}

        /// Where the node is: its mapped position, or its strip index up the
        /// y axis on a bare strip. Records the node into the canvas.
        ecore::Coord place(const HSVStripNode* node) const;

        /// The primary -> accent gradient at `t`.
        ecore::HSV mix(float t) const { return ecore::HSV::blend(primary, accent, t); }

    private:
        static constexpr int kSpacingSamples = 64;

        Canvas shape;

        // what render() has seen, adopted by tick()
        mutable float seenMinX{0.0f}, seenMaxX{0.0f}, seenMinY{0.0f}, seenMaxY{0.0f};
        mutable bool bSeenAny{false};
        mutable int lastIdx{-2};
        mutable ecore::Coord lastAt;
        mutable std::array<float, kSpacingSamples> spacings{};
        mutable int spacingCount{0};
        bool bSpacingKnown{false};
    };

    /* @brief Now and then swells from 0 to 1 and settles back, on its own
    * clock: a held button, for a light nobody holds.
    *
    *     Surge spool{20.0f, 45.0f, 7.0f, 5.0f, 10.0f, 4.0f};
    *     if (spool.tick(deltaTime)) { ... a new surge has begun ... }
    *     speed = std::lerp(3.0f, 11.0f, spool.value());
    */
    class Surge
    {
    public:
        /// Gaps and holds are picked at random between their min and max, in seconds.
        Surge(float inMinGap, float inMaxGap, float inRise, float inMinHold, float inMaxHold, float inFall);

        /// @return true on the tick a new surge begins
        bool tick(float deltaTime);
        float value() const { return level.getValue(); }

    private:
        float minGap, maxGap, rise, minHold, maxHold, fall;
        bool bUp{false};
        float countdown{0.0f};
        eanim::Lerper level;
    };


    /* @brief Tall streaks of the primary breathing out of near-dark, with a
    * slower field drifting parts of it toward the accent. From the jacket.
    */
    class Pattern_Themed_DigitalVoid : public Pattern_Themed
    {
    public:
        Pattern_Themed_DigitalVoid();

        /// how far toward the accent the drift goes, 0..1
        float accentReach{0.7f};
        /// the darkest a pixel gets, 0..1
        float floorLevel{0.2f};
        /// streak width, pixels
        float streakWidth{4.0f};
        /// how hard the streaks stand out of the dark, 1 is the noise as it comes
        float contrast{1.8f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        eanim::PerlinNoiseGenerator2D lightNoise;
        eanim::PerlinNoiseGenerator2D driftNoise;
    };

    /* @brief Ridged noise: glowing veins of the primary winding slowly through
    * dimmer accent. From the jacket.
    */
    class Pattern_Themed_CyberToxin : public Pattern_Themed
    {
    public:
        Pattern_Themed_CyberToxin();

        /// the valleys' brightness, 0..1
        float floorLevel{0.3f};
        /// distance between veins, pixels
        float veinSpacing{14.0f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        eanim::PerlinNoiseGenerator2D veinNoise;
    };

    /* @brief Dim static in the primary with bolts of the accent cracking
    * through it, and now and then an overload when the bolts take over.
    * Bolts are full brightness however dark the accent is, so they read as
    * lightning. From the jacket.
    */
    class Pattern_Themed_SystemOverload : public Pattern_Themed
    {
    public:
        Pattern_Themed_SystemOverload();

        /// the noise a bolt needs normally, and at the height of an overload
        float calmThreshold{0.75f};
        float overloadThreshold{0.3f};
        /// bolt size, pixels
        float boltSize{7.0f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        eanim::PerlinNoiseGenerator2D staticNoise;
        eanim::PerlinNoiseGenerator2D boltNoise;
        Surge overload{8.0f, 20.0f, 0.5f, 1.0f, 3.0f, 0.5f};
    };

    /* @brief A data bus: thin lanes across the canvas, each carrying dashes
    * of light at its own pace, shading primary -> accent. Every so often a
    * transfer: the lanes flood with one colour and race, right in the
    * primary (upload) or left in the accent (download). From the jacket.
    */
    class Pattern_Themed_Datamine : public Pattern_Themed
    {
    public:
        /// lane height, pixels
        float laneHeight{3.0f};
        /// one dash and its gap, pixels
        float dashLength{12.0f};
        /// pixels a second, idle and mid-transfer
        float idleSpeed{4.0f};
        float transferSpeed{28.0f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        static constexpr int kLanes = 64;   // lanes past this reuse the first ones' pace

        /// each lane's distance travelled, pixels, wrapped to a dash
        std::array<float, kLanes> travelled{};
        Surge transfer{10.0f, 25.0f, 0.15f, 2.0f, 5.0f, 0.4f};
        bool bUploading{true};
    };

    /* @brief The whole canvas breathes as one through a ramp built from the
    * two colours (dark accent, accent, primary, pale primary), the pulse
    * leaning slowly across it. From the jacket.
    */
    class Pattern_Themed_RedRum : public Pattern_Themed
    {
    public:
        Pattern_Themed_RedRum();

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    protected:
        virtual void onColorsChanged() override;

    private:
        eanim::LFO pulse;
        HSVPalette ramp{HSV(), HSV()};
    };

    /* @brief Bands up the canvas spin in turns, like stacked turbine blades:
    * one way in the primary, the other in the accent. Now and then they spool
    * up to warp and back down. From the jacket.
    */
    class Pattern_Themed_WarpTurbines : public Pattern_Themed
    {
    public:
        Pattern_Themed_WarpTurbines();

        float bands{5.0f};
        float cruiseSpeed{3.0f};
        float warpSpeed{11.0f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    protected:
        virtual void onColorsChanged() override;

    private:
        eanim::LFO blades;
        HSVPalette bladesA{HSV(), HSV()};
        HSVPalette bladesB{HSV(), HSV()};
        Surge spool{20.0f, 45.0f, 7.0f, 5.0f, 10.0f, 4.0f};
    };

    /* @brief Drops land at random across the canvas, each a flash that opens
    * into a ring and fades as it spreads. Rings alternate between the two
    * colours, over a faint wash of the accent.
    */
    class Pattern_Themed_Ripples : public Pattern_Themed
    {
    public:
        /// drops a second
        float dropRate{1.1f};
        /// pixels a second the ring spreads
        float spreadSpeed{9.0f};
        /// ring thickness, pixels
        float ringWidth{2.0f};
        /// seconds a ring lives
        float lifetime{2.8f};
        /// the wash under the rings, 0..1
        float ambient{0.08f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        struct Ripple
        {
            ecore::Coord at;
            float age{0.0f};
            bool bAlive{false};
            bool bAccent{false};
        };

        std::array<Ripple, 12> ripples{};
        float dropDebt{0.0f};
        int dropsMade{0};
    };

    /* @brief A few lights wander the dark canvas, each blinking on its own
    * slow rhythm. Most glow in the primary, some in the accent.
    */
    class Pattern_Themed_Fireflies : public Pattern_Themed
    {
    public:
        Pattern_Themed_Fireflies();

        /// how many are out, up to kMaxFlies
        float count{14.0f};
        /// glow radius, pixels
        float glowRadius{2.6f};
        /// how much of each blink cycle a fly is lit, 0..1
        float litShare{0.5f};
        /// how fast they wander, 0..
        float wander{1.0f};

        static constexpr int kMaxFlies = 24;

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        struct Fly
        {
            // the wander is two Lissajous phases a fly, kept wrapped; blink 0..1
            float phaseX1{0.0f}, phaseX2{0.0f}, phaseY1{0.0f}, phaseY2{0.0f};
            float blink{0.0f};
            ecore::Coord at;   ///< 0..1 across the canvas
            float glow{0.0f};  ///< 0..1, this frame
        };

        std::array<Fly, kMaxFlies> flies{};
    };

    /* @brief Conway's Game of Life on a grid laid over the canvas, one cell a
    * pixel by default: the lights are windows onto it, wherever they hang. A
    * newborn cell flashes the accent and settles into the primary; the dying
    * fade out. A world that dies or loops is reseeded.
    */
    class Pattern_Themed_Life : public Pattern_Themed
    {
    public:
        /// cell size, pixels
        float cellSize{1.0f};
        /// seconds a generation
        float stepSeconds{0.6f};
        /// how much of a fresh world is alive, 0..1
        float seedDensity{0.35f};

        virtual void tick(float deltaTime) override;
        virtual void render(HSVStripNode* node, HSV& inOutColor) const override;
        virtual void reflect(ecore::PropertyBag& bag) override;

    private:
        static constexpr int kMaxCells = 4096;
        static constexpr int kHistory = 6;   // generations remembered to spot a loop

        void resize(int inColumns, int inRows);
        void reseed();
        void step();
        int cellAt(const ecore::Coord& at) const;

        int columns{0}, rows{0};
        std::vector<uint8_t> alive, wasAlive;   ///< this generation and the last
        std::vector<uint8_t> age;                ///< generations alive, saturating
        float cell{1.0f};                        ///< cell size in canvas units
        float clock{0.0f};
        std::array<uint32_t, kHistory> history{};
        int generations{0};
        int staleGenerations{0};
    };
}
