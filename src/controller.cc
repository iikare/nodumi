#include "controller.h"

#include <stdlib.h>

#include <bit>
#include <bitset>
#include <chrono>
#include <filesystem>
#include <limits>
#include <random>

#include "build_target.h"
#include "define.h"
#include "log.h"
#include "menuctr.h"
#include "voronoi.h"
#include "wrap.h"

using std::make_pair;
using std::ofstream;
using std::stringstream;

controller::controller() : midiData() {
  file = midi();
  image = imageController();
  menu = menuController();
  programState = true;
  playState = false;
  livePlayState = false;
  livePlayOffset = 0;
  notes = &file.notes;

  optimizeBGColor();

  getColorScheme(128, setVelocityOn, setVelocityOff);
  getColorScheme(12, setTonicOn, setTonicOff);
  getColorScheme(1, setTrackOn, setTrackOff);
}

namespace {

const string window_title = string(W_NAME) + " " + string(W_VER);

}  // namespace

bool controller::init(vector<asset>& assetSet) {
  if (!window.init(window_title, W_WIDTH, W_HEIGHT) || !gfx.init()) {
    window.close();
    return false;
  }
  atlas.init();

  srand(time(0));

  std::mt19937 gen(rd());

  initData(assetSet);

  text.init();

  dialog.init();

  fileOutput.init(&output);

  updateFrameBuffer();

  vec3 startCol = {1.0f, 0.0f, 0.0f};
  setShaderValue("SH_SQUARE", "blend_color", startCol);

  setShaderValue("SH_VORONOI", "bg_color", bgColor2);

  setShaderValue("SH_LEVEL", "use_bw", 0);
  setShaderValue("SH_LEVEL", "use_rgb", 0);
  setShaderValue("SH_LEVEL", "thr_bw", 1.0f);
  setShaderValue("SH_LEVEL", "thr_r", 1.0f);
  setShaderValue("SH_LEVEL", "thr_g", 1.0f);
  setShaderValue("SH_LEVEL", "thr_b", 1.0f);

  updateResolution();
  shadow.init();

  // a resize before the first frame scales the now line from this width
  lastWidth = getWidth();

  warning.init();
  return true;
}

void controller::initData(const vector<asset>& assetSet) {
  const char* default_vs = "";
  for (const auto& item : assetSet) {
    if (item.assetType == ASSET::SHADER && item.assetName == DEFAULT_SHADER) {
      default_vs = reinterpret_cast<const char*>(item.dataVS);
    }
  }

  for (const auto& item : assetSet) {
    switch (item.assetType) {
      using enum ASSET;
      case FONT:
        fontMap.insert(make_pair(item.assetName, make_pair(item, map<int, font_face>())));
        break;
      case IMAGE: {
        auto it = imageMap.find(item.assetName);
        if (it == imageMap.end()) {
          // asset not already loaded, so we should load it
          image_data tmpImg;
          if (!decode_image(item.data, item.dataLen, tmpImg)) {
            break;
          }

          if (item.assetName == "ICON") {
            window.set_icon(tmpImg.width, tmpImg.height, tmpImg.pixels.data());
          }

          // add to image map for future reference
          imageMap.insert(
              make_pair(item.assetName, gfx.load_texture(tmpImg.width, tmpImg.height, tmpImg.pixels.data())));
        }
      } break;

      case SHADER: {
        auto it = shaderMap.find(item.assetName);

        if (it == shaderMap.end()) {
          // asset not already loaded, so we should load it

          shaderData tmpShaderData(item, default_vs);

          // add to shader map for future reference
          shaderMap.insert(make_pair(item.assetName, tmpShaderData));
        }
      } break;
      case MODEL:
        modelMap.insert(make_pair(item.assetName, make_pair(item.data, item.dataLen)));
        break;
      default:
        // these items aren't statically loaded
        break;
    }
  }
  gfx.set_default_shader(&getShaderData(DEFAULT_SHADER).get_program());
}

font_face& controller::getFont(const string& id, int size) {
  // find if a font with this id exists
  auto fit = fontMap.find(id);
  if (fit == fontMap.end()) {
    logW(LL_CRIT, "invalid font id -", id);
    // return nullptr;
    fit = fontMap.begin();
  }

  // if this font exists, find map of font size to font pointer
  auto it = fit->second.second.find(size);
  if (it == fit->second.second.end()) {
    // if end is reached, this font combination doesn't exist and needs to be
    // created

    it = fit->second.second.insert(make_pair(size, font_face(fit->second.first.data, size))).first;
  }

  return it->second;
}

texture& controller::getImage(const string& imageIdentifier) {
  auto it = imageMap.find(imageIdentifier);
  if (it == imageMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded image w/ identifier: " + imageIdentifier);
    // exit(1);
  }
  return it->second;
}

pair<unsigned char*, unsigned int>& controller::getModel(const string& modelIdentifier) {
  auto it = modelMap.find(modelIdentifier);
  if (it == modelMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded model w/ identifier: " + modelIdentifier);
    // a missing model reads as empty, which the classifier checks for
    static pair<unsigned char*, unsigned int> missing = {nullptr, 0};
    return missing;
  }
  return it->second;
}

void controller::updateResolution() {
  setShaderValue("SH_FXAA", "u_resolution",
                 vec2{static_cast<float>(getWidth()), static_cast<float>(getHeight())});
  setShaderValue("SH_OVERLAY", "u_resolution",
                 vec2{static_cast<float>(getWidth()), static_cast<float>(getHeight())});

  gfx.unload_texture(now_line_under);
  now_line_under = gfx.load_texture(1, getHeight(), nullptr);
  setShaderTexture("SH_OVERLAY", "texture1", now_line_under);
}

shaderData& controller::getShaderData(const string& shaderIdentifier) {
  auto it = shaderMap.find(shaderIdentifier);
  if (it == shaderMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded shader w/ identifier: " + shaderIdentifier);
    // exit(1);
  }
  return it->second;
}

void controller::unloadData() {
  video.close();
  atlas.unload();
  for (auto& image : imageMap) {
    gfx.unload_texture(image.second);
  }
  for (auto& shaderData : shaderMap) {
    shaderData.second.unloadData();
  }
  image.unloadData();

  voronoi.unloadData();
  shadow.unload();
  gfx.unload_target(framebuffer);
  gfx.unload_texture(now_line_under);
  gfx.unload();

  window.close();
}

