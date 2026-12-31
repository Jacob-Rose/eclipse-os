// Copyright 2024 | Jake Rose
//
// This file is part of project necklace_code_c
// See readme.md for full license details.

#include <atomic>
#include <string>

// ---------------------------------------------------------------------------
// Which relic is this board?
//
// One line, because a Pico is flashed for exactly one sculpture and everything
// below follows from it: the obelisk wants no network at all, the whiteboard
// cannot work without one.
//
// The build scripts set these from the command line (`./upload.sh whiteboard
// deploy` - see tools/firmware-env.sh), so the values here are only what you
// get with no arguments. Guarded rather than plain so a -D on the command line
// wins instead of colliding.
// ---------------------------------------------------------------------------
#define RELIC_OBELISK   1
#define RELIC_WHITEBOARD 2
#define RELIC_JACKET    3

#ifndef RELIC
  #define RELIC RELIC_OBELISK
#endif

#ifndef DEPLOYMENT
  #define DEPLOYMENT 0 // 0 = dev, 1 = production. Disables usb debugging usually due to low delay between ticks
#endif
#ifndef DEBUG_LOGGING_ENABLED
  #define DEBUG_LOGGING_ENABLED (1 && !DEPLOYMENT) // overwrites the one in logging.h - for this file only; the scripts pass it to the whole build
#endif
// Not on the jacket: it is a Feather, where GP25 is not the LED and GP13 (the
// LED) is the remote's white button.
#define USE_LED_FOR_TICK (1 && !DEPLOYMENT && RELIC != RELIC_JACKET)

// The desk's cable. Deliberately *not* gated on DEPLOYMENT: the build that
// goes on a sculpture for a show is precisely the build a show needs to reach,
// and the old USE_SERIAL_INPUT being dev-only meant the deployed firmware was
// the one with no way in.
//
// It replaces the old raw Serial.readString() path rather than sitting beside
// it - two readers on one port eat each other's bytes. Typing into a serial
// monitor still works: RelicLink gathers printable bytes seen between frames
// into a line and hands it to handleCommand, same as before.
#define USE_RELIC_LINK 1

// Only the whiteboard talks to Home Assistant. The obelisk has no network and
// needs no secrets.h to build.
// Copy the persistent log (warnings and errors, kept in RAM through a reboot)
// into the last 4KB of flash when the network has locked up: after a watchdog
// reset, and before the reboot that follows 30 minutes without MQTT. At most
// once per 12 hours, so the flash does not wear. Off unless you are chasing a
// lockup on a board that loses power before you can read it; read it back
// with the "log flash" serial command.
#ifndef USE_FLASH_LOG
  #define USE_FLASH_LOG 0
#endif

#if RELIC == RELIC_WHITEBOARD
  #define USE_MQTT 1
  #define USE_SERIAL_MQTT 0 // 0 = WiFi MQTT, 1 = Serial MQTT (via serial2mqtt gateway)
#else
  #define USE_MQTT 0
  #define USE_SERIAL_MQTT 0
#endif

// The relic renders on core 1 and the network stays on core 0 with the WiFi
// driver. A relic needs a tickNetwork() and no network calls from runTick().
#define USE_RENDER_CORE (RELIC == RELIC_WHITEBOARD)

#if USE_RELIC_LINK && USE_SERIAL_MQTT
  #error "The link and the serial MQTT bridge cannot share one port. Pick one."
#endif

// the library's front door: this one include is what makes the Arduino build
// pick up lib/ and put its modules on the include path
#include <eclipse-os.h>

#if USE_RELIC_LINK
  #include <elink/serial_transport.h>
#endif

#if RELIC == RELIC_OBELISK
  #include "src/relics/obelisk/obelisk.h"
#elif RELIC == RELIC_JACKET
  #include "src/relics/jacket/jacket.h"
#else
  #include "src/relics/todoist_whiteboard/todoist_whiteboard.h"
#endif

#if USE_MQTT
  #include <emqtt/mqtt_client.h>
  #include "secrets.h"

  #if USE_SERIAL_MQTT
    #include <emqtt/mqtt_transport_serial.h>
  #else
    #include <ewifi/wifi_manager.h>
    #include <emqtt/mqtt_transport_wifi.h>
  #endif
#endif

using namespace ecore;
using namespace ecore::log;

#if USE_MQTT
  using namespace emqtt;
  #if !USE_SERIAL_MQTT
    using namespace ewifi;
  #endif
#endif

#define LED_PIN 25  // Onboard LED for RP2040

#if USE_MQTT && !USE_SERIAL_MQTT
  static unique_ptr<WiFiManager> wifiManager;
#endif

#if USE_MQTT
  static unique_ptr<MqttClient> mqttClient;
#endif

