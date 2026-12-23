#include "misc.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <utility>

#include "data.h"
#include "define.h"
#include "log.h"
#include "wrap.h"

using std::hex;
using std::min;
using std::stringstream;
using std::to_string;

double getDistance(int x1, int y1, int x2, int y2) {
  double deltaX = abs(x1 - x2);
  double deltaY = abs(y1 - y2);
  return sqrt(pow(deltaX, 2) + pow(deltaY, 2));
}

string getNoteInfo(int noteTrack, int notePos, bool isFlat) {
  string result = "";
  // keys below A0 have negative positions
  int key = (notePos + 24) % 12;
  int octave = (notePos + 21) / 12 - 1;
  switch (key) {
    case 0:
      result += "A";
      break;
    case 1:
      result += isFlat ? "Bb" : "A#";
      break;
    case 2:
      result += "B";
      break;
    case 3:
      result += "C";
      break;
    case 4:
      result += isFlat ? "Db" : "C#";
      break;
    case 5:
      result += "D";
      break;
    case 6:
      result += isFlat ? "Eb" : "D#";
      break;
    case 7:
      result += "E";
      break;
    case 8:
      result += "F";
      break;
    case 9:
      result += isFlat ? "Gb" : "F#";
      break;
    case 10:
      result += "G";
      break;
    case 11:
      result += isFlat ? "Ab" : "G#";
      break;
    default:
      return "";
      break;
  }
  result += to_string(octave);
  result += " | " + ctr.text.getString("GET_SONG_INFO_TRACK") + " " + to_string(noteTrack + 1);
  return result;
}

string getSongPercent(double pos) {
  if (ctr.getLiveState()) {
    return "";
  }

  const double total = ctr.getLastTime();
  const double percent = total > 0 ? 100 * pos / total : 0;

  // rounded down, so only the very end shows 100%
  stringstream result;
  result << std::fixed << std::setprecision(2) << floor(percent * 100) / 100 << "%";
  return result.str();
}

string getSongTime(double pos) {
  string result;
  double total = ctr.getLastTime();

  result += toMinutes(floor(pos / UNIT_TPS));
  if (!ctr.getLiveState()) {
    result += " / ";
    result += toMinutes(floor(total / UNIT_TPS));
  }

  return result;
}

string toMinutes(double seconds) {
  string result;

  int hours = seconds / 3600;
  int min = static_cast<int>(seconds / 60) % 60;
  int sec = static_cast<int>(round(seconds)) % 60;

  if (hours != 0) {
    string hrStr = to_string(hours);
    if (hours < 10) {
      hrStr = "0" + hrStr;
    }
    result += hrStr;
    result += ":";
  }

  string minStr = to_string(min);
  if (min < 10 && hours != 0) {
    minStr = "0" + minStr;
  }
  result += minStr;
  result += ":";

  string secStr = to_string(sec);
  if (sec < 10) {
    secStr = "0" + secStr;
  }
  result += secStr;

  return result;
}

string colorToHex(const colorRGB& col) {
  stringstream result;
  result << "#";
  result << std::hex << std::setw(6) << std::setfill('0')
         << ((int)col.r << 16 | (int)col.g << 8 | (int)col.b << 0);
  string s = result.str();
  std::transform(s.begin(), s.end(), s.begin(), ::toupper);
  return s;
}

rect pointToRect(const point& a, const point& b) {
  rect result = {0, 0, 0, 0};

  result.x = a.x - 2;
  result.y = min(a.y, b.y) - 4;
  result.width = b.x - a.x + 4;
  result.height = abs(b.y - a.y) + 8;

  return result;
}

point getMousePosition() { return ctr.window.get_mouse(); }

vector<string>& formatPortName(vector<string>& ports) {
  for (unsigned int i = 0; i < ports.size(); i++) {
    int sp = 0;
    for (unsigned int j = 0; j < ports[i].length(); j++) {
      // break after second space/colon
      if (any_of(ports[i][j], ' ', ':')) {
        sp++;
      }
      if (sp == 2) {
        ports[i] = ports[i].substr(0, j);
        break;
      }
    }
  }

  return ports;
}

string getExtension(const string& path) {
  // the file name's text after its last dot, so four letter extensions like midi and jpeg work too
  string ext = std::filesystem::path(path).extension().string();
  if (!ext.empty()) {
    ext.erase(0, 1);
  }
  transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
  return ext;
}

string getDirectory(const string& path) {
  string dir = path;
  int pos = dir.find_last_of("/\\");
  return dir.substr(0, pos);
}

bool isValidPath(const string& path, int pathTypes...) {
  std::error_code error;
  if (!std::filesystem::exists(path, error)) {
    return false;
  }

  string ext = getExtension(path);

  return isValidExtension(ext, pathTypes);
}

bool isValidExtension(const string& ext, int pathType) {
  switch (pathType) {
    case PATH_DATA:
      return any_of(ext, "mid", "midi", "mki");
    case PATH_IMAGE:
      return any_of(ext, "png", "jpg", "jpeg");
    case PATH_MKI:
      return ext == "mki";
    default:
      return false;
  }
}

bool isValidExtension(const string& ext, int pathType, int pathTypes...) {
  return isValidExtension(ext, pathType) || isValidExtension(ext, pathTypes);
}

string read_file(const string& path) {
  std::ifstream file(std::filesystem::path(path), std::ios::binary);
  std::ostringstream bytes;
  bytes << file.rdbuf();
  return std::move(bytes).str();
}

string toHex(int dec) {
  stringstream stream;
  stream << hex << dec;
  return stream.str();
}

double get_brightness(const colorRGB& col) { return (0.299 * col.r + 0.587 * col.g + 0.114 * col.b) / 255; }

colorRGB maximizeDeltaE(const colorRGB& ref) {
  // resticted to grayscale only
  // v \in [0,255]
  colorLAB r1(ref);
  unsigned int maxDE = 0;
  unsigned char optV = 0;
  for (unsigned int v = 0; v <= 255; ++v) {
    colorLAB r2(colorRGB(v, v, v));
    double dE = deltaE(r1, r2);
    if (dE > maxDE) {
      maxDE = dE;
      optV = v;
      // logQ(v,":", dE);
    }
  }
  // logQ(optV,":", maxDE);
  return colorRGB(optV, optV, optV);
  // return ctr.bgLight;
}
