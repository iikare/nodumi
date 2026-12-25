#pragma once

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "log.h"
#include "midi.h"
#include "midi_client.h"
#include "note.h"

using std::lock_guard;
using std::make_unique;
using std::mutex;
using std::string;
using std::unique_ptr;
using std::vector;

class midiOutput {
 public:
  midiOutput();

  // named so the input side can recognise this app's own output and never read it back
  static constexpr const char* client_name = "nodumi output";

  bool isPortOpen() {
    lock_guard<mutex> lock(crit);
    return midiOut != nullptr && midiOut->isPortOpen();
  }
  // messages that release the pedals and stop all notes of a channel
  static vector<vector<unsigned char>> get_silence(unsigned char channel);
  void openPort(int port);
  // goes up whenever another port is opened
  int get_open_count() const { return open_count; }
  void sendMessage(vector<unsigned char>* msgQueue);

  vector<string> getPorts();
  // place of the open port in getPorts(), or -1
  int find_port();
  const string& get_port_name() const { return port_name; }

 private:
  int count_ports() const;

  unique_ptr<RtMidiOut> midiOut;
  string port_name;
  int curPort;
  std::atomic<int> open_count = 0;

  // the output thread sends while the main thread switches ports or echoes live input
  mutex crit;
};
