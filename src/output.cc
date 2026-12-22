#include "output.h"

#include <memory>

#include "misc.h"

midiOutput::midiOutput() : midiOut(nullptr), msgQueue(0), numPort(0), curPort(-1) {
  midiOut = make_unique<RtMidiOut>(RtMidi::UNSPECIFIED, client_name);
  if (midiOut == nullptr) {
    logW(LL_WARN, "unable to initialize MIDI output");
  }
}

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
  numPort = midiOut->getPortCount();
  if (port < 0 || port >= numPort) {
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

  port_name = midiOut->getPortName(port);
  midiOut->openPort(port, port_name);

  curPort = port;
  open_count++;

  logW(LL_INFO, "[OUT] opened port", port);
}

vector<string> midiOutput::getPorts() {
  lock_guard<mutex> lock(crit);
  vector<string> ports;
  numPort = midiOut->getPortCount();
  ports.resize(numPort);
  for (int i = 0; i < numPort; i++) {
    ports[i] = midiOut->getPortName(i);
  }

  return formatPortName(ports);
}

void midiOutput::sendMessage(vector<unsigned char>* msgQueue) {
  lock_guard<mutex> lock(crit);
  if (curPort != -1 && midiOut->isPortOpen()) {
    midiOut->sendMessage(msgQueue);
  }
}