ACTION
controller::process(ACTION action) {
  // if needed, clear buffer first
  pendingActionValue = -1;
  if (isKeyPressed(SDL_SCANCODE_ESCAPE)) {
    buffer.clear();
  }

  // do not overwrite pending event
  if (action != ACTION::NONE) {
    return action;
  }

  // process key buffer
  auto buf_action = buffer.process();
  if (buf_action != ACTION::NONE) {
    if (buf_action == ACTION::NAV_SET_MEASURE || buf_action == ACTION::NAV_PREV_MEASURE ||
        buf_action == ACTION::NAV_NEXT_MEASURE || buf_action == ACTION::CHANGE_MODE) {
      pendingActionValue = buffer.get_pending();
    }
    return buf_action;
  }

  // setup so that the last key in sequence
  // must be pressed last to prevent repeat inputs
  if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
    // open [file, image]
    if (isKeyPressed(SDL_SCANCODE_O)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::OPEN_IMAGE;
      }
      return ACTION::OPEN;
    }
    // close [file, image]
    if (isKeyPressed(SDL_SCANCODE_W)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::CLOSE_IMAGE;
      }
      return ACTION::CLOSE;
    }
    // save [save, save as]
    if (isKeyPressed(SDL_SCANCODE_S)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::SAVE_AS;
      }
      return ACTION::SAVE;
    }
    // reload
    if (isKeyPressed(SDL_SCANCODE_R)) {
      return ACTION::RELOAD;
    }
    if (isKeyPressed(SDL_SCANCODE_E)) {
      return ACTION::EXPORT_VIDEO;
    }
    if (isKeyPressed(SDL_SCANCODE_COMMA)) {
      return ACTION::PREFERENCES;
    }
    if (isKeyPressed(SDL_SCANCODE_SPACE)) {
      if (!buffer.entry_in_progress()) {
        return ACTION::LIVEPLAY;
      }
    }
    if (isKeyPressed(SDL_SCANCODE_I)) {
      return ACTION::INFO;
    }
    if (isKeyPressed(SDL_SCANCODE_F)) {
      return ACTION::FILE_INFO;
    }

    if (isKeyPressed(SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
                     SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9)) {
      return ACTION::CHANGE_MODE;
    }
  }

  if ((isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      window.get_wheel() != 0) {
    return ACTION::NAV_ZOOM_IMAGE;
  }
  if ((!isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      (isKeyPressed(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP) || window.get_wheel() != 0)) {
    if (window.get_wheel() != 0) {
      return ACTION::NAV_ZOOM_WHEEL;
    }
    pendingActionValue = isKeyDown(SDL_SCANCODE_LALT, SDL_SCANCODE_RALT);
    if (isKeyPressed(SDL_SCANCODE_DOWN)) {
      return ACTION::NAV_ZOOM_IN;
    }
    else {
      return ACTION::NAV_ZOOM_OUT;
    }
  }

  if (isKeyDown(SDL_SCANCODE_LEFT)) {
    if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
      return ACTION::NAV_PREV_FAST;
    }
    else if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
      return ACTION::NAV_PREV_MEASURE;
    }
    else {
      return ACTION::NAV_PREV;
    }
  }

  if (isKeyDown(SDL_SCANCODE_RIGHT)) {
    if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
      return ACTION::NAV_NEXT_FAST;
    }
    else if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
      return ACTION::NAV_NEXT_MEASURE;
    }
    else {
      return ACTION::NAV_NEXT;
    }
  }

  if (isKeyPressed(SDL_SCANCODE_SPACE)) {
    if (!buffer.entry_in_progress()) {
      return ACTION::NAV_SPACE;
    }
  }

  if (isKeyDown(SDL_SCANCODE_HOME)) {
    return ACTION::NAV_HOME;
  }
  if (isKeyDown(SDL_SCANCODE_END)) {
    return ACTION::NAV_END;
  }
  if (isKeyPressed(SDL_SCANCODE_TAB)) {
    return ACTION::PREFERENCES;
  }

  return ACTION::NONE;
}

void controller::beginFrame() { pushTextureMode("FB_BASE", &framebuffer); }

void controller::endFrame() {
  popTextureMode();
  gfx.present(framebuffer, getWidth(), getHeight());
  window.end_frame();
}

void controller::updateFrameBuffer() {
  gfx.unload_target(framebuffer);
  framebuffer = gfx.load_target(getWidth(), getHeight());
}

void controller::pushTextureMode(string rtex_id, render_target* rtex_ptr) {
  // stores the current render texture, ends the current mode, and then begins the next render texture mode
  // only ends the current mode if the stack size is NOT zero

  // logQ("call to pushTextureMode() at frame: " + to_string(getFrame()));

  if (!renderStack.empty()) {
    if (rtex_id == renderStack.top().first) {
      (renderStack.top().second.second)++;
      return;
    }
  }

  renderStack.emplace(make_pair(rtex_id, make_pair(rtex_ptr, 1)));

  gfx.begin_target(*renderStack.top().second.first);
}

void controller::popTextureMode() {
  // restores the previous render texture, only if stack size is non-zero

  // logQ("call to popTextureMode() at frame: " + to_string(getFrame()));

  if (renderStack.empty()) {
    // logW(LL_WARN, "attempt to pop render texture with empty render stack");
    return;
  }

  if (renderStack.top().second.second > 1) {
    renderStack.top().second.second--;
    return;
  }

  renderStack.pop();

  // if this was the last item popped off the stack, do nothing

  if (!renderStack.empty()) {
    gfx.begin_target(*renderStack.top().second.first);
  }
}

void controller::update(double zoom, double& nowLineX) {
  if (!programState) {
    return;
  }

  update_video();

  if (option.get(OPTION::FRAME_SAVE) && !getLiveState()) {
    if (is_playing() && !video.is_recording()) {
      string frame_name = "frame/" + std::filesystem::path(getFilePath()).stem().string() + "_" +
                          to_string(run_frame) + ".png";
      run_frame += 1;

      const vector<unsigned char> pixels = gfx.read_target(framebuffer);
      if (!save_png(frame_name, framebuffer.tex.width, framebuffer.tex.height, pixels)) {
        logW(LL_WARN, "unable to save frame:", frame_name);
      }
    }
  }

  frameCounter++;
  if (!livePlayState && is_playing() && !video.is_recording() && output.isPortOpen()) {
    fileOutput.allow();
  }
  else {
    fileOutput.disallow();
  }
  // always update to prevent notes playing at once
  if (timeOffset < ctr.getLastTime()) {
    fileOutput.updateOffset(timeOffset);
  }

  menu.updateMouse();
  menu.updateRenderStatus();
  updateKeyState();
  updateDimension(nowLineX);
  curMeasure = findCurrentMeasure(timeOffset);

  particle.update(zoom);

  if (is_playing()) {
    runTime += window.get_frame_time();
    pauseTime = 0;
  }
  else {
    runTime = 0;
    pauseTime += window.get_frame_time();
  }

  // a minimized window reports no width, so the last real one is kept
  if (lastWidth != getWidth() && getWidth() > 0) {
    lastWidth = getWidth();
  }

  updateDroppedFiles();
  update_time_step();
  update_idle();
}

