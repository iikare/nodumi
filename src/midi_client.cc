#include "midi_client.h"

#include <string>

#include "../dpd/rtmidi/rtmidi_c.h"
#include "log.h"

using std::string;
using std::unique_ptr;

namespace {

void log_error(RtMidiError::Type type, const string& message, void*) {
  if (type != RtMidiError::DEBUG_WARNING) {
    logW(LL_WARN, message);
  }
}

template <class T>
unique_ptr<T> take_client(RtMidiWrapper* created, const char* name) {
  const unique_ptr<RtMidiWrapper> wrapper(created);
  unique_ptr<T> client(static_cast<T*>(wrapper->ptr));
  if (client == nullptr) {
    logW(LL_WARN, "unable to create", name);
    return client;
  }
  // errors are thrown without a callback
  client->setErrorCallback(log_error);
  return client;
}

}  // namespace

// constructors can throw before a callback is set, which the C interface catches
unique_ptr<RtMidiIn> make_midi_in(const char* name) {
  constexpr unsigned int queue_size = 100;
  return take_client<RtMidiIn>(rtmidi_in_create(RTMIDI_API_UNSPECIFIED, name, queue_size), name);
}

unique_ptr<RtMidiOut> make_midi_out(const char* name) {
  return take_client<RtMidiOut>(rtmidi_out_create(RTMIDI_API_UNSPECIFIED, name), name);
}
