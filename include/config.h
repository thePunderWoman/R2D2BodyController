// Jessica's Astromech Body Controller Firmware — ESP32-C3 SuperMini + Pololu Maestro + RGB-DPL
// Configuration Header
#pragma once

#include <Arduino.h>

// -------------------------------------------------
// Debug output — defined first since driver helpers further down use it.
// Comment out DEBUG to silence all DEBUG_PRINT*/DEBUG_PRINT_LN* output.
// -------------------------------------------------
// #define DEBUG

#ifdef DEBUG
#define DEBUG_PRINT_LN(msg)  Serial.println(msg)
#define DEBUG_PRINT(msg)  Serial.print(msg)
#define DEBUG_PRINT_LN_DEC(msg, dec_places) Serial.println(msg, dec_places)
#define DEBUG_PRINT_DEC(msg, dec_places) Serial.print(msg, dec_places)
#else
#define DEBUG_PRINT_LN(msg)
#define DEBUG_PRINT(msg)
#define DEBUG_PRINT_LN_DEC(msg, dec_places)
#define DEBUG_PRINT_DEC(msg, dec_places)
#endif

// -------------------------------------------------
// I2C Address (kept for reference / parity with sibling boards on the bus)
// -------------------------------------------------
#define I2CAddress 9      //I2C Address for Body Controller

// Destination I2C addresses
#define STEALTH_CNTL 0    // Main Stealth Controller (Master for the Body I2C bus)
#define BODY_EXP 9        // Body Controller
#define DOME_EXP 12       // Dome Astropixels Plus
#define LOGICS 10         // Rseries Logics (Teensy version)
#define MAGIC_PNL 20      // Magic Panel
#define PSI_FRNT 22       // Front PSI
#define PSI_REAR 23       // Rear PSI
#define FLTHY_HP 25       // FlthyHP Breakout Board
#define PERI_LIFT 32      // Periscope Lifter

// -------------------------------------------------
// Firmware identity — shown on the OTA update page (see web_page.h). Bump
// FIRMWARE_VERSION by hand each release.
// -------------------------------------------------
#define FIRMWARE_VERSION "2.0.0"
#define BOARD_REV        "1.0"
#define MCU_VARIANT      "ESP32-C3 SuperMini"

// -------------------------------------------------
// WiFi AP for wireless firmware updates. Starts off at boot to cut RF noise;
// enable via CAPI WIFIAP,ON or BD:WIFI1, connect to this network, and browse
// to http://bodycontroller.local/ (or the IP reported by WIFIAP,STATUS?).
// -------------------------------------------------
#define OTA_AP_SSID     "BodyController"
#define OTA_AP_PASSWORD "Astromech"   // CHANGE ME before flashing

// Onboard LED on the SuperMini board (nologo_esp32c3_super_mini variant)
#define STATUS_LED 8

// -------------------------------------------------
// Serial buses
// -------------------------------------------------
// UART0 — shared trunk: WCB commands in, periscope commands out
// (sendBusCommand() in bus.cpp), and the fallback path for HCR vocalizer
// and RGB-DPL panel commands when their WCB mesh unicast isn't reachable
// (see wcb_hcr_transport.h and sendPanelLightCommand() in bus.cpp). HCR
// commands are wrapped as ";H,RAW,<frame>" on this path too, for the WCB's
// native HCR handling.
// These are the conventional default UART0 pins on ESP32-C3 boards; verify
// against your SuperMini's silkscreen. The HardwareSerial object itself
// lives in bus.h/bus.cpp.
#define WCB_RX_PIN 20
#define WCB_TX_PIN 21
#define WCB_BAUD   9600

// UART1 — Pololu Mini Maestro 12, Compact Protocol only. Configure the
// Maestro itself (via Maestro Control Center) to "Fixed Baud Rate" at
// MAESTRO_BAUD to match — it won't talk back until that's set. The
// HardwareSerial object itself lives in maestro.h/maestro.cpp.
#define MAESTRO_RX_PIN 3
#define MAESTRO_TX_PIN 4
#define MAESTRO_BAUD   115200

// Optional hardware lines, not required for basic operation but wired up
// for resilience/diagnostics. Neither GPIO5 nor GPIO6 is an ESP32-C3
// strapping pin, so they're safe regardless of what the Maestro is doing
// to them at boot (GPIO2/8/9 are the ones to avoid — see the note on
// MAESTRO_ERR_PIN below for why that mattered here).
#define MAESTRO_RST_PIN 5  // ESP32 output -> Maestro RST (active low; Maestro pulls it up internally, so idle-high here is safe)
#define MAESTRO_ERR_PIN 6  // Maestro ERR -> ESP32 input (idles LOW when no error, which is why this can't be a strapping pin)

#define NBR_SERVOS 6  // Number of servos == Maestro channels 0-5

// Easy names for the servo index / Maestro channel number — same value
// serves both roles, no separate pin table needed now that the Maestro
// generates the actual PWM.
#define LEFT_DOOR 0
#define RIGHT_DOOR 1
#define CBI_DOOR 2
#define DATA_DOOR 3
#define BOTTOM_UTIL_ARM 4
#define TOP_UTIL_ARM 5