#if RELIC == RELIC_OBELISK
  static unique_ptr<obelisk::ObeliskCore> relic;
  static const char* RELIC_NAME = "obelisk";
  static constexpr eio::StripWiring RELIC_WIRING = wiring::kObelisk;
#elif RELIC == RELIC_JACKET
  static unique_ptr<jacket::JacketCore> relic;
  static const char* RELIC_NAME = "jacket";
  static constexpr eio::StripWiring RELIC_WIRING = wiring::kJacket;
#else
  static unique_ptr<todoist_whiteboard::WhiteboardCore> relic;
  static const char* RELIC_NAME = "todoist_whiteboard";
  static constexpr eio::StripWiring RELIC_WIRING = wiring::kWhiteboard;
#endif

#if USE_RELIC_LINK
static elink::SerialLinkTransport linkTransport;
#endif

#if USE_RENDER_CORE
// Core 1 starts before setup() runs, so it waits on this for a finished relic.
static std::atomic<bool> relicReady{false};

// The looks need more stack than the core's default for core 1.
bool core1_separate_stack = true;
#endif

#if USE_LED_FOR_TICK
static bool bLEDOn{false};
#endif

#if USE_MQTT && !USE_SERIAL_MQTT
// The network core's watchdog. Core 0 feeds it every loop(); a WiFi join stuck
// inside the core, or anything else that stops loop(), reboots the board
// rather than leaving lights HA can no longer reach. The longest the RP2040
// counts is ~8.3s.
static constexpr uint32_t kWatchdogMs = 8000;

// A link that says it is up while the broker stays out of reach gets a fresh
// join after this long, and the board a reboot after the longer one.
static constexpr uint32_t kRejoinAfterMs = 3UL * 60UL * 1000UL;
static constexpr uint32_t kRebootAfterMs = 30UL * 60UL * 1000UL;

// A line in the persistent log this often, so a dump shows a timeline.
static constexpr uint32_t kHeartbeatMs = 60UL * 60UL * 1000UL;

#if USE_FLASH_LOG
static constexpr uint32_t kFlashLogIntervalMs = 12UL * 60UL * 60UL * 1000UL;
#endif

static uint32_t mqttDownSince{0};
static bool bRejoinedForMqtt{false};
static uint32_t lastHeartbeat{0};
static const char* bootReason{"unknown"};

static const char* resetReasonName()
{
  switch (rp2040.getResetReason())
  {
    case RP2040::PWRON_RESET:    return "power on";
    case RP2040::RUN_PIN_RESET:  return "run pin";
    case RP2040::SOFT_RESET:     return "software";
    case RP2040::WDT_RESET:      return "WATCHDOG";
    case RP2040::DEBUG_RESET:    return "debugger";
    case RP2040::GLITCH_RESET:   return "power glitch";
    case RP2040::BROWNOUT_RESET: return "brownout";
    default:                     return "unknown";
  }
}

// Keeps the network honest: watches for MQTT staying down, escalates, and
// leaves a heartbeat in the persistent log.
static void superviseNetwork()
{
  const uint32_t now = millis();
  const bool wifiUp = wifiManager && wifiManager->isConnected();
  // Verified, not just connected: a session that carries nothing is down.
  const bool mqttUp = wifiUp && mqttClient && mqttClient->isVerified();

  if (mqttUp)
  {
    mqttDownSince = 0;
    bRejoinedForMqtt = false;
  }
  else if (mqttDownSince == 0)
  {
    mqttDownSince = now ? now : 1;
  }

  if (!mqttUp)
  {
    const uint32_t down = now - mqttDownSince;
    if (wifiUp && !bRejoinedForMqtt && down >= kRejoinAfterMs)
    {
      dbgLog("MQTT unreachable for 3 min on a live WiFi link, rejoining", Verbosity::Warning);
      bRejoinedForMqtt = true;
      wifiManager->rejoin();
    }
    else if (down >= kRebootAfterMs)
    {
      dbgLog("No MQTT for 30 min, rebooting", Verbosity::Error);
#if USE_FLASH_LOG
      log::savePersistentLogToFlash("no MQTT for 30 min", kFlashLogIntervalMs);
#endif
      delay(50);
      rp2040.reboot();
    }
  }

  if (now - lastHeartbeat >= kHeartbeatMs)
  {
    lastHeartbeat = now;
    char msg[112];
    snprintf(msg, sizeof(msg), "up %lum, wifi %s rssi %ld joins %lu, mqtt %s connects %lu, heap %d",
             static_cast<unsigned long>(now / 60000),
             wifiUp ? "up" : "DOWN", static_cast<long>(wifiUp ? wifiManager->getRSSI() : 0),
             static_cast<unsigned long>(wifiManager ? wifiManager->getJoinCount() : 0),
             mqttUp ? "up" : "DOWN", static_cast<unsigned long>(mqttClient ? mqttClient->getSessionCount() : 0),
             rp2040.getFreeHeap());
    logNote(msg);
  }
}
#endif

