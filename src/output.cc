#include "output.h"

#include <memory>

#include "misc.h"

midiOutput::midiOutput() : midiOut(make_midi_out(client_name)), curPort(-1) {}

vector<vector<unsigned char>> midiOutput::get_silence(unsigned char channel) {
  constexpr unsigned char sustain = 64;
  constexpr unsigned char sostenuto = 66;
  constexpr unsigned char all_sound_off = 120;
  constexpr unsigned char all_notes_off = 123;

  // one message each for backends that can't take more
  const unsigned char status = 0xB0 | channel;
  return {{status, sustain, 0}, {status, sostenuto, 0}, {status, all_sound_off, 0}, {status, all_notes_off, 0}};
}

void midiOutput::openPort(int port) {
  lock_guard<mutex> lock(crit);
  if (port < 0 || port >= count_ports()) {
    logW(LL_WARN, "unable to open port number", port);
    return;
  }

  if (midiOut->isPortOpen()) {
    // notes would keep sounding on the old port
    for (unsigned char ch = 0; ch < 16; ch++) {
      for (auto& msg : get_silence(ch)) {
        midiOut->sendMessage(&msg);
      }
    }
    midiOut->closePort();
  }
  curPort = -1;

  port_name = midiOut->getPortName(port);
  midiOut->openPort(port, port_name);
  if (!midiOut->isPortOpen()) {
    return;
  }

  curPort = port;
  open_count++;

  logW(LL_INFO, "[OUT] opened port", port);
}

int midiOutput::count_ports() const { return midiOut != nullptr ? midiOut->getPortCount() : 0; }

vector<string> midiOutput::getPorts() {
  lock_guard<mutex> lock(crit);
  vector<string> ports;
  const int count = count_ports();
  for (int i = 0; i < count; i++) {
    ports.push_back(midiOut->getPortName(i));
  }

  return formatPortName(ports);
}

int midiOutput::find_port() {
  lock_guard<mutex> lock(crit);
  const int count = curPort != -1 ? count_ports() : 0;
  for (int i = 0; i < count; i++) {
    if (midiOut->getPortName(i) == port_name) {
      return i;
    }
  }
  return -1;
}

void midiOutput::sendMessage(vector<unsigned char>* msgQueue) {
  lock_guard<mutex> lock(crit);
  if (curPort != -1 && midiOut->isPortOpen()) {
    midiOut->sendMessage(msgQueue);
  }
}
