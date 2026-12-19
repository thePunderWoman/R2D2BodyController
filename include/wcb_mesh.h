// wcb_mesh.h — owns the WCB_Client ESP-NOW mesh connection Body Controller
// uses to unicast commands directly to their destination boards instead of
// sharing the WCBSerial trunk with everything else on it:
//   - HCR audio commands -> WCB_HCR_TARGET_WCB, wrapped as ";H,RAW,<frame>"
//     for that WCB's native HCR handling (see wcb_hcr_transport.h)
//   - RGB-DPL panel commands -> WCB_PANEL_TARGET_ID (see sendPanelCommandViaMesh)
// Both fall back to WCBSerial automatically whenever the mesh isn't joined
// or a send fails, so audio/lighting keep working even with WiFi off.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Call once from setup(). Brings up WIFI_STA on WCB_MESH_CHANNEL; when the
// OTA SoftAP is later enabled on demand, it upgrades to WIFI_AP_STA on the
// same channel so the mesh keeps running.
void beginWCBMesh();

// Call every loop() iteration -- required by WCB_Client's own contract.
void updateWCBMesh();

// Unicasts one already-wrapped HCR line (";H,RAW,<frame>") to WCB_HCR_TARGET_WCB
// over the mesh. Returns true if handed off; false if the mesh isn't joined or
// that WCB is offline (caller writes the same line to UART0 instead -- never a
// bare frame, see wcb_hcr_transport.h).
bool sendHcrViaMesh(const char *line);

// Unicasts cmd as a text command to the RGB-DPL panel lights over the mesh.
// Returns true if handed off (caller should skip the WCBSerial write);
// false if the mesh target isn't reachable (caller should fall back to
// WCBSerial).
bool sendPanelCommandViaMesh(const char *cmd);

// CAPI over the mesh (see logic/capi_link.h). Lines longer than these are
// ignored (requests) or not sent (replies).
const size_t kMeshCapiLineMax = 63;
const size_t kMeshCapiReplyMax = 179;

// The next CAPI request line a mesh peer sent, copied into line
// (kMeshCapiLineMax + 1 bytes) with its sender's WCB id. False if none.
bool takeMeshCapiLine(char* line, uint8_t& sender);

// True when the mesh is up and can take another reply line: lines of a long
// reply are spaced out so the ESP-NOW queue isn't flooded.
bool meshCapiCanSend();

// Sends one CAPI reply line (without terminator) to a mesh peer.
bool sendMeshCapiLine(uint8_t target, const char* line, size_t size);
