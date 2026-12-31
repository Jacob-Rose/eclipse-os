// Copyright 2024 | Jake Rose 
//
// This file is part of project eclipse-os
// See readme.md for full license details.

#pragma once

#include <functional>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

#include <ecore/core.h>
#include <ecore/spsc_queue.h>
#include <ecore/timer.h>
#include <eanim/processor_float.h>
#include <esm/state.h>
#include <esm/state_generic.h>
#include <eio/relic.h>
#include "../wiring.h"
#include <emqtt/mqtt_client.h>
#include <emqtt/mqtt_handler.h>
#include <emqtt/diagnostics.h>
#include <emqtt/ha_discovery.h>

using namespace ecore;
using namespace eio;
using namespace esm;
using namespace emqtt;

namespace generic { class Pattern_Themed; }

namespace todoist_whiteboard
{
    enum class WhiteboardPattern
    {
        Noise,
        Monocolor,
        RainbowChristmas,
        RainbowGradient,
        Fire,
        MatrixRainbow,
        MatrixColor,
        DigitalVoid,
        CyberToxin,
        SystemOverload,
        Datamine,
        RedRum,
        WarpTurbines,
        Ripples,
        Fireflies,
        Life,
        MAX
    };

    class WhiteboardIO : public RelicIO
    {
    public:
        WhiteboardIO();
        virtual void init() override;
    };

    /* @brief Something MQTT asked for, on its way to the render core.
    * `value` is a WhiteboardPattern, a 0-255 brightness, 0/1 for a power, or
    * a colour as 0xRRGGBB.
    */
    struct WhiteboardCommand
    {
        enum class Kind : uint8_t { Pattern, Brightness, Power, Color, AccentColor, AccentPower };

        Kind kind{Kind::Pattern};
        int value{0};
    };

    /* @brief The whiteboard, split across the two cores.
    *
    * runTick() and everything it calls is the render core's; tickNetwork() and
    * every MQTT handler are the network core's. MQTT reaches the look through
    * a queue of WhiteboardCommands, and the look reaches MQTT through atomics
    * that tickNetwork() publishes when they change, so the render core never
    * touches the network.
    *
    *     relic->runTick();       // loop1()
    *     relic->tickNetwork();   // loop(), after mqttClient->tick()
    */
    class WhiteboardCore : public RelicCore
    {
    public:
        WhiteboardCore(MqttClient& mqtt);

        void setHomeAssistantConfig(const HomeAssistantConfig& config);

        /// Where the diagnostics HA shows come from, asked on every connect and
        /// every few minutes. Without one there are no diagnostic sensors.
        void setDiagnosticsSource(std::function<DeviceDiagnostics()> source) { diagnosticsSource = std::move(source); }

        virtual void tick(float deltaTime) override;
        virtual void tickWhileLinked(float deltaTime) override;
        virtual bool handleCommand(string msg) override;

        /// Discovery and state publishing. Network core only.
        void tickNetwork();

        void setPattern(WhiteboardPattern pattern);
        WhiteboardPattern getCurrentPattern() const { return currentPattern; }

    private:
        void setupMQTT();
        void subscribeTopics();
        void publishDiscovery();
        const char* patternName() const;
        void onPatternCommand(const std::string& payload);
        void onBrightnessCommand(const std::string& payload);
        void onPowerCommand(const std::string& payload);
        void onModeCommand(const std::string& payload);
        void onColorCommand(const std::string& payload);
        void onAccentColorCommand(const std::string& payload);
        void onAccentPowerCommand(const std::string& payload);
        void applyCommands();
        void startColorFade();
        void tickColorFade(float deltaTime);
        void applyShownColors();
        void markAccentChanged();
        void publishAccentState();
        void tickDiagnostics();
        void startBrightnessFade();
        void tickBrightness(float deltaTime);
        void queueCommand(WhiteboardCommand::Kind kind, int value);
        void markStateChanged();
        void markModeChanged();
        void publishState();
        void publishModeState();

        std::unique_ptr<StateMachine_GenericHSV> stateMachine{ nullptr };
        std::unique_ptr<StateManager> stateManager{ nullptr };

        /// one state a pattern, by WhiteboardPattern
        std::array<shared_ptr<State_GenericHSV>, static_cast<size_t>(WhiteboardPattern::MAX)> patternStates;
        /// the looks drawn in the main and accent colours, told whenever those change
        std::vector<shared_ptr<generic::Pattern_Themed>> themedLooks;

        MqttClient& mqttClient;
        MqttHandler mqttHandler;
        std::unique_ptr<HomeAssistantDiscovery> haDiscovery;
        HomeAssistantConfig haConfig;
        std::string availabilityTopic;
        std::function<DeviceDiagnostics()> diagnosticsSource;
        size_t nextDiagnosticSensor{0};
        uint32_t diagnosticsSentAt{0};
        std::string publishedLog;

        ecore::SpscQueue<WhiteboardCommand, 16> commands;

        // written by the render core, read by the network core
        std::atomic<WhiteboardPattern> currentPattern;
        std::atomic<bool> bPowerOn;
        std::atomic<uint8_t> brightnessLevel{255};  // Home Assistant's 0-255; kept through an off
        std::atomic<uint32_t> colorRgb;             // 0xRRGGBB
        std::atomic<uint32_t> accentRgb;            // 0xRRGGBB
        std::atomic<bool> bAccentOn{true};          // off: the looks use the main colour alone
        std::atomic<uint32_t> stateRevision{0};
        std::atomic<uint32_t> modeRevision{0};
        std::atomic<uint32_t> accentRevision{0};

        // the render core's own
        eanim::Lerper stripFade;
        uint8_t appliedStripBrightness{0};
        eanim::Lerper colorFade;            ///< 0 at fadeFrom*, 1 at fadeTo*
        HSV fadeFromMain, fadeToMain;
        HSV fadeFromAccent, fadeToAccent;

        // the network core's own
        uint32_t publishedStateRevision{0};
        uint32_t publishedModeRevision{0};
        uint32_t publishedAccentRevision{0};
        bool bDiscoveryPublished;
        bool bHasHAConfig;
        uint32_t announcedSession{0};   ///< the MqttClient session HA was last told about
    };
}