void controller::update_time_step() {
  const bool saving = option.get(OPTION::FRAME_SAVE) && !livePlayState;
  window.set_fixed_step(video.is_recording() || saving ? 1.0 / video_export::fps : 0);
}

void controller::update_idle() {
  // hovering and the last effects of a pause need some more frames
  constexpr double settle_s = 1;
  const bool bars_shown = fft.take_shown();
  const bool effects = bars_shown || (option.get(OPTION::PARTICLE) && particle.has_particles());
  window.set_idle(!run && !livePlayState && !video.is_recording() && option.get(OPTION::LIMIT_FPS) &&
                  !effects && pauseTime > settle_s && window.get_time_since_input() > settle_s);
}

bool controller::start_video(const string& path) {
  if (livePlayState || getFileType() == FILE_NONE ||
      !video.start(path, framebuffer.tex.width, framebuffer.tex.height)) {
    return false;
  }
  menu.hide();
  dialog.clear_status();
  buffer.clear();
  window.lock_input(true);
  window.limit_fps(false);

  if (timeOffset >= getLastTime()) {
    timeOffset = 0;
  }
  video_start = timeOffset;
  run = true;
  update_time_step();
  return true;
}

void controller::update_video() {
  if (video.is_recording()) {
    video.add_frame(framebuffer);
    if (!run || video.has_failed()) {
      video.finish();
    }
    if (!video.is_recording()) {
      stop_video();
    }
    else if (frameCounter % video_export::fps == 0) {
      const int percent = 100 * (timeOffset - video_start) / (getLastTime() - video_start);
      window.set_title(window_title + " -- exporting video, " + to_string(percent) + "% (Esc to stop)");
    }
  }
  video.update();
}

void controller::stop_video() {
  run = false;
  window.lock_input(false);
  window.limit_fps(option.get(OPTION::LIMIT_FPS));
  window.set_title(window_title);
}

void controller::updateFPSCap(bool state) { window.limit_fps(!state); }

void controller::updateKeyState() {
  if (window.should_close()) {
    setCloseFlag();
  }
}

void controller::updateDimension(double& nowLineX) {
  if (window.is_resized()) {
    updateResolution();
    updateFrameBuffer();
    shadow.update();

    // keep the now line at the same fraction of the width, if both widths are known
    if (lastWidth > 0 && getWidth() > 0) {
      nowLineX = getWidth() * nowLineX / lastWidth;
    }

    if (livePlayState) {
      ctr.input.noteStream.sheetData.findSheetPages();
    }
    else {
      file.sheetData.findSheetPages();
    }
  }
}

void controller::updateFiles(const string& path) {
  string ext = getExtension(path);
  if (isValidExtension(ext, PATH_DATA)) {
    if (!open_file.pending()) {
      open_file.setPending(path);
    }
  }
  else if (isValidExtension(ext, PATH_IMAGE)) {
    if (!open_image.pending()) {
      open_image.setPending(path);
    }
  }
  else {
    logW(LL_WARN, "invalid path:", path);
  }
}

void controller::updateDroppedFiles() {
  const vector<string> files = window.take_dropped();
  constexpr unsigned int dropLimit = 2;

  if (files.size() > dropLimit) {
    logW(LL_WARN, "excess files dropped - max:", dropLimit);
  }
  for (unsigned int idx = 0; idx < files.size() && idx < dropLimit; ++idx) {
    updateFiles(files[idx]);
  }
}

void controller::toggleLivePlay() {
  if (setTrackOn.size() < 1 || option.get(OPTION::TRACK_DIVISION_LIVE)) {
    getColorScheme(2, setTrackOn, setTrackOff);
  }
  if (!livePlayState) {  // since not set yet
    livePlayOffset = 0;
    notes = &input.noteStream.notes;

    //// warmup classifier model if needed
    input.initClassifier();
  }
  else {
    // when turning off live input, revert to previously loaded file info
    // also, disable and clear the live input event queue
    input.resetInput();
    notes = &file.notes;
  }
  fft.reset();
  // ensure sufficient track colors
  if (file.getTrackCount() > 0) {
    getColorScheme(getTrackCount(), setTrackOn, setTrackOff, file.trackHeightMap);
  }
  livePlayState = !livePlayState;
  if (!livePlayState && sheet_stale) {
    rebuild_sheet();
  }
}

void controller::criticalSection(bool enter) {
  // if something blocks main thread for too long
  // this function notifies other threads that
  // the main thread is currently unresponsive
  // enter: true  -> prepare to enter blocking section
  // enter: false -> exit blocking section, return to normal
  if (enter) {
    run = false;
    if (getLiveState()) {
      input.pauseInput();
    }
    else {
      fileOutput.disallow(true);
    }
  }
  else {
    if (getLiveState()) {
      input.resumeInput();
    }
    else {
      fileOutput.allow();
    }
  }
}

void controller::optimizeBGColor(bool invert) {
  // invert exists only for when a option switch is pending, but not yet done
  bgColor2 =
      (invert ^ static_cast<bool>(option.get(OPTION::DYNAMIC_LABEL))) ? maximizeDeltaE(bgColor) : bgLight;
}

vector<colorRGB>& controller::findColorSet(int colorMode, bool on) {
  switch (colorMode) {
    case COLOR_PART:
      return (on ? setTrackOn : setTrackOff);
      break;
    case COLOR_VELOCITY:
      return (on ? setVelocityOn : setVelocityOff);
      break;
    case COLOR_TONIC:
      return (on ? setTonicOn : setTonicOff);
      break;
    default:
      return setTrackOn;
  }
}

