#include "wcb_mesh.h"

#include <WCB_Client.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <string.h>

#include "config.h"
#include "vocalizer.h"
#include "wcb_hcr_transport.h"
#include "wcb_secrets.h"

static WCB_Client WCBMesh(WCB_MESH_OCT2, WCB_MESH_OCT3, WCB_MESH_PASSWORD,
                           WCB_MESH_QUANTITY, WCB_MESH_DEVICE_ID);
static WCBHcrTransport HCRMeshTransport;
static bool meshReady = false;

// CAPI lines from the mesh. The command callback runs on the Wi-Fi task, so
// it only queues them; the loop takes them with takeMeshCapiLine().
struct MeshCapiLine {
  uint8_t sender;
  char line[kMeshCapiLineMax + 1];
};
static QueueHandle_t meshCapiLines = nullptr;
static const UBaseType_t kMeshCapiQueueDepth = 4;
static unsigned long lastCapiSend = 0;
static const unsigned long kCapiSendSpacingMs = 10;  // a long reply, one line at a time

static void onMeshCommand(uint8_t senderID, const char* command) {
  if (meshCapiLines == nullptr || strncmp(command, "CAPI,", 5) != 0) return;
  size_t n = strlen(command);
  while (n > 0 && (command[n - 1] == '\r' || command[n - 1] == '\n')) n--;
  if (n > kMeshCapiLineMax) return;  // over-long requests are ignored, as on serial
  MeshCapiLine item;
  item.sender = senderID;
  memcpy(item.line, command, n);
  item.line[n] = '\0';
  xQueueSend(meshCapiLines, &item, 0);  // full: dropped; the client asks again
}

void beginWCBMesh() {
  // Installed before begin() so it's in place even if the mesh never comes up:
  // the transport falls back to a wrapped UART0 write itself, since the
  // library's own bare-frame fallback is dropped by a native-HCR WCB.
  HCR.setExternalTransport(&HCRMeshTransport);

  meshCapiLines = xQueueCreate(kMeshCapiQueueDepth, sizeof(MeshCapiLine));
  WCBMesh.onCommand(onMeshCommand);

  // Pin the mesh channel explicitly so WIFI_STA at boot and the on-demand
  // OTA SoftAP (startOTAWebServer() in web_page.cpp) always share the same
  // radio channel.
  WCBMesh.setMeshChannel(WCB_MESH_CHANNEL);
  if (!WCBMesh.begin()) {
    DEBUG_PRINT_LN(F("WCB mesh: begin() failed -- HCR/panel commands stay on WCBSerial"));
    return;
  }
  meshReady = true;
}

void updateWCBMesh() {
  if (meshReady) WCBMesh.update();
}

bool sendHcrViaMesh(const char *line) {
  if (!meshReady || !WCBMesh.isOnline(WCB_HCR_TARGET_WCB)) return false;
  return WCBMesh.send(WCB_HCR_TARGET_WCB, line);
}

bool sendPanelCommandViaMesh(const char *cmd) {
  if (!meshReady || !WCBMesh.isOnline(WCB_PANEL_TARGET_ID)) return false;
  return WCBMesh.send(WCB_PANEL_TARGET_ID, cmd);
}

bool takeMeshCapiLine(char* line, uint8_t& sender) {
  MeshCapiLine item;
  if (meshCapiLines == nullptr || xQueueReceive(meshCapiLines, &item, 0) != pdTRUE) return false;
  strcpy(line, item.line);
  sender = item.sender;
  return true;
}

bool meshCapiCanSend() {
  return meshReady && millis() - lastCapiSend >= kCapiSendSpacingMs;
}

bool sendMeshCapiLine(uint8_t target, const char* line, size_t size) {
  lastCapiSend = millis();
  if (!meshReady || size > kMeshCapiReplyMax) return false;
  char buf[kMeshCapiReplyMax + 1];
  memcpy(buf, line, size);
  buf[size] = '\0';
  return WCBMesh.send(target, buf);
}
