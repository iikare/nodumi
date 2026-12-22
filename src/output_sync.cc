#include "output_sync.h"

#include <algorithm>
#include <set>

#include "misc.h"

using std::lock_guard;
using std::unique_lock;

// messages this close to due are sent early, to cover the sender thread waking late
constexpr double send_lead = 0.001 * UNIT_TPS;
// a jump past this is a seek, anything smaller is frame jitter or arrow key scrubbing that keeps playing
constexpr double seek_limit = 0.1 * UNIT_TPS;

void outputInstance::init(midiOutput* out) {
  output = out;

  oThread = thread(&outputInstance::process, this);
}

void outputInstance::updateOffset(double off) {
  auto now = std::chrono::steady_clock::now();

  lock_guard<mutex> lock(crit);
  if (send && anchored) {
    double expect = offset + std::chrono::duration<double>(now - update_last).count() * UNIT_TPS;
    // after a stall off can trail what was played for a frame, so only a drop in off itself is a seek back
    bool back = off < offset && (off < offset - seek_limit || played > off + seek_limit);
    bool forward = off > std::max(expect, played) + seek_limit;
    if (back || forward) {
      silence();
      index = find_index(off);
      stale = true;
      played = off;
    }
    settling = back || forward;
  }
  else {
    index = find_index(off);
    stale = true;
    played = off;
    settling = false;
  }

  anchored = true;
  offset = off;
  update_last = now;
  wake.notify_one();
}

void outputInstance::terminate() {
  {
    lock_guard<mutex> lock(crit);
    if (send) {
      send = false;
      silence();
    }
    end = true;
  }
  wake.notify_one();
  if (oThread.joinable()) {
    oThread.join();
  }
}

void outputInstance::process() {
  unique_lock<mutex> lock(crit);
  while (!end) {
    if (!send || !anchored || settling || index >= message.size()) {
      wake.wait(lock);
      continue;
    }

    if (stale || port_count != output->get_open_count()) {
      restore();
    }

    double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - update_last).count();
    double due = offset + elapsed * UNIT_TPS + send_lead;
    played = std::max(played, due);
    while (index < message.size() && message[index].first <= due) {
      output->sendMessage(&message[index].second);
      sounding |= 1u << (message[index].second[0] & 0x0F);
      index++;
    }

    // sleep until the next message is due, any change from the main thread wakes this early
    if (index < message.size()) {
      wake.wait_for(lock, std::chrono::duration<double>((message[index].first - due) / UNIT_TPS));
    }
  }
}

void outputInstance::load(const vector<pair<double, vector<unsigned char>>>& message) {
  lock_guard<mutex> lock(crit);
  this->message = message;
  used = 0;
  for (const auto& m : message) {
    used |= 1u << (m.second[0] & 0x0F);
  }
  index = 0;
  anchored = false;
}

void outputInstance::allow() {
  lock_guard<mutex> lock(crit);
  if (!send) {
    send = true;
    anchored = false;
  }
}

void outputInstance::disallow(bool force) {
  lock_guard<mutex> lock(crit);
  if (send || force) {
    send = false;
    silence(force);
  }
}

size_t outputInstance::find_index(double off) const {
  auto it = std::lower_bound(message.begin(), message.end(), off,
                             [](const pair<double, vector<unsigned char>>& m, double t) { return m.first < t; });
  return std::distance(message.begin(), it);
}

void outputInstance::silence(bool all) {
  for (unsigned char ch = 0; ch < 16; ch++) {
    if (!all && !(sounding >> ch & 1)) {
      continue;
    }
    for (auto& msg : midiOutput::get_silence(ch)) {
      output->sendMessage(&msg);
    }
  }
  sounding = 0;
}

void outputInstance::restore() {
  stale = false;
  port_count = output->get_open_count();

  constexpr unsigned char reset_controllers = 121;
  for (unsigned char ch = 0; ch < 16; ch++) {
    if (used >> ch & 1) {
      vector<unsigned char> reset = {static_cast<unsigned char>(0xB0 | ch), reset_controllers, 0};
      output->sendMessage(&reset);
    }
  }

  // walking back, only the last message of each kind is still in effect
  std::set<pair<int, int>> seen;
  vector<size_t> active;
  for (size_t i = index; i-- > 0;) {
    const auto& msg = message[i].second;
    const int kind = msg[0] & 0xF0;
    if (kind < 0xB0) {
      continue;
    }
    const int controller = kind == 0xB0 ? msg[1] : 0;
    // parameter numbers and their data only make sense together
    const bool parameter = kind == 0xB0 && (any_of(controller, 6, 38) || (controller >= 96 && controller <= 101));
    if (seen.insert({msg[0], controller}).second || parameter) {
      active.push_back(i);
    }
  }
  for (auto it = active.rbegin(); it != active.rend(); ++it) {
    output->sendMessage(&message[*it].second);
    sounding |= 1u << (message[*it].second[0] & 0x0F);
  }
}