#if USE_MQTT
// Helper function to create MQTT configuration from secrets.h
MqttConfig createMqttConfig() {
  MqttConfig config(MQTT_SERVER, MQTT_CLIENT_ID);
  config.port = MQTT_PORT;
  config.username = MQTT_USERNAME;
  config.password = MQTT_PASSWORD;
  config.keepAlive = MQTT_KEEP_ALIVE;
  config.cleanSession = MQTT_CLEAN_SESSION;
  return config;
}

// Helper function to configure MQTT client settings
void configureMqttClient(MqttClient& client) {
  client.setAutoReconnect(MQTT_AUTO_RECONNECT);
  client.setReconnectInterval(MQTT_RECONNECT_INTERVAL);
}

// Helper function to create Home Assistant configuration from secrets.h
HomeAssistantConfig createHomeAssistantConfig() {
  HomeAssistantConfig config;
  config.enabled = true;
  config.discoveryPrefix = HA_DISCOVERY_PREFIX;
  config.deviceName = HA_DEVICE_NAME;
  config.deviceId = HA_DEVICE_ID;
  config.manufacturer = HA_MANUFACTURER;
  config.model = HA_MODEL;
  config.swVersion = HA_SW_VERSION;
  config.hwVersion = HA_HW_VERSION;
  config.serialNumber = HA_SERIAL_NUMBER;
  config.configurationUrl = HA_CONFIG_URL;
  config.originName = HA_ORIGIN_NAME;
  config.originSwVersion = HA_ORIGIN_SW_VERSION;
  config.originSupportUrl = HA_ORIGIN_SUPPORT_URL;
  return config;
}
#endif

void setup() {
  // First, before anything can log: the ring of log lines that survives a
  // watchdog reboot. Type "log" on the serial port to read it.
  log::beginPersistentLog();

#if USE_MQTT && !USE_SERIAL_MQTT
  // Read before wdt_begin(), which makes every reset look like the watchdog's.
  bootReason = resetReasonName();
#endif

  delay(1000);

  // On an RP2040 Serial is USB CDC and this number is decoration: the host sets
  // a baud rate, neither end obeys it, and throughput is USB's. It matters on a
  // real UART and nowhere else.
  Serial.begin(115200);

#if USE_LED_FOR_TICK
  pinMode(LED_PIN, OUTPUT);
#endif

  delay(300);

#if DEBUG_LOGGING_ENABLED
  delay(4000); // wait for serial to be ready
  Serial.println("Eclipse OS v0.7.0");
  Serial.println("Copyright 2025 | Jake Rose");
  Serial.print("Relic: ");
  Serial.println(RELIC_NAME);
  // The wiring, first thing, because a board built for the wrong strip is
  // silent in every other way. See src/relics/wiring.h.
  Serial.printf("Strip: GP%u x %u\n", RELIC_WIRING.pin, RELIC_WIRING.length);
  Serial.println("Initializing...\n");

  Serial.println("Debug logging is enabled... Expect performance impact.");
  Serial.println("Use #define DEBUG_LOGGING_ENABLED 0 to disable.\n");
#endif

#if USE_MQTT && !USE_SERIAL_MQTT
  {
    char bootMsg[64];
    snprintf(bootMsg, sizeof(bootMsg), "----- boot %lu, reset: %s -----",
             static_cast<unsigned long>(log::persistentLogBoot()), resetReasonName());
    dbgLog(bootMsg, Verbosity::Warning);
  }
#endif

#if USE_MQTT
#if USE_SERIAL_MQTT
  // Setup Serial MQTT transport
  Serial.println("Using Serial MQTT transport (via serial2mqtt gateway)");
  auto transport = make_unique<MqttTransportSerial>();
  mqttClient = make_unique<MqttClient>(std::move(transport));

  mqttClient->init(createMqttConfig());
  configureMqttClient(*mqttClient);
  mqttClient->connect();
#else
  // Initialize and connect WiFi
  wifiManager = make_unique<WiFiManager>();
  wifiManager->init(WIFI_SSID, WIFI_PASSWORD);
  wifiManager->setHostname(HA_DEVICE_NAME);
  wifiManager->setAutoReconnect(WIFI_AUTO_RECONNECT);
  wifiManager->setReconnectInterval(WIFI_RECONNECT_INTERVAL);

  // At least 20s: the radio joins in a few seconds, but the router's DHCP can
  // take ten more, and a join cut off then is logged as a failure it was not.
  wifiManager->setConnectTimeout(std::max(WIFI_MAX_CONNECT_ATTEMPTS * 0.5f, 20.0f));
  wifiManager->begin();

  // Setup WiFi MQTT transport
  auto transport = make_unique<MqttTransportWiFi>(wifiManager->getClient());
  mqttClient = make_unique<MqttClient>(std::move(transport));

  mqttClient->init(createMqttConfig());
  configureMqttClient(*mqttClient);
#endif
#endif

  // Create the relic
#if RELIC == RELIC_OBELISK
  relic = make_unique<obelisk::ObeliskCore>();
#elif RELIC == RELIC_JACKET
  relic = make_unique<jacket::JacketCore>();
#else
  relic = make_unique<todoist_whiteboard::WhiteboardCore>(*mqttClient);
#endif

  if(relic)
  {
    relic->init();

#if USE_RELIC_LINK
    // Live from here on. Until a desk sends something the relic runs its own
    // patterns exactly as it always has; the link costs a branch per tick.
    relic->getLink().setTransport(&linkTransport);
    relic->getLink().setIdentity(RELIC_NAME);
#endif

#if USE_MQTT
    // Set HA config - tickNetwork() publishes discovery once MQTT is up
    relic->setHomeAssistantConfig(createHomeAssistantConfig());
#if !USE_SERIAL_MQTT
    relic->setDiagnosticsSource([] {
      DeviceDiagnostics now;
      now.ip = WiFi.localIP().toString().c_str();
      now.rssi = wifiManager->getRSSI();
      now.uptimeSeconds = millis() / 1000;
      now.resetReason = bootReason;
      now.mqttSessions = mqttClient->getSessionCount();
      now.freeHeap = rp2040.getFreeHeap();
      return now;
    });
#endif
#endif

#if USE_RENDER_CORE
    relicReady.store(true, std::memory_order_release);
#endif
  }

#if USE_MQTT && !USE_SERIAL_MQTT
#if USE_FLASH_LOG
  // The last boot ended in a lockup: its lines are still in the RAM ring.
  if (rp2040.getResetReason() == RP2040::WDT_RESET)
  {
    log::savePersistentLogToFlash("watchdog reset", kFlashLogIntervalMs);
  }
#endif
  rp2040.wdt_begin(kWatchdogMs);
#endif
}