//Servo Speeds — Maestro Set Speed units, (0.25us)/(10ms). This works out to
// the exact same us/sec-per-unit rate as VarSpeedServo's old speed units
// (both are "N minimal-time-units per fixed tick" designs that happen to
// reduce to the same 25 us/sec-per-unit constant), so the original 0-255
// values carry over unscaled. Still just a starting point — retune by feel.
#define UTILITYARMSSPEED 100 // servo speed for opening utility arms. 1=super slow, 255=fastest
#define UTILITYARMSSPEED2 45 // servo speed for opening utility arms. 1=super slow, 255=fastest
#define UTILITYARMSSPEED3 35 // servo speed for opening utility arms. 1=super slow, 255=fastest

// Utility-arm trigger (BD:TOPARMPCT / BOTARMPCT / UARMSPCT) move speed. The
// Maestro moves at a fixed rate, so time scales with distance: at the same
// speed as TOPARM/BOTARM/UARMS a full 0->100 sweep takes as long as a normal
// arm open (~450 ms) and a small step a few ms. Never 0 (0 = no limit).
#define ARM_TRIGGER_SPEED UTILITYARMSSPEED

#define DOOR_OPEN_SPEED 120 // servo speed for opening door
#define DOOR_CLOSE_SPEED 100 // servo speed for opening door

#define SCREAM_SPEED 250

#define OVERLOAD_DRIFT_SPEED 30

#define FLUTTER_SPEED 150       // servo speed for the flutter wave open/close
#define FLUTTER_STAGGER_MS 120  // delay between each door starting its move, right to left
#define FLUTTER_HOLD_MS 500     // how long doors hold halfway open before closing wave

// How long after a commanded move should finish before its channel gets
// released (Set Target 0) if nothing re-commands it first. The Maestro
// holds a channel under power indefinitely once it reaches a target --
// unlike VarSpeedServo/ReelTwo, which auto-detached after settling -- and
// a servo held under power while stationary is exactly what causes the
// hunting/buzz noise. This margin is padding on top of the estimated move
// time, to allow for the Maestro's own settle/overshoot.
#define SERVO_RELEASE_MARGIN_MS 300

// Servo calibration DEFAULTS (us). Each servo's closed and open ends are
// also its travel limits: moveServo() never goes past them. The live values
// are in the servo table (servo_config.h): CAPI can change and save them
// (SERVO,SET then SERVO,SAVE), and SERVO,RESET restores these. Code reads
// them with closedUs(ch) / openUs(ch) / percentUs(ch, pct), never from here.
// Also set the Maestro's own per-channel limits (Maestro Control Center) a
// little outside these, as a hardware backstop.
#define TOP_ARM_OPEN_DEFAULT 650
#define BOTTOM_ARM_OPEN_DEFAULT 750
#define LEFT_DOOR_OPEN_DEFAULT 2200
#define RIGHT_DOOR_OPEN_DEFAULT 1430
#define CBI_DOOR_OPEN_DEFAULT 1100
#define DATA_DOOR_OPEN_DEFAULT 950

#define TOP_ARM_CLOSE_DEFAULT 1780
#define BOTTOM_ARM_CLOSE_DEFAULT 1800
#define LEFT_DOOR_CLOSE_DEFAULT 1500
#define RIGHT_DOOR_CLOSE_DEFAULT 2000
#define CBI_DOOR_CLOSE_DEFAULT 1780
#define DATA_DOOR_CLOSE_DEFAULT 1950

// -------------------------------------------------
// CAPI (PunderWorks CapabilitiesAPI): how this board reports itself to a
// controller such as Amidala. See "CAPI" in README.md.
// -------------------------------------------------
#define CAPI_BOARD_ID   "BODY"             // 1-6 chars, A-Z0-9; unique on the droid
#define CAPI_BOARD_NAME "Body Controller"  // 1-24 chars
#define CAPI_BOARD_TYPE "ESP32-C3"         // 1-16 chars (MCU_VARIANT is too long)
#define CAPI_DESCRIPTION "R2-D2 body: doors, utility arms, sound and panel lights"
// The command prefixes discovery reports as this board's (space-separated).
// Only BD:. ":" (Marcduino) is AstroPixels' and is left to it, and the
// legacy CB/DP panel-light lines aren't for a controller's command picker.
#define CAPI_COMMAND_PREFIXES "BD:"

// -------------------------------------------------
// WCB mesh (ESP-NOW) unicast targets — see wcb_mesh.h/wcb_mesh.cpp. Network
// identity (octets/password/quantity/this board's own device id) lives in
// wcb_secrets.h, not here — see wcb_secrets.h.example.
// -------------------------------------------------
#define WCB_MESH_CHANNEL     1  // Shared ESP-NOW mesh and SoftAP radio channel
#define WCB_HCR_TARGET_WCB   1  // WCB that owns the HCR board via ?HCR,PORT,Sx:baud (native HCR, firmware 6.1.0+;
                                // the serial port is configured on the WCB itself, not here)
#define WCB_PANEL_TARGET_ID  4  // RGB-DPL panel lights' own WCB_Client device id