vector<string> controller::generateMenuLabels(const menuContentType& contentType) {
  switch (contentType) {
    case CONTENT_FILE:
      return text.getStringSet("FILE_MENU_FILE", "FILE_MENU_OPEN_FILE", "FILE_MENU_OPEN_IMAGE",
                               "FILE_MENU_SAVE", "FILE_MENU_SAVE_AS", "FILE_MENU_EXPORT_VIDEO",
                               "FILE_MENU_CLOSE_FILE", "FILE_MENU_CLOSE_IMAGE", "FILE_MENU_RELOAD",
                               "FILE_MENU_EXIT");
    case CONTENT_EDIT:
      return text.getStringSet("EDIT_MENU_EDIT", "EDIT_MENU_ENABLE_SHEET_MUSIC", "EDIT_MENU_PREFERENCES");
    case CONTENT_VIEW:
      return text.getStringSet("VIEW_MENU_VIEW", "VIEW_MENU_DISPLAY_MODE", "VIEW_MENU_SHOW_SONG_TIME",
                               "VIEW_MENU_SHOW_KEY_SIGNATURE", "VIEW_MENU_SHOW_TEMPO",
                               "VIEW_MENU_HIDE_NOW_LINE", "VIEW_MENU_HIDE_MEASURE_LINE",
                               "VIEW_MENU_HIDE_MEASURE_NUMBER", "VIEW_MENU_HIDE_BACKGROUND",
                               "VIEW_MENU_HIDE_FPS");
    case CONTENT_DISPLAY:
      return text.getStringSet("DISPLAY_MENU_DEFAULT", "DISPLAY_MENU_LINE", "DISPLAY_MENU_PULSE",
                               "DISPLAY_MENU_BALL", "DISPLAY_MENU_FFT", "DISPLAY_MENU_VORONOI",
                               "DISPLAY_MENU_LOOP");
    case CONTENT_SONG:
      return text.getStringSet("SONG_MENU_RELATIVE", "SONG_MENU_ABSOLUTE");
    case CONTENT_MIDI:
      return text.getStringSet("MIDI_MENU_MIDI", "MIDI_MENU_INPUT", "MIDI_MENU_OUTPUT",
                               "MIDI_MENU_ENABLE_LIVE_PLAY");
    case CONTENT_INPUT:
      return {""};
    case CONTENT_OUTPUT:
      return {""};
    case CONTENT_COLOR:
      return text.getStringSet("COLOR_MENU_COLOR", "COLOR_MENU_COLOR_BY", "COLOR_MENU_COLOR_SCHEME",
                               "COLOR_MENU_SWAP_COLORS", "COLOR_MENU_CYCLE_COLORS",
                               "COLOR_MENU_INVERT_COLOR_SCHEME");
    case CONTENT_SCHEME:
      return text.getStringSet("SCHEME_MENU_PART", "SCHEME_MENU_VELOCITY", "SCHEME_MENU_TONIC");
    case CONTENT_INFO:
      return text.getStringSet("INFO_MENU_INFO", "INFO_MENU_PROGRAM_INFO", "INFO_MENU_FILE_INFO",
                               "INFO_MENU_HELP");
    case CONTENT_PALETTE:
      return text.getStringSet("PALETTE_MENU_DEFAULT", "PALETTE_MENU_FROM_BACKGROUND");
    case CONTENT_RIGHT:
      return text.getStringSet("RIGHT_MENU_INFO", "RIGHT_MENU_CHANGE_PART_COLOR", "RIGHT_MENU_SET_TONIC");
    case CONTENT_COLORSELECT:
      return text.getStringSet("COLORSELECT_COLOR_SELECT");
    default:
      logW(LL_WARN, "invalid menu label type -", contentType);
      return {};
  }
}

fileType controller::getFileType() const {
  if (getLiveState()) {
    return FILE_NONE;
  }
  return fType;
}
string controller::getFilePath() const {
  if (getLiveState()) {
    return "";
  }
  return fPath.substr(fPath.find_last_of("/\\") + 1);
}
string controller::getFileFullPath() const {
  if (getLiveState()) {
    return "";
  }
  return fPath;
}

midi& controller::getStream() {
  if (livePlayState) {
    return input.noteStream;
  }
  return file;
}

vector<note>& controller::getNotes() {
  if (livePlayState) {
    return input.noteStream.notes;
  }
  return file.notes;
}

int controller::getTrackCount() {
  if (livePlayState) {
    return option.get(OPTION::TRACK_DIVISION_LIVE) ? 2 : 1;
  }
  return file.getTrackCount();
}

int controller::getNoteCount() {
  if (livePlayState) {
    return input.getNoteCount();
  }
  return file.getNoteCount();
}

double controller::getLastTime() {
  if (livePlayState) {
    return 0;
  }
  return file.getLastTime();
}

int controller::getTempo(double offset) const {
  if (livePlayState) {
    return DEFAULT_TEMPO;
  }
  else {
    return file.getTempo(offset);
  }
}

int controller::getMinTickLen() const {
  if (livePlayState) {
    return DEFAULT_TPQ;
  }
  else {
    return file.getMinTickLen();
  }
}

int controller::getCurrentMeasure() const { return curMeasure; }

int controller::findCurrentMeasure(double pos) const {
  if (livePlayState) {
    return ctr.input.noteStream.findMeasure(pos);
  }
  else {
    return file.findMeasure(pos);
  }
}

int controller::getMeasureCount() const {
  if (livePlayState) {
    return ctr.input.noteStream.measureMap.size();
  }
  else {
    return file.measureMap.size();
  }
}

string controller::getNoteLabel(int index) {
  string key_label = ctr.getKeySigLabel(getNotes()[index].x);

  // terrible but it works
  bool is_flat = key_label[0] == 'b';

  return getNoteInfo(getNotes()[index].track, getNotes()[index].y - MIN_NOTE_IDX, is_flat);
}

string controller::getTempoLabel(double offset) const {
  if (livePlayState) {
    if (ctr.input.noteStream.measureMap.size() == 0) {
      return "";
    }
  }
  else {
    if (file.measureMap.size() == 0) {
      return "";
    }
  }

  return to_string(getTempo(offset)) + " BPM";
}

string controller::getKeySigLabel(double offset) const {
  if (livePlayState) {
    return ctr.input.findKeySigLabel();
  }

  if (file.measureMap.size() == 0) {
    return "";
  }

  // int KSOffset =
  // file.measureMap[findCurrentMeasure(offset)-1].currentKey.getIndex();
  // logQ("the current measure", findCurrentMeasure(offset), "has key signature
  // offset", KSOffset);
  // the start of the song counts as the first measure
  return file.measureMap[std::max(1, findCurrentMeasure(offset)) - 1].currentKey.getLabel();
}

void controller::rebuild_sheet() {
  // live measures pick up a new grid as they are rebuilt, while a file is laid out again at once or after live play
  sheet_stale = livePlayState;
  if (livePlayState || file.measureMap.empty()) {
    return;
  }
  file.sheetData.reset();
  file.sheetData.link_ties(file);
  for (auto& measure : file.measureMap) {
    file.sheetData.disectMeasure(measure);
  }
  file.sheetData.findSheetPages();
}

void controller::clear() {
  midiData.clear();
  file.clear();
  runTime = 0;
  pauseTime = 0;
  bgColor = colorRGB(0, 0, 0);
  fType = FILE_NONE;
  fPath = "";
  fileOutput.disallow(true);
  fft.reset();
}

