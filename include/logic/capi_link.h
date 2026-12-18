// capi_link.h — carries CAPI request lines to the capabilities Board and its
// replies back, on the path each request came in on. Hardware-free (no
// Arduino); the firmware supplies the links through CapiSink.
//
// Lines come from two paths: UART0 (origin kSerialOrigin) and the WCB mesh
// (origin = the sender's WCB id, 1-20). The same request can arrive on both,
// when a WCB copies a mesh broadcast onto its serial port too. So:
//   - A roll call (WHO?) is taken from either path. The Board answers each
//     nonce once, and the path whose copy arrived first becomes the active
//     path: the one the client will send everything else on.
//   - Every other request is taken only from the active path (from either
//     before the first roll call). A late copy on the other path would
//     otherwise undo a newer write.
//   - pathLost() forgets the active path when its link goes down (Wi-Fi off),
//     so the next roll call can move it to the other path.
//
// A reply can be many lines (CMD,LIST? is one per command). They are sent one
// at a time, as fast as the link takes them (CapiSink::canSend), and rebuilt
// on demand with Board::answer(), so nothing but the request is kept.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <capabilities/board.h>

#include "logic/command_runner.h"

const uint8_t kSerialOrigin = 0;

enum class CapiPath : uint8_t { kNone, kSerial, kMesh };

inline CapiPath pathOf(uint8_t origin) {
  return origin == kSerialOrigin ? CapiPath::kSerial : CapiPath::kMesh;
}

class CapiSink {
 public:
  virtual ~CapiSink() {}
  virtual unsigned long now() = 0;
  // True when the link to origin can take one more reply line now.
  virtual bool canSend(uint8_t origin) = 0;
  // One reply line, without its terminator.
  virtual void send(uint8_t origin, const char* line, size_t size) = 0;
  // The roll-call delay: a random 0-250 ms.
  virtual uint16_t rollCallDelay() = 0;
};

class CapiLink {
 public:
  CapiLink(capabilities::Board& board, const char* boardId, uint8_t capabilities, CapiSink& sink)
      : board_(board), boardId_(boardId), capabilities_(capabilities), sink_(sink) {}

  // True for a line that starts "CAPI,".
  static bool isCapi(const char* line);

  // How the CommandRunner treats a CAPI line from origin: Ignore when it
  // isn't for this board or came on the wrong path; Preempt for MOVE, MOVES
  // and HOME, which interrupt a running sequence like any body command; Inline
  // for the rest (roll call, LIST?, SET, ...), which answer at once.
  LineAction classify(const char* line, uint8_t origin) const;

  // Carries out a CAPI line the CommandRunner dispatched, and starts its reply.
  void handle(const char* line, uint8_t origin);

  // Sends whatever reply lines are due. Call from loop() and while waiting.
  void poll();

  // The link for path went down: stop replying on it, and forget it as the
  // active path.
  void pathLost(CapiPath path);

  CapiPath activePath() const { return active_; }

 private:
  bool accepts(const capabilities::Request& request, uint8_t origin) const;
  capabilities::RequestStatus parse(const char* line, capabilities::Request& request) const;

  capabilities::Board& board_;
  const char* boardId_;
  uint8_t capabilities_;
  CapiSink& sink_;
  CapiPath active_ = CapiPath::kNone;

  // A HERE waiting for its roll-call delay.
  char here_[capabilities::kMaxHereLength + 1] = {};
  size_t hereLength_ = 0;
  uint8_t hereOrigin_ = 0;
  unsigned long hereAt_ = 0;
  uint16_t hereDelay_ = 0;

  // The reply being sent: its request, and the next line to send. Line 0 is
  // kept as built, since building it carried out the request.
  char request_[capabilities::kRequestBufferSize] = {};
  size_t requestLength_ = 0;
  uint8_t replyOrigin_ = 0;
  bool replying_ = false;
  uint8_t nextLine_ = 0;
  char first_[capabilities::kReplyBufferSize] = {};
  size_t firstLength_ = 0;
  bool firstMore_ = false;
};