static void renderFrame() {
  if(relic)
  {
    // runTick reads the link, applies whatever the desk sent, and skips the
    // relic's own rendering while the desk owns the pixels. See
    // RelicCore::runTick.
    relic->runTick();

#if !DEPLOYMENT
    delay(30);
#else
    auto tickStartTime = relic->getTickStartTime();
    auto now = std::chrono::steady_clock::now();
    auto elapsed = now - tickStartTime;

    // convert to milliseconds:
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count();
    float delayTime = std::max(20.0f - ms, 8.0f);
    if(delayTime > 0.0f)
    {
      delay(delayTime);
    }
#endif

#if USE_LED_FOR_TICK
    digitalWrite(LED_PIN, bLEDOn ? HIGH : LOW);
    bLEDOn = !bLEDOn; // toggle the LED every tick
#endif
  }
}

void loop() {

#if USE_MQTT && !USE_SERIAL_MQTT
  // Fed between the steps that can block (a join, a broker connect), so each
  // gets the whole watchdog period on its own.
  rp2040.wdt_reset();

  // Tick WiFi manager for auto-reconnect (only needed for WiFi mode)
  if(wifiManager)
  {
    wifiManager->tick(0.03f);  // ~30ms tick
  }
  rp2040.wdt_reset();
#endif

#if USE_MQTT
  // Tick MQTT client for connection management. Over WiFi, only once there is
  // a network to reach the broker on.
#if !USE_SERIAL_MQTT
  if(mqttClient && wifiManager && wifiManager->isConnected())
#else
  if(mqttClient)
#endif
  {
    mqttClient->tick(0.03f);  // ~30ms tick
  }
#endif

#if USE_MQTT && !USE_SERIAL_MQTT
  rp2040.wdt_reset();
  log::tickPersistentLog();
  superviseNetwork();
#endif

#if USE_RENDER_CORE
  if(relicReady.load(std::memory_order_acquire))
  {
    relic->tickNetwork();
  }
  delay(5);
#else
  renderFrame();
#endif
}

void setup1()
{
}

void loop1()
{
#if USE_RENDER_CORE
  if(relicReady.load(std::memory_order_acquire))
  {
    renderFrame();
  }
  else
  {
    delay(1);
  }
#elif RELIC == RELIC_JACKET
  // the pendant's screen, drawn off the LED core
  if(relic.get())
  {
    relic->tick2();
  }

  delay(10);
#endif
}

// not called anywhere, since when would it be? but worth including for knowledge
void cleanup(void)
{
  relic = nullptr;
}