void controller::load(string path, bool& nowLine, bool& showFPS, bool& showImage, bool& showKey,
                      bool& showTempo, bool& measureLine, bool& measureNumber, int& colorMode,
                      int& displayMode, int& songTimeType, int& tonicOffset, double& zoomLevel) {
  if (!isValidPath(path, PATH_DATA)) {
    logW(LL_WARN, "invalid path:", path);
    return;
  }

  auto start = std::chrono::high_resolution_clock::now();

  if (isValidPath(path, PATH_MKI)) {
    logW(LL_INFO, "load MKI:", path);
    // open input file
    ifstream input(path, std::ifstream::in | std::ios::binary);
    input.imbue(std::locale::classic());

    if (!input) {
      logW(LL_WARN, "unable to load MKI: ", path);
      return;
    }

    std::filesystem::path p{path};
    int file_size = std::filesystem::file_size(p);

    char byteBuf = 0;
    int byteCtr = 0;

    auto readByte = [&]() {
      byteCtr++;
      if (!input.eof()) {
        input.read(&byteBuf, 1);
        return true;
      }
      logW(LL_WARN, "invalid MKI file @ byte", byteCtr);
      return false;
    };

    auto readUntil = [&](int limit) {
      while (byteCtr <= limit) {
        readByte();
      }
    };
    // auto debugByte = [&]() {
    // #ifndef NODEBUG
    // std::bitset<8> binRep(byteBuf);
    // logQ(binRep);
    // #endif
    //};

    // #define readByte(); if(!readByte()) { return; }

    // 0x00
    readByte();
    int mki_major = static_cast<int>((byteBuf >> 4) & 0b00001111);
    char mki_minor = 96 + static_cast<char>(byteBuf & 0b00001111);
    string mki_ver_string = to_string(mki_major) + mki_minor;
    logW(LL_INFO, "MKI v" + mki_ver_string);

    // 0x01
    readByte();

    nowLine = byteBuf & (1 << 7);
    showFPS = byteBuf & (1 << 6);
    showImage = byteBuf & (1 << 5);
    renderSheet = byteBuf & (1 << 4);
    measureLine = byteBuf & (1 << 3);
    measureNumber = byteBuf & (1 << 2);

    bool imageExists = byteBuf & (1 << 1);

    showKey = byteBuf & (1 << 0);

    // 0x02:[7:7] - tempo display
    // 0x02:[6:0] - reserved
    readByte();
    showTempo = byteBuf & (1 << 7);

    // 0x03-0x09 - reserved
    readUntil(0x09);

    // 0x0A
    readByte();

    colorMode = (byteBuf >> 4) & 0xF;
    displayMode = byteBuf & 0xF;

    // 0x0B
    readByte();
    // debugByte();

    songTimeType = (byteBuf >> 4) & 0xF;
    tonicOffset = byteBuf & 0x0F;

    // 0x0C-0x0F - reserved
    readUntil(0x0F);

    // 0x10-0x2F - user preferences

    // 0x10:[7:7] - track division (live)
    // 0x10:[6:6] - track division (midi)
    // 0x10:[5:5] - set hand range
    // 0x10:[4:4] - set darken image
    // 0x10:[3:3] - set CIE function
    // 0x10:[2:2] - dynamic label
    // 0x10:[1:1] - particle
    // 0x10:[0:0] - scale velocity
    readByte();
    ctr.option.set(OPTION::TRACK_DIVISION_LIVE, (byteBuf >> 7) & 0x1);
    ctr.option.set(OPTION::TRACK_DIVISION_MIDI, (byteBuf >> 6) & 0x1);
    ctr.option.set(OPTION::SET_HAND_RANGE, (byteBuf >> 5) & 0x1);
    ctr.option.set(OPTION::SET_DARKEN_IMAGE, (byteBuf >> 4) & 0x1);
    ctr.option.set(OPTION::SET_CIE_FUNCTION, (byteBuf >> 3) & 0x1);
    ctr.option.set(OPTION::DYNAMIC_LABEL, (byteBuf >> 2) & 0x1);
    ctr.option.set(OPTION::PARTICLE, (byteBuf >> 1) & 0x1);
    ctr.option.set(OPTION::SCALE_VELOCITY, (byteBuf >> 0) & 0x1);

    // 0x11:[7:7] - shadow
    // 0x11:[6:6] - now line overlay blend mode
    // 0x11:[5:5] - use level control
    // 0x11:[4:4] - limit fps
    // 0x11:[3:3] - set quantization (live)
    // 0x11:[2:2] - set quantization (midi)
    // 0x11:[1:0] - reserved
    readByte();
    ctr.option.set(OPTION::SHADOW, (byteBuf >> 7) & 0x1);
    ctr.option.set(OPTION::NOW_LINE_USE_OVERLAY, (byteBuf >> 6) & 0x1);
    ctr.option.set(OPTION::USE_LEVEL_CONTROL, (byteBuf >> 5) & 0x1);
    ctr.option.set(OPTION::LIMIT_FPS, (byteBuf >> 4) & 0x1);
    ctr.option.set(OPTION::SET_QUANTIZE_LIVE, (byteBuf >> 3) & 0x1);
    ctr.option.set(OPTION::SET_QUANTIZE_MIDI, (byteBuf >> 2) & 0x1);

    // 0x12:[7:2] - hand range (6 bits)
    // 0x12:[1:0] - CIE function (2 bits)
    readByte();
    ctr.option.set(OPTION::HAND_RANGE, (byteBuf >> 2) & 0b00111111);
    ctr.option.set(OPTION::CIE_FUNCTION, (byteBuf >> 0) & 0b00000011);

    // 0x13:[7:0] - bw channel
    readByte();
    ctr.option.set(OPTION::DARKEN_IMAGE, static_cast<uint8_t>(byteBuf));
    // 0x14:[7:0] - r channel
    readByte();
    ctr.option.set(OPTION::LEVEL_CONTROL_R, static_cast<uint8_t>(byteBuf));
    // 0x15:[7:0] - g channel
    readByte();
    ctr.option.set(OPTION::LEVEL_CONTROL_G, static_cast<uint8_t>(byteBuf));
    // 0x16:[7:0] - b channel
    readByte();
    ctr.option.set(OPTION::LEVEL_CONTROL_B, static_cast<uint8_t>(byteBuf));

    // 0x17-0x18 - shadow angle
    char shadowAngleBuf[2] = {0};
    for (int i = 0; i < 2; ++i) {
      readByte();
      // debugByte();
      shadowAngleBuf[i] = byteBuf;
    }
    ctr.option.set(OPTION::SHADOW_ANGLE, *(reinterpret_cast<uint16_t*>(shadowAngleBuf)));

    // 0x19:[7:2] - shadow distance (6 bits)
    // 0x19:[1:0] - quantization (live), as a power of two in 64ths (2 bits)
    readByte();
    ctr.option.set(OPTION::SHADOW_DISTANCE, (byteBuf >> 2) & 0b00111111);
    ctr.option.set(OPTION::QUANTIZE_LIVE, 1 << (byteBuf & 0b00000011));

    // 0x1A:[7:2] - reserved
    // 0x1A:[1:0] - quantization (midi), as a power of two in 64ths (2 bits)
    readByte();
    ctr.option.set(OPTION::QUANTIZE_MIDI, 1 << (byteBuf & 0b00000011));

    // 0x1B-0x2F - reserved
    readUntil(0x2F);

    // 0x30-0x3F - reserved
    readUntil(0x3F);

    // 0x40-0x43 - zoom level (4 byte float), in pixels per 1 / ZOOM_TPS seconds
    char zoomBuf[4] = {0};
    for (int i = 0; i < 4; ++i) {
      readByte();
      // debugByte();
      zoomBuf[i] = byteBuf;
    }

    zoomLevel = *(reinterpret_cast<float*>(zoomBuf)) * (ZOOM_TPS / static_cast<double>(UNIT_TPS));
    // logQ("READ ZOOMLEVEL", zoomLevel);

    // logQ(zoomLevel);

    // position need not exceed 16 bits
    // 0x44-0x45 - image position (x)
    // 0x46-0x47 - image position (y)
    // 0x48-0x4B - scale
    // 0x4C-0x4F - default scale
    // 0x50-0x53 - mean value
    // 0x54-0x57 - color count

    // if no image exists, all values are left zero

    int16_t i_posx = 0;
    int16_t i_posy = 0;
    float i_scale = 0;
    float i_def_scale = 0;
    float i_mean_v = 0;
    int i_num_col = 0;

    if (imageExists) {
      // 0x44-0x45 - image position (x)
      char imageBuf[2] = {0};
      for (int i = 0; i < 2; ++i) {
        readByte();
        // debugByte();
        imageBuf[i] = byteBuf;
      }
      i_posx = *(reinterpret_cast<uint16_t*>(imageBuf));

      // 0x46-0x47 - image position (y)
      // char imageBuf[4] = {0};
      for (int i = 0; i < 2; ++i) {
        readByte();
        // debugByte();
        imageBuf[i] = byteBuf;
      }
      i_posy = *(reinterpret_cast<uint16_t*>(imageBuf));

      // 0x48-0x4B - scale
      char imageBuf2[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageBuf2[i] = byteBuf;
      }
      i_scale = *(reinterpret_cast<float*>(imageBuf2));

      // 0x4C-0x4F - default scale
      // char imageBuf2[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageBuf2[i] = byteBuf;
      }
      i_def_scale = *(reinterpret_cast<float*>(imageBuf2));

      // 0x50-0x53 - mean value
      // char imageBuf2[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageBuf2[i] = byteBuf;
      }
      i_mean_v = *(reinterpret_cast<float*>(imageBuf2));

      // 0x54-0x57 - color count
      // char imageBuf2[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageBuf2[i] = byteBuf;
      }
      i_num_col = *(reinterpret_cast<uint32_t*>(imageBuf2));
    }
    else {
      // ignore image metadata block otherwise
      for (auto i = 0; i < imageBlockSize; ++i) {
        readByte();
      }
    }

    auto readRGB = [&]() {
      readByte();
      uint8_t r = *reinterpret_cast<uint8_t*>(&byteBuf);
      readByte();
      uint8_t g = *reinterpret_cast<uint8_t*>(&byteBuf);
      readByte();
      uint8_t b = *reinterpret_cast<uint8_t*>(&byteBuf);

      colorRGB col(r, g, b);

      return col;
    };

    // 0x58-0x7B - tonic (on) colors
    // 0x7C-0x9F - tonic (off) colors
    for (auto& col : setTonicOn) {
      col = readRGB();
    }
    for (auto& col : setTonicOff) {
      col = readRGB();
    }

    // 0xA0-0x21F  velocity (on) colors
    // 0x220-0x39F velocity (off) colors
    for (auto& col : setVelocityOn) {
      col = readRGB();
    }
    for (auto& col : setVelocityOff) {
      col = readRGB();
    }

    // 0x3A0-0x3A2 - background color
    bgColor = readRGB();
    // logQ("READ COLOR", bgColor);

    // 0x3A3-0x3A6 - track size marker (n)
    char trackSizeBuf[4] = {0};
    for (int i = 0; i < 4; ++i) {
      readByte();
      // debugByte();
      trackSizeBuf[i] = byteBuf;
    }

    int trackSetSize = *(reinterpret_cast<int*>(&trackSizeBuf));

    if (trackSetSize > (1 << 15)) {
      logW(LL_WARN, "file parameters exceed limits");
      logW(LL_WARN, trackSetSize);
      return;
    }

    setTrackOn.resize(trackSetSize);
    setTrackOff.resize(trackSetSize);

    // 0x3A7-0x3A7+(n*3)       track (on) colors
    // 0x3A7+(n*3)-0x3A7+(n*6) track (off) colors
    for (auto i = 0; i < trackSetSize; ++i) {
      setTrackOn[i] = readRGB();
    }
    for (auto i = 0; i < trackSetSize; ++i) {
      setTrackOff[i] = readRGB();
    }

    // HERE IS MIDI STREAM DATA

    // next 4 bytes is midi size
    char midiSizeBuf[4] = {0};
    for (int i = 0; i < 4; ++i) {
      readByte();
      // debugByte();
      midiSizeBuf[i] = byteBuf;
    }

    int midiSize = *reinterpret_cast<int*>(midiSizeBuf);
    // logQ("MIDI size is:", midiSize);
    if (midiSize > file_size - byteCtr) {
      logW(LL_WARN, "corrupted MKI file - embedded midi size (" + to_string(midiSize) + ")",
           "is larger than remaining file size (" + to_string(file_size - byteCtr) + ")");
      clear();
      return;
    }

    for (auto i = 0; i < midiSize; ++i) {
      readByte();
      midiData.write(&byteBuf, sizeof(byteBuf));
    }

    file.load(midiData);

    // HERE IS IMAGE STREAM DATA (if exists)

    if (imageExists) {
      // next 4 bytes is image format
      char imageFormatBuf[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageFormatBuf[i] = byteBuf;
      }

      // error handling of image format handled in loader function
      int imageFormat = *reinterpret_cast<int*>(&imageFormatBuf);
      // logQ("READ IMGFORMAT", imageFormat);

      // next 4 bytes is image size
      char imageSizeBuf[4] = {0};
      for (int i = 0; i < 4; ++i) {
        readByte();
        // debugByte();
        imageSizeBuf[i] = byteBuf;
      }

      int imageSize = *reinterpret_cast<int*>(&imageSizeBuf);
      if (imageSize > file_size - byteCtr) {
        logW(LL_WARN, "corrupted MKI file - embedded image size (" + to_string(imageSize) + ")",
             "is larger than remaining file size (" + to_string(file_size - byteCtr) + ")");
        clear();
        return;
      }

      stringstream imageData;

      for (auto i = 0; i < imageSize; ++i) {
        readByte();
        imageData.write(&byteBuf, sizeof(byteBuf));
      }

      // logQ(imageData.str());
      //  finally load the image
      image.load(imageData, imageFormat);

      // set the image parameters after loading
      image.position.x = i_posx;
      image.position.y = i_posy;
      image.scale = i_scale;
      image.defaultScale = i_def_scale;
      image.meanV = i_mean_v;
      image.numColors = i_num_col;
    }

    // update background-dependent values
    setShaderValue("SH_VORONOI", "bg_color", bgColor);
    optimizeBGColor();

    // last, set MKI loaded flag
    fType = FILE_MKI;
  }
  else {
    logW(LL_INFO, "load MIDI:", path);

    file.load(path, midiData);

    getColorScheme(KEY_COUNT, setVelocityOn, setVelocityOff);
    getColorScheme(TONIC_COUNT, setTonicOn, setTonicOff);
    getColorScheme(getTrackCount(), setTrackOn, setTrackOff, file.trackHeightMap);

    // last, set non-MKI loaded flag
    fType = FILE_MIDI;
  }

  fPath = path;
  fileOutput.load(file.message);
  fft.reset();
  particle.end_emission();

  debug_time(start, "load");
}

