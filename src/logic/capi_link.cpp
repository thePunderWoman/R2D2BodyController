#include "logic/capi_link.h"

#include <string.h>

using capabilities::Answer;
using capabilities::Request;
using capabilities::RequestStatus;
using capabilities::Verb;

bool CapiLink::isCapi(const char* line) { return strncmp(line, "CAPI,", 5) == 0; }

RequestStatus CapiLink::parse(const char* line, Request& request) const {
  return capabilities::parseRequest(line, strlen(line), boardId_, capabilities_, request);
}

// A parse error sets verbName but not verb, so the roll call is found by name.
bool CapiLink::accepts(const Request& request, uint8_t origin) const {
  if (request.verbName.equals("WHO?")) return true;
  return active_ == CapiPath::kNone || active_ == pathOf(origin);
}

LineAction CapiLink::classify(const char* line, uint8_t origin) const {
  if (!isCapi(line)) return LineAction::Ignore;
  Request request = {};
  const RequestStatus status = parse(line, request);
  if (status == RequestStatus::kIgnore || !accepts(request, origin)) return LineAction::Ignore;
  // Only a move that will happen interrupts: a malformed one just gets ERR.
  if (status == RequestStatus::kOk &&
      (request.verb == Verb::kMove || request.verb == Verb::kMoves ||
       request.verb == Verb::kHome)) {
    return LineAction::Preempt;
  }
  return LineAction::Inline;
}

void CapiLink::handle(const char* line, uint8_t origin) {
  if (classify(line, origin) == LineAction::Ignore) return;

  const size_t length = strlen(line);
  char out[capabilities::kReplyBufferSize];
  const Answer answer = board_.answer(line, length, 0, out, sizeof(out));

  if (answer.rollCall) {
    if (answer.length == 0 || answer.length > capabilities::kMaxHereLength) return;
    memcpy(here_, out, answer.length);
    hereLength_ = answer.length;
    hereOrigin_ = origin;
    hereAt_ = sink_.now();
    hereDelay_ = sink_.rollCallDelay();
    active_ = pathOf(origin);
    poll();
    return;
  }

  // Nothing to say, such as the late copy of a roll call already answered:
  // leave any reply in progress alone.
  if (answer.length == 0) return;

  // A new request replaces a reply still being sent: the client asks for one
  // thing at a time, so the old one is no longer wanted.
  memcpy(request_, line, length + 1);
  requestLength_ = length;
  replyOrigin_ = origin;
  memcpy(first_, out, answer.length);
  firstLength_ = answer.length;
  firstMore_ = answer.more;
  nextLine_ = 0;
  replying_ = true;
  poll();
}

void CapiLink::poll() {
  if (hereLength_ != 0 && (uint32_t)(sink_.now() - hereAt_) >= hereDelay_ &&
      sink_.canSend(hereOrigin_)) {
    sink_.send(hereOrigin_, here_, hereLength_);
    hereLength_ = 0;
  }

  while (replying_ && sink_.canSend(replyOrigin_)) {
    if (nextLine_ == 0) {
      if (firstLength_ != 0) sink_.send(replyOrigin_, first_, firstLength_);
      if (!firstMore_) {
        replying_ = false;
        break;
      }
      nextLine_ = 1;
      continue;
    }
    char out[capabilities::kReplyBufferSize];
    const Answer answer = board_.answer(request_, requestLength_, nextLine_, out, sizeof(out));
    if (answer.length != 0) sink_.send(replyOrigin_, out, answer.length);
    if (!answer.more || nextLine_ == 255) {
      replying_ = false;
      break;
    }
    nextLine_++;
  }
}

void CapiLink::pathLost(CapiPath path) {
  if (active_ == path) active_ = CapiPath::kNone;
  if (hereLength_ != 0 && pathOf(hereOrigin_) == path) hereLength_ = 0;
  if (replying_ && pathOf(replyOrigin_) == path) replying_ = false;
}