void controller::save(string path, bool nowLine, bool showFPS, bool showImage, bool showKey, bool showTempo,
                      bool measureLine, bool measureNumber, int colorMode, int displayMode, int songTimeType,
                      int tonicOffset, double zoomLevel) {
  // open output file
  ofstream output(path, std::ofstream::out | std::ofstream::trunc | std::ios::binary);
  output.imbue(std::locale::classic());

  logQ("save path:", path);

  if (!output) {
    logW(LL_WARN, "unable to save file to", path);
    return;
  }

  int byteCtr = 0;

  const uint8_t emptyByte = 0;

  auto writeByte = [&](auto data) {
    byteCtr += sizeof(data);

    output.write(reinterpret_cast<const char*>(&data), sizeof(data));
  };

  auto writeUntil = [&](int limit) {
    while (byteCtr <= limit) {
      writeByte(emptyByte);
    }
  };

  // 0x00:[7:4] - MKI_VER_MAJOR
  // 0x00:[3:0] - MKI_VER_MINOR

  uint8_t byte0 = 0;
  byte0 |= ((static_cast<uint8_t>(MKI_VER_MAJOR) & 0b00001111) << 4);
  byte0 |= (static_cast<uint8_t>(MKI_VER_MINOR) & 0b00001111);

  writeByte(byte0);

  // 0x01:[7:7] - now line
  // 0x01:[6:6] - fps display
  // 0x01:[5:5] - image display
  // 0x01:[4:4] - sheet music display
  // 0x01:[3:3] - measure line display
  // 0x01:[2:2] - measure number display
  // 0x01:[1:1] - image existence
  // 0x01:[0:0] - show key signature
  uint8_t byte1 = 0;
  byte1 |= (nowLine << 7);
  byte1 |= (showFPS << 6);
  byte1 |= (showImage << 5);
  byte1 |= (renderSheet << 4);
  byte1 |= (measureLine << 3);
  byte1 |= (measureNumber << 2);
  byte1 |= (image.exists() << 1);
  byte1 |= (showKey << 0);

  // logQ(byte0);
  writeByte(byte1);

  // 0x02:[7:7] - tempo display
  // 0x02:[6:0] - reserved
  uint8_t byte2 = 0;
  byte2 |= (showTempo << 7);
  writeByte(byte2);

  // 0x03-0x09 - reserved
  writeUntil(0x09);

  // 0x0A:[7:4] - scheme color type
  // 0x0A:[3:0] - display type
  uint8_t byte10 = 0;

  byte10 |= (static_cast<uint8_t>(colorMode) << 4);
  byte10 |= (static_cast<uint8_t>(displayMode) & 0xF);

  writeByte(byte10);

  // 0x0B:[7:4] - song time display type
  // 0x0B:[3:0] - tonic offset
  uint8_t byte11 = 0;

  byte11 |= (static_cast<uint8_t>(songTimeType) << 4);
  byte11 |= (static_cast<uint8_t>(tonicOffset) & 0xF);

  writeByte(byte11);

  // 0x0C-0x0F - reserved
  writeUntil(0x0F);

  // 0x10-0x2F - user preferences
  //
  // 0x10:[7:7] - track division (live)
  // 0x10:[6:6] - track division (midi)
  // 0x10:[5:5] - set hand range
  // 0x10:[4:4] - set darken image
  // 0x10:[3:3] - set CIE function
  // 0x10:[2:2] - dynamic label
  // 0x10:[1:1] - particle
  // 0x10:[0:0] - scale velocity
  uint8_t pref1 = 0;
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::TRACK_DIVISION_LIVE)) << 7);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::TRACK_DIVISION_MIDI)) << 6);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_HAND_RANGE)) << 5);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_DARKEN_IMAGE)) << 4);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_CIE_FUNCTION)) << 3);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::DYNAMIC_LABEL)) << 2);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::PARTICLE)) << 1);
  pref1 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SCALE_VELOCITY)) << 0);

  writeByte(pref1);

  // 0x11:[7:7] - shadow
  // 0x11:[6:6] - now line overlay blend mode
  // 0x11:[5:5] - use level control
  // 0x11:[4:4] - limit fps
  // 0x11:[3:3] - set quantization (live)
  // 0x11:[2:2] - set quantization (midi)
  // 0x11:[1:0] - reserved
  uint8_t pref2 = 0;
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SHADOW)) << 7);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::NOW_LINE_USE_OVERLAY)) << 6);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::USE_LEVEL_CONTROL)) << 5);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::LIMIT_FPS)) << 4);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_QUANTIZE_LIVE)) << 3);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_QUANTIZE_MIDI)) << 2);

  writeByte(pref2);

  // 0x12:[7:2] - hand range (6 bits)
  // 0x12:[1:0] - CIE function (2 bits)
  uint8_t pref3 = 0;
  pref3 |= (static_cast<uint8_t>(ctr.option.get(OPTION::HAND_RANGE)) << 2);
  pref3 |= (static_cast<uint8_t>(ctr.option.get(OPTION::CIE_FUNCTION)) << 0);

  writeByte(pref3);

  // 0x13:[7:0] - bw channel
  // 0x14:[7:0] - r channel
  // 0x15:[7:0] - g channel
  // 0x16:[7:0] - b channel
  writeByte(static_cast<uint8_t>(ctr.option.get(OPTION::DARKEN_IMAGE)));
  writeByte(static_cast<uint8_t>(ctr.option.get(OPTION::LEVEL_CONTROL_R)));
  writeByte(static_cast<uint8_t>(ctr.option.get(OPTION::LEVEL_CONTROL_G)));
  writeByte(static_cast<uint8_t>(ctr.option.get(OPTION::LEVEL_CONTROL_B)));

  // 0x17-0x18 - shadow angle
  writeByte(static_cast<uint16_t>(ctr.option.get(OPTION::SHADOW_ANGLE)));

  // 0x19:[7:2] - shadow distance (6 bits)
  // 0x19:[1:0] - quantization (live), as a power of two in 64ths (2 bits)
  uint8_t pref4 = 0;
  pref4 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SHADOW_DISTANCE)) << 2);
  pref4 |= static_cast<uint8_t>(std::countr_zero(static_cast<unsigned>(ctr.option.get(OPTION::QUANTIZE_LIVE))) & 0b11);

  writeByte(pref4);

  // 0x1A:[7:2] - reserved
  // 0x1A:[1:0] - quantization (midi), as a power of two in 64ths (2 bits)
  writeByte(
      static_cast<uint8_t>(std::countr_zero(static_cast<unsigned>(ctr.option.get(OPTION::QUANTIZE_MIDI))) & 0b11));

  // 0x1B-0x2F - reserved
  writeUntil(0x2F);

  // 0x30-0x3F - reserved
  writeUntil(0x3F);

  // 0x40-0x43 - zoom level (4 byte float), in pixels per 1 / ZOOM_TPS seconds
  float zlf = static_cast<float>(zoomLevel * (UNIT_TPS / static_cast<double>(ZOOM_TPS)));
  // logQ(static_cast<float>(zoomLevel));
  writeByte(zlf);

  // position need not exceed 16 bits
  // 0x44-0x45 - image position (x)
  // 0x46-0x47 - image position (y)
  // 0x48-0x4B - scale
  // 0x4C-0x4F - default scale
  // 0x50-0x53 - mean value
  // 0x54-0x57 - color count

  // if no image exists, all values are left zero

  if (image.exists()) {
    int16_t x = static_cast<int16_t>(image.position.x);
    int16_t y = static_cast<int16_t>(image.position.y);
    writeByte(x);
    writeByte(y);

    float i_scale = image.scale;
    float i_defaultScale = image.defaultScale;
    float i_meanV = image.meanV;

    writeByte(i_scale);
    writeByte(i_defaultScale);
    writeByte(i_meanV);
    writeByte(image.numColors);
  }
  else {
    // needed to maintain file block formatting
    for (int i = 0; i < imageBlockSize; ++i) {
      writeByte(emptyByte);
    }
  }

  // colorRGB has 3 bytes per object
  // track order (on, off):
  // tonic(12)            -> 72    bytes of tonic color data
  // velocity(128)        -> 768   bytes of velocity color data
  // track(variable)      -> n*3*2 bytes of track color data

  auto writeRGB = [&](colorRGB col) {
    uint8_t r = round(col.r);
    uint8_t g = round(col.g);
    uint8_t b = round(col.b);

    // all items are uint8_t
    writeByte(r);
    writeByte(g);
    writeByte(b);
  };

  // 0x58-0x7B - tonic (on) colors
  // 0x7C-0x9F - tonic (off) colors
  for (auto col : setTonicOn) {
    writeRGB(col);
  }
  for (auto col : setTonicOff) {
    writeRGB(col);
  }

  // 0xA0-0x21F  velocity (on) colors
  // 0x220-0x39F velocity (off) colors
  for (auto col : setVelocityOn) {
    writeRGB(col);
  }
  for (auto col : setVelocityOff) {
    writeRGB(col);
  }

  // 0x3A0-0x3A2 - background color
  writeRGB(bgColor);
  // logQ("WRITE COLOR", bgColor);

  // 0x3A3-0x3A6 - track size marker (n)
  // 0x3A7-0x3A7+(n*3)       track (on) colors
  // 0x3A7+(n*3)-0x3A7+(n*6) track (off) colors
  uint32_t trackSetSize = setTrackOn.size();
  // logQ("OUTN", trackSetSize);
  writeByte(trackSetSize);

  for (auto col : setTrackOn) {
    writeRGB(col);
  }
  for (auto col : setTrackOff) {
    writeRGB(col);
  }

  // logQ(midiData.str());

  // get size of midi data
  // midiData.seekg(0, std::ios::end);
  // uint32_t midiSize = midiData.tellg();
  // midiData.seekg(0, std::ios::beg);
  uint32_t midiSize = midiData.str().size();

  // logQ("midisize marker is", sizeof(midiSize), "bytes");
  output.write(reinterpret_cast<const char*>(&midiSize), sizeof(midiSize));
  // logQ("saved MIDI length is", midiSize, "bytes");
  output.write(midiData.str().c_str(), midiData.str().size());

  // in variable length regime, only write if the marker is set at 0x00[1:1]
  // here, no need to check marker, just check for existence of a loaded image
  if (image.exists()) {
    // first write image type (4bytes)
    output.write(reinterpret_cast<const char*>(&image.format), sizeof(image.format));

    // logQ("WRITE IMGFORMAT", image.format);

    // get size of image data
    // image.buf.seekg(0, std::ios::end);
    // uint32_t imageSize = image.buf.tellg();
    // image.buf.seekg(0, std::ios::beg);
    uint32_t imageSize = image.buf.str().size();

    // logQ("saved image length is", imageSize, "bytes");
    output.write(reinterpret_cast<const char*>(&imageSize), sizeof(imageSize));
    // logQ(imageSize);
    // streaming rdbuf() would leave the read position at the end, and a second save would write no image
    output.write(image.buf.str().c_str(), imageSize);

    // logQ(image.buf.str());
  }

  fType = FILE_MKI;
  fPath = path;
  logW(LL_INFO, "save MKI:", path);
}

void controller::setCloseFlag() {
  programState = false;
  fileOutput.terminate();
}

int controller::getRandRange(int a, int b) {
  if (a > b) {
    std::swap(a, b);
  }
  std::uniform_int_distribution<int> dist(a, b);
  // auto result = std::bind(dist, std::mt19937(gen));
  return dist(gen);
}

double controller::getRandClamp() {
  int sample = getRandRange(0, std::numeric_limits<int>::max());

  return static_cast<double>(sample) / std::numeric_limits<int>::max();
}
