#include "controller.h"

#include <stdlib.h>

#include <algorithm>
#include <bit>
#include <bitset>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <limits>
#include <random>

#include "build_target.h"
#include "define.h"
#include "gl.h"
#include "lerp.h"
#include "log.h"
#include "menuctr.h"
#include "palette.h"
#include "voronoi.h"
#include "wrap.h"

using std::make_pair;
using std::ofstream;
using std::stringstream;

controller::controller() {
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
  getColorScheme(live_track_count, other_track_on, other_track_off);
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

  setShaderValue("SH_LEVEL", "use_bw", 0);
  setShaderValue("SH_LEVEL", "use_rgb", 0);
  setShaderValue("SH_LEVEL", "thr_bw", 1.0f);
  setShaderValue("SH_LEVEL", "thr_r", 1.0f);
  setShaderValue("SH_LEVEL", "thr_g", 1.0f);
  setShaderValue("SH_LEVEL", "thr_b", 1.0f);

  updateResolution();
  particle.init();

  // a resize before the first frame scales the now line from this width
  lastWidth = getWidth();

  warning.init();
  return true;
}

void controller::initData(const vector<asset>& assetSet) {
  const char* default_vs = "";
  for (const auto& item : assetSet) {
    if (item.assetType == ASSET::SHADER && item.assetName == DEFAULT_SHADER) {
      default_vs = item.dataVS;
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
            window.set_icon(tmpImg.width, tmpImg.height, tmpImg.pixels.get());
          }

          // add to image map for future reference
          imageMap.insert(
              make_pair(item.assetName, gfx.load_texture(tmpImg.width, tmpImg.height, tmpImg.pixels.get())));
        }
      } break;

      case SHADER: {
        auto it = shaderMap.find(item.assetName);

        if (it == shaderMap.end()) {
          // asset not already loaded, so we should load it

          if (item.dataCS[0] != '\0' && !gl_has_compute()) {
            break;
          }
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
  gfx.unload_texture(now_row_under);
  now_row_under = gfx.load_texture(getWidth(), 1, nullptr);
  gfx.unload_texture(cells_under);
  cells_under = gfx.load_texture(getWidth(), getHeight(), nullptr);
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
  particle.unload();
  atlas.unload();
  for (auto& image : imageMap) {
    gfx.unload_texture(image.second);
  }
  for (auto& shaderData : shaderMap) {
    shaderData.second.unloadData();
  }
  image.unloadData();

  voronoi.unloadData();
  glow.unload();
  overview.unload();
  gfx.unload_target(note_layer);
  gfx.unload_target(sheet_layer);
  gfx.unload_target(framebuffer);
  gfx.unload_texture(now_line_under);
  gfx.unload_texture(now_row_under);
  gfx.unload_texture(cells_under);
  gfx.unload();

  window.close();
}

int controller::count_measure_steps(bool left) {
  constexpr double hold_delay = 0.15;
  // measures per second
  constexpr double start_speed = 40;
  constexpr double min_top_speed = 120;
  // seconds held until top speed
  constexpr double ramp_time = 1;
  // seconds to cross a long song at top speed
  constexpr double cross_time = 4;

  if (measure_hold < 0 || left != measure_hold_left ||
      isKeyPressed(left ? SDL_SCANCODE_LEFT : SDL_SCANCODE_RIGHT)) {
    measure_hold = 0;
    measure_hold_left = left;
    measure_carry = 0;
    return 1;
  }

  // a long stall doesn't make for a long step
  const double elapsed = std::min(window.get_frame_time(), 0.1);
  measure_hold += elapsed;
  if (measure_hold < hold_delay) {
    return 0;
  }
  const double top_speed = std::max(min_top_speed, getMeasureCount() / cross_time);
  const double ramp = std::min((measure_hold - hold_delay) / ramp_time, 1.0);
  const double speed = start_speed + (top_speed - start_speed) * ramp;
  measure_carry += speed * elapsed;
  const int steps = static_cast<int>(measure_carry);
  measure_carry -= steps;
  return steps;
}

ACTION
controller::process(ACTION action) {
  // if needed, clear buffer first
  pendingActionValue = -1;
  if (isKeyPressed(SDL_SCANCODE_ESCAPE)) {
    buffer.clear();
    dialog.close();
    menu.hide();
  }

  // do not overwrite pending event
  if (action != ACTION::NONE) {
    return action;
  }

  if (menu.process_keys()) {
    // earlier digits would mix with keys meant for the menu
    buffer.clear();
    return ACTION::NONE;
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
                     SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0)) {
      return ACTION::CHANGE_MODE;
    }
  }

  const bool wheel_free = window.get_wheel() != 0 && !dialog.hover() && !menu.mouseOnMenu();
  if ((isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      wheel_free) {
    return ACTION::NAV_ZOOM_IMAGE;
  }
  if ((!isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      ((isKeyPressed(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP) && !dialog.is_shown()) || wheel_free)) {
    if (wheel_free) {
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

  const bool left = isKeyDown(SDL_SCANCODE_LEFT);
  if ((left || isKeyDown(SDL_SCANCODE_RIGHT)) && !dialog.is_shown()) {
    if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
      measure_hold = -1;
      return left ? ACTION::NAV_PREV_FAST : ACTION::NAV_NEXT_FAST;
    }
    if (!isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
      measure_hold = -1;
      return left ? ACTION::NAV_PREV : ACTION::NAV_NEXT;
    }
    const int measures = count_measure_steps(left);
    if (measures > 0) {
      pendingActionValue = measures;
      return left ? ACTION::NAV_PREV_MEASURE : ACTION::NAV_NEXT_MEASURE;
    }
  }
  else {
    measure_hold = -1;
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
  if (isKeyPressed(SDL_SCANCODE_F11)) {
    return ACTION::FULLSCREEN;
  }

  return ACTION::NONE;
}

void controller::beginFrame() { pushTextureMode("FB_BASE", &framebuffer); }

void controller::endFrame() {
  popTextureMode();
  gfx.present(framebuffer, getWidth(), getHeight() - window.get_hidden_rows());
  window.end_frame();
}

void controller::updateFrameBuffer() {
  gfx.unload_target(framebuffer);
  framebuffer = gfx.load_target(getWidth(), getHeight());
  gfx.unload_target(note_layer);
  note_layer = gfx.load_smooth_target(getWidth(), getHeight());
  gfx.unload_target(sheet_layer);
  sheet_layer = gfx.load_target(getWidth(), 2 * menuHeight + sheetHeight);
  getStream().sheetData.drop_page();
  glow.update();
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

void controller::update(double& nowLineX) {
  if (!programState) {
    return;
  }

  update_video();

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

  constexpr double layout_s = 0.002;
  if (!livePlayState && !file.sheetData.is_laid_out(file)) {
    file.sheetData.lay_out_some(file, layout_s);
  }

  updateDroppedFiles();
  update_idle();
}

void controller::update_idle() {
  // hovering and the last effects of a pause need some more frames
  constexpr double settle_s = 1;
  const bool bars_shown = fft.take_shown();
  const bool effects = bars_shown || (option.get(OPTION::PARTICLE) && particle.has_particles());
  window.set_idle(!run && !livePlayState && !video.is_recording() && !image.is_loading() &&
                  file.sheetData.is_laid_out(file) && option.get(OPTION::LIMIT_FPS) && !effects &&
                  pauseTime > settle_s && window.get_time_since_input() > settle_s);
}

bool controller::start_video(const string& path) {
  image.finish_load();

  // in fullscreen, the menu bar moves off the screen so the video has the size of the display
  const bool hide_bar = window.is_fullscreen();
  // frames are read from the bottom up, which leaves out the menu bar
  const int video_height = hide_bar ? getHeight() : getHeight() - menuHeight;
  if (livePlayState || getFileType() == FILE_NONE || getLastTime() <= 0 ||
      !video.start(path, getWidth(), video_height, option.get(OPTION::GPU_ENCODER))) {
    return false;
  }
  if (hide_bar) {
    window.set_hidden_rows(menuHeight);
    resize_view();
  }
  menu.hide();
  dialog.clear_status();
  buffer.clear();
  window.lock_input(true);
  window.limit_fps(false);

  timeOffset = 0;
  reset_views();
  particle.clear();
  run = true;
  window.set_fixed_step(1.0 / video_export::fps);
  return true;
}

void controller::reset_views() {
  fft.reset();
  voronoi.reset();
  orbit.reset();
  tonnetz.reset();
  overview.reset();
  info.reset();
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
      const int percent = 100 * timeOffset / getLastTime();
      window.set_title(window_title + " -- exporting video, " + to_string(percent) + "% (Esc to stop)");
    }
  }
  video.update();
}

void controller::stop_video() {
  run = false;
  if (window.get_hidden_rows() != 0) {
    window.set_hidden_rows(0);
    resize_view();
  }
  window.lock_input(false);
  window.set_fixed_step(0);
  window.limit_fps(option.get(OPTION::LIMIT_FPS));
  window.set_title(window_title);
}

void controller::updateKeyState() {
  if (window.should_close()) {
    setCloseFlag();
  }
}

void controller::resize_view() {
  updateResolution();
  updateFrameBuffer();
}

void controller::updateDimension(double& nowLineX) {
  if (window.is_resized()) {
    resize_view();

    // keep the now line at the same fraction of the width, if both widths are known
    if (lastWidth > 0 && getWidth() > 0) {
      nowLineX = getWidth() * nowLineX / lastWidth;
    }

    if (livePlayState) {
      ctr.input.noteStream.sheetData.findSheetPages();
      sheet_stale = true;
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
  // each mode keeps its own track colors
  swap(setTrackOn, other_track_on);
  swap(setTrackOff, other_track_off);
  if (!livePlayState) {  // since not set yet
    livePlayOffset = 0;
    notes = &input.noteStream.notes;

    //// warmup classifier model if needed
    input.initClassifier();
    input.resumeInput();
  }
  else {
    // when turning off live input, revert to previously loaded file info
    // also, disable and clear the live input event queue
    input.resetInput();
    notes = &file.notes;
  }
  reset_views();
  livePlayState = !livePlayState;
  // both draw to the same layer
  getStream().sheetData.drop_page();
  if (!livePlayState && sheet_stale) {
    rebuild_sheet();
  }
}

int controller::count_track_colors() {
  return livePlayState ? live_track_count : std::max(1, file.getTrackCount());
}

void controller::reset_track_colors() {
  getColorScheme(count_track_colors(), setTrackOn, setTrackOff, getStream().trackHeightMap);
}

void controller::color_from_image(bool image_shown, const colorRGB& paper) {
  if (!image.exists()) {
    return;
  }

  // a level set by hand stays
  const bool darkened = option.get(OPTION::SET_DARKEN_IMAGE);
  const bool own_level = darkened && option.get(OPTION::DARKEN_IMAGE) != image_darken;
  const bool can_darken = image_shown && !own_level;

  colorRGB level(1, 1, 1);
  if (own_level) {
    const double darken = option.get(OPTION::DARKEN_IMAGE) / 255.0;
    level = {darken, darken, darken};
  }
  if (option.get(OPTION::USE_LEVEL_CONTROL)) {
    level.r *= option.get(OPTION::LEVEL_CONTROL_R) / 255.0;
    level.g *= option.get(OPTION::LEVEL_CONTROL_G) / 255.0;
    level.b *= option.get(OPTION::LEVEL_CONTROL_B) / 255.0;
  }

  vector<palette_background> background = {{paper, false}};
  if (image_shown) {
    background = image.find_background(paper, level);
  }
  image_palette palette(image.get_colors(), background, can_darken ? 0.7 : 1, count_track_colors());

  vector<colorRGB> track_on;
  vector<colorRGB> track_off;
  palette.make_colors(count_track_colors(), track_on, track_off);
  order_colors(track_on, getStream().trackHeightMap);
  order_colors(track_off, getStream().trackHeightMap);

  vector<colorRGB> tonic_on;
  vector<colorRGB> tonic_off;
  palette.make_colors(TONIC_COUNT, tonic_on, tonic_off);

  // from the softest to the loudest
  vector<colorRGB> end_on;
  vector<colorRGB> end_off;
  palette.make_colors(2, end_on, end_off);
  vector<colorRGB> velocity_on;
  vector<colorRGB> velocity_off;
  for (int i = 0; i < KEY_COUNT; i++) {
    const double ratio = static_cast<double>(i) / (KEY_COUNT - 1);
    velocity_on.push_back(colorLERP(end_on[0], end_on[1], ratio));
    velocity_off.push_back(colorLERP(end_off[0], end_off[1], ratio));
  }

  // the audio thread must not see a color set change size
  criticalSection(true);
  setTrackOn = track_on;
  setTrackOff = track_off;
  setTonicOn = tonic_on;
  setTonicOff = tonic_off;
  setVelocityOn = velocity_on;
  setVelocityOff = velocity_off;
  criticalSection(false);

  if (!can_darken) {
    return;
  }
  undo_image_darken();
  if (palette.get_brightness() < 1) {
    image_darken = lround(255 * palette.get_brightness());
    option.set(OPTION::DARKEN_IMAGE, image_darken);
    option.set(OPTION::SET_DARKEN_IMAGE, true);
  }
}

void controller::undo_image_darken() {
  if (option.get(OPTION::SET_DARKEN_IMAGE) && option.get(OPTION::DARKEN_IMAGE) == image_darken) {
    option.load(OPTION::SET_DARKEN_IMAGE, false);
    option.load(OPTION::DARKEN_IMAGE, 255);
  }
  image_darken = -1;
}

void controller::fill_track_colors() {
  const unsigned int count = count_track_colors();
  if (setTrackOn.size() >= count && setTrackOff.size() >= count) {
    return;
  }
  const vector<colorRGB> kept_on = setTrackOn;
  const vector<colorRGB> kept_off = setTrackOff;
  reset_track_colors();
  std::copy_n(kept_on.begin(), std::min(kept_on.size(), setTrackOn.size()), setTrackOn.begin());
  std::copy_n(kept_off.begin(), std::min(kept_off.size(), setTrackOff.size()), setTrackOff.begin());
}

void controller::divide_tracks() {
  if (file.has_single_track()) {
    reload_file();
  }
}

void controller::reload_file() {
  MidiFile midifile;
  if (file.measureMap.empty() || !read_midi(midiData, midifile)) {
    return;
  }
  const bool live = leave_live_view();
  file.load(midifile);
  fill_track_colors();
  return_to_live_view(live);
  reset_views();
  particle.clear();
}

bool controller::leave_live_view() {
  const bool live = livePlayState;
  if (live) {
    livePlayState = false;
    swap(setTrackOn, other_track_on);
    swap(setTrackOff, other_track_off);
  }
  return live;
}

void controller::return_to_live_view(bool live) {
  if (live) {
    livePlayState = true;
    swap(setTrackOn, other_track_on);
    swap(setTrackOff, other_track_off);
  }
  // whatever was loaded in between used the latest options
  sheet_stale = false;
}

void controller::show_error(const string& message) {
  logW(LL_WARN, message);
  // the message holds up the main loop
  run = false;
  fileOutput.disallow();
  window.show_error(message);
}

string controller::add_extension(const string& path, const string& extension) {
  const string full_path = path + "." + extension;
  std::error_code error;
  if (!std::filesystem::exists(full_path, error)) {
    return full_path;
  }
  // the dialog only asked about the path without the extension
  run = false;
  fileOutput.disallow();
  if (window.ask(full_path + " already exists.", "Replace")) {
    return full_path;
  }
  logW(LL_INFO, "kept", full_path);
  return "";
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

void controller::optimizeBGColor() {
  bgColor2 = option.get(OPTION::DYNAMIC_LABEL) ? maximizeDeltaE(bgColor) : bgLight;
}

double controller::find_glow(const colorRGB& background) const {
  // light can't be added to a light background
  return std::clamp(1 - 1.6 * get_brightness(background), 0.0, image.exists() ? 0.6 : 1.0);
}

colorRGB controller::get_cell_color() const { return bgColor == bgDark ? bgColor2 : bgColor; }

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
      return text.getStringSet("EDIT_MENU_EDIT", "EDIT_MENU_DISABLE_SHEET_MUSIC", "EDIT_MENU_PREFERENCES");
    case CONTENT_VIEW:
      return text.getStringSet(
          "VIEW_MENU_VIEW", "VIEW_MENU_DISPLAY_MODE", "VIEW_MENU_ORIENTATION", "VIEW_MENU_HIDE_SONG_TIME",
          "VIEW_MENU_SHOW_KEY_SIGNATURE", "VIEW_MENU_SHOW_TEMPO", "VIEW_MENU_HIDE_NOW_LINE",
          "VIEW_MENU_HIDE_MEASURE_LINE", "VIEW_MENU_HIDE_MEASURE_NUMBER", "VIEW_MENU_HIDE_BACKGROUND",
          "VIEW_MENU_SHOW_OVERVIEW", "VIEW_MENU_SHOW_PIANO", "VIEW_MENU_HIDE_FPS");
    case CONTENT_DISPLAY:
      return text.getStringSet("DISPLAY_MENU_DEFAULT", "DISPLAY_MENU_LINE", "DISPLAY_MENU_PULSE",
                               "DISPLAY_MENU_BALL", "DISPLAY_MENU_FFT", "DISPLAY_MENU_VORONOI",
                               "DISPLAY_MENU_LOOP", "DISPLAY_MENU_ORBIT", "DISPLAY_MENU_TONNETZ",
                               "DISPLAY_MENU_STRINGS");
    case CONTENT_ORIENTATION:
      return text.getStringSet("ORIENTATION_MENU_HORIZONTAL", "ORIENTATION_MENU_FALLING");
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
    return input.find_tempo();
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
  const note& n = getNotes()[index];
  const bool is_flat = !find_key_sig(n.x).isSharp();
  return getNoteInfo(n.track, n.y - MIN_NOTE_IDX, is_flat);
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
  if (!livePlayState && file.measureMap.empty()) {
    return "";
  }
  return find_key_sig(offset).getLabel();
}

keySig controller::find_key_sig(double offset) const {
  if (livePlayState) {
    return keySig(input.findKeySig(), false, 0);
  }
  if (file.measureMap.empty()) {
    return keySig(KEYSIG_C, false, 0);
  }
  // the start of the song counts as the first measure
  return file.measureMap[std::max(1, findCurrentMeasure(offset)) - 1].currentKey;
}

void controller::rebuild_sheet() {
  // live measures pick up a new grid as they are rebuilt, while a file is laid out again at once or after live play
  sheet_stale = livePlayState;
  if (livePlayState || file.measureMap.empty()) {
    return;
  }
  file.sheetData.reset();
  file.sheetData.link_ties(file);
  file.sheetData.findSheetPages();
}

void controller::clear() {
  midiData.clear();
  file.clear();
  runTime = 0;
  pauseTime = 0;
  bgColor = colorRGB(0, 0, 0);
  optimizeBGColor();
  fType = FILE_NONE;
  fPath = "";
  fileOutput.disallow(true);
  reset_views();
  particle.clear();
}

namespace {

// finds the midi data in an mki file, false if any part of the file is missing
bool find_mki_midi(const string& bytes, string& midi_bytes) {
  constexpr size_t track_size_pos = 0x3A3;
  constexpr uint32_t max_track_colors = 1 << 15;
  constexpr uint8_t image_flag = 1 << 1;

  size_t pos = track_size_pos;
  const auto read_size = [&](uint32_t& value) {
    if (bytes.size() < pos + sizeof(value)) {
      return false;
    }
    std::memcpy(&value, bytes.data() + pos, sizeof(value));
    pos += sizeof(value);
    return true;
  };

  uint32_t track_colors = 0;
  uint32_t midi_size = 0;
  if (!read_size(track_colors) || track_colors > max_track_colors) {
    return false;
  }
  // rgb for both color sets
  pos += track_colors * 6;
  if (!read_size(midi_size) || midi_size > bytes.size() - pos) {
    return false;
  }
  midi_bytes = bytes.substr(pos, midi_size);
  pos += midi_size;

  if (bytes[1] & image_flag) {
    uint32_t image_format = 0;
    uint32_t image_size = 0;
    return read_size(image_format) && read_size(image_size) && image_size <= bytes.size() - pos;
  }
  return true;
}

}  // namespace

fileType controller::load(string path, bool& nowLine, bool& showFPS, bool& showImage, bool& showKey,
                          bool& showTempo, bool& measureLine, bool& measureNumber, int& colorMode,
                          int& displayMode, int& songTimeType, int& tonicOffset, double& note_zoom,
                          double& voronoi_zoom, double& nowLineX, int& orientation, double& fall_now,
                          bool& show_overview, bool& show_piano) {
  auto start = std::chrono::high_resolution_clock::now();
  const fileType type = getExtension(path) == "mki" ? FILE_MKI : FILE_MIDI;

  string bytes;
  if (isValidPath(path, PATH_DATA)) {
    bytes = read_file(path);
  }

  // the open file stays as it is unless all of the new one can be read
  string midi_bytes;
  MidiFile midifile;
  if (type == FILE_MKI ? !find_mki_midi(bytes, midi_bytes) : bytes.empty()) {
    show_error("unable to open " + path);
    return FILE_NONE;
  }
  if (type == FILE_MIDI) {
    midi_bytes = bytes;
  }
  if (!read_midi(midi_bytes, midifile)) {
    show_error("unable to open " + path);
    return FILE_NONE;
  }

  // a file is laid out as one even during live play
  const bool live = leave_live_view();
  midiData = midi_bytes;

  if (type == FILE_MKI) {
    logW(LL_INFO, "load MKI:", path);
    stringstream input(std::move(bytes));
    input.imbue(std::locale::classic());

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
    // 0x02:[6:5] - layout of notes and piano (since v1f)
    // 0x02:[4:4] - overview display (since v1f)
    // 0x02:[3:0] - reserved
    readByte();
    showTempo = byteBuf & (1 << 7);
    const int layout = (byteBuf >> 5) & 0b11;
    orientation = layout == 1 || layout == 2 ? ORIENT_FALLING : ORIENT_HORIZONTAL;
    show_piano = layout >= 2;
    show_overview = byteBuf & (1 << 4);

    // 0x03-0x09 - reserved
    readUntil(0x09);

    // 0x0A
    readByte();

    colorMode = (byteBuf >> 4) & 0xF;
    displayMode = byteBuf & 0xF;
    if (colorMode > COLOR_TONIC) {
      colorMode = COLOR_PART;
    }
    if (displayMode >= DISPLAY_NONE) {
      displayMode = DISPLAY_BAR;
    }

    // 0x0B
    readByte();
    // debugByte();

    songTimeType = (byteBuf >> 4) & 0xF;
    songTimeType = min(songTimeType, static_cast<int>(SONGTIME_NONE));
    tonicOffset = (byteBuf & 0x0F) % TONIC_COUNT;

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
    ctr.option.load(OPTION::TRACK_DIVISION_LIVE, (byteBuf >> 7) & 0x1);
    ctr.option.load(OPTION::TRACK_DIVISION_MIDI, (byteBuf >> 6) & 0x1);
    ctr.option.load(OPTION::SET_HAND_RANGE, (byteBuf >> 5) & 0x1);
    ctr.option.load(OPTION::SET_DARKEN_IMAGE, (byteBuf >> 4) & 0x1);
    image_darken = -1;
    ctr.option.load(OPTION::SET_CIE_FUNCTION, (byteBuf >> 3) & 0x1);
    ctr.option.load(OPTION::DYNAMIC_LABEL, (byteBuf >> 2) & 0x1);
    ctr.option.load(OPTION::PARTICLE, (byteBuf >> 1) & 0x1);
    ctr.option.load(OPTION::SCALE_VELOCITY, (byteBuf >> 0) & 0x1);

    // 0x11:[7:7] - shadow
    // 0x11:[6:6] - now line overlay blend mode
    // 0x11:[5:5] - use level control
    // 0x11:[4:4] - limit fps
    // 0x11:[3:3] - set quantization, as [2:2]
    // 0x11:[2:2] - set quantization
    // 0x11:[1:1] - neural track classifier (since v1d)
    // 0x11:[0:0] - reserved
    readByte();
    ctr.option.load(OPTION::SHADOW, (byteBuf >> 7) & 0x1);
    ctr.option.load(OPTION::NOW_LINE_USE_OVERLAY, (byteBuf >> 6) & 0x1);
    ctr.option.load(OPTION::USE_LEVEL_CONTROL, (byteBuf >> 5) & 0x1);
    ctr.option.load(OPTION::LIMIT_FPS, (byteBuf >> 4) & 0x1);
    ctr.option.load(OPTION::SET_QUANTIZE, (byteBuf >> 2) & 0x1);
    if (mki_minor >= 'd') {
      ctr.option.load(OPTION::USE_LSTM, ctr.input.lstm_enabled() && (byteBuf >> 1) & 0x1);
    }

    // 0x12:[7:2] - hand range (6 bits)
    // 0x12:[1:0] - CIE function (2 bits)
    readByte();
    ctr.option.load(OPTION::HAND_RANGE, (byteBuf >> 2) & 0b00111111);
    ctr.option.load(OPTION::CIE_FUNCTION, (byteBuf >> 0) & 0b00000011);

    // 0x13:[7:0] - bw channel
    readByte();
    ctr.option.load(OPTION::DARKEN_IMAGE, static_cast<uint8_t>(byteBuf));
    // 0x14:[7:0] - r channel
    readByte();
    ctr.option.load(OPTION::LEVEL_CONTROL_R, static_cast<uint8_t>(byteBuf));
    // 0x15:[7:0] - g channel
    readByte();
    ctr.option.load(OPTION::LEVEL_CONTROL_G, static_cast<uint8_t>(byteBuf));
    // 0x16:[7:0] - b channel
    readByte();
    ctr.option.load(OPTION::LEVEL_CONTROL_B, static_cast<uint8_t>(byteBuf));

    // 0x17-0x18 - shadow angle
    char shadowAngleBuf[2] = {0};
    for (int i = 0; i < 2; ++i) {
      readByte();
      // debugByte();
      shadowAngleBuf[i] = byteBuf;
    }
    ctr.option.load(OPTION::SHADOW_ANGLE, *(reinterpret_cast<uint16_t*>(shadowAngleBuf)));

    // 0x19:[7:2] - shadow distance (6 bits)
    // 0x19:[1:0] - quantization (live), as a power of two in 64ths (2 bits)
    readByte();
    ctr.option.load(OPTION::SHADOW_DISTANCE, (byteBuf >> 2) & 0b00111111);
    ctr.option.load(OPTION::QUANTIZE_LIVE, 1 << (byteBuf & 0b00000011));

    // 0x1A:[7:2] - reserved
    // 0x1A:[1:0] - quantization (midi), as a power of two in 64ths (2 bits)
    readByte();
    ctr.option.load(OPTION::QUANTIZE_MIDI, 1 << (byteBuf & 0b00000011));

    // 0x1B-0x1D - now line color
    // 0x1E-0x20 - measure line color
    // 0x21-0x23 - sheet color
    // 0x24-0x27 - now line position (4 byte float), as a fraction of the width
    // all since v1d
    if (mki_minor >= 'd') {
      bgNow = readRGB();
      bgMeasure = readRGB();
      bgSheet = readRGB();

      char now_line_bytes[4] = {0};
      for (char& byte : now_line_bytes) {
        readByte();
        byte = byteBuf;
      }
      const float ratio = std::bit_cast<float>(now_line_bytes);
      if (ratio > 0 && ratio < 1) {
        nowLineX = clampValue<double>(ratio * getWidth(), 1, getWidth() - 1);
      }
    }

    // 0x28:[7:7] - glow (since v1e)
    // 0x28:[6:6] - smooth edges (since v1e)
    // 0x28:[5:5] - encode videos on the CPU (since v1e)
    // 0x28:[4:4] - lay out live measures at a fixed tempo (since v1e)
    // 0x28:[3:3] - measure recordings by the tempo of the file (since v1e)
    // 0x28:[2:0] - reserved
    readByte();
    if (mki_minor >= 'e') {
      ctr.option.load(OPTION::FOLLOW_TEMPO_LIVE, !((byteBuf >> 4) & 0x1));
      ctr.option.load(OPTION::FOLLOW_TEMPO_MIDI, !((byteBuf >> 3) & 0x1));
      ctr.option.load(OPTION::GLOW, (byteBuf >> 7) & 0x1);
      ctr.option.load(OPTION::SMOOTH_EDGES, (byteBuf >> 6) & 0x1);
      ctr.option.load(OPTION::GPU_ENCODER, !((byteBuf >> 5) & 0x1));
    }

    // 0x29:[7:7] - DISPLAY_ORBIT nearby measures (since v1f)
    // 0x29:[6:5] - DISPLAY_ORBIT nearby measures on each side, less one (since v1f)
    // 0x29:[4:4] - DISPLAY_TONNETZ chord path (since v1f)
    // 0x29:[3:3] - DISPLAY_STRINGS sympathetic strings (since v1f)
    // 0x29:[2:0] - reserved
    readByte();
    if (mki_minor >= 'f') {
      ctr.option.load(OPTION::SET_ORBIT_SIDES, (byteBuf >> 7) & 0x1);
      ctr.option.load(OPTION::ORBIT_SIDES, 1 + ((byteBuf >> 5) & 0b11));
      ctr.option.load(OPTION::TONNETZ_PATH, (byteBuf >> 4) & 0x1);
      ctr.option.load(OPTION::STRING_RESONANCE, (byteBuf >> 3) & 0x1);
    }

    // 0x2A-0x2C - sheet note color (since v1f)
    if (mki_minor >= 'f') {
      bgSheetNote = readRGB();
    }

    // 0x2D-0x2F - reserved
    readUntil(0x2F);

    const auto read_zoom = [&](double& zoom) {
      char zoom_bytes[sizeof(float)] = {0};
      for (char& zoom_byte : zoom_bytes) {
        readByte();
        zoom_byte = byteBuf;
      }
      float saved_zoom = 0;
      std::memcpy(&saved_zoom, zoom_bytes, sizeof(saved_zoom));
      constexpr float max_zoom = 1000;
      if (saved_zoom > 0 && saved_zoom < max_zoom) {
        zoom = saved_zoom * (ZOOM_TPS / static_cast<double>(UNIT_TPS));
        return true;
      }
      return false;
    };

    // 0x30-0x33 - DISPLAY_VORONOI zoom level (4 byte float), 0 in older files
    const bool has_voronoi_zoom = read_zoom(voronoi_zoom);

    // 0x34-0x37 - now line position of falling notes (4 byte float), as a fraction of the way up (since v1f)
    char fall_now_bytes[sizeof(float)] = {0};
    for (char& byte : fall_now_bytes) {
      readByte();
      byte = byteBuf;
    }
    const float saved_fall_now = std::bit_cast<float>(fall_now_bytes);
    if (saved_fall_now > 0 && saved_fall_now < 1) {
      fall_now = saved_fall_now;
    }

    // 0x38-0x3F - reserved
    readUntil(0x3F);

    // 0x40-0x43 - zoom level (4 byte float), in pixels per 1 / ZOOM_TPS seconds
    if (read_zoom(note_zoom) && !has_voronoi_zoom && displayMode == DISPLAY_VORONOI) {
      voronoi_zoom = note_zoom;
    }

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
      // 0x54-0x57 - color count
      // both are found again from the image itself
      readUntil(0x57);
    }
    else {
      // ignore image metadata block otherwise
      for (auto i = 0; i < imageBlockSize; ++i) {
        readByte();
      }
    }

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

    // already taken out of the file
    input.seekg(*reinterpret_cast<int*>(midiSizeBuf), std::ios::cur);

    file.load(midifile);
    fill_track_colors();

    // HERE IS IMAGE STREAM DATA (if exists)

    // images belong to the file
    image.unloadData();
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
      string imageData(imageSize, 0);
      input.read(imageData.data(), imageSize);

      const image_placement placement = {{static_cast<float>(i_posx), static_cast<float>(i_posy)},
                                         i_scale,
                                         i_def_scale};
      image.start_load(std::move(imageData), imageFormat, placement);
    }

    // update background-dependent values
    optimizeBGColor();
  }
  else {
    logW(LL_INFO, "load MIDI:", path);

    file.load(midifile);

    getColorScheme(KEY_COUNT, setVelocityOn, setVelocityOff);
    getColorScheme(TONIC_COUNT, setTonicOn, setTonicOff);
    reset_track_colors();
  }
  return_to_live_view(live);

  fType = type;
  fPath = path;
  fileOutput.load(file.message);
  reset_views();
  particle.clear();

  debug_time(start, "load");
  return type;
}

bool controller::save(string path, bool nowLine, bool showFPS, bool showImage, bool showKey, bool showTempo,
                      bool measureLine, bool measureNumber, int colorMode, int displayMode, int songTimeType,
                      int tonicOffset, double note_zoom, double voronoi_zoom, double nowLineX,
                      int orientation, double fall_now, bool show_overview, bool show_piano) {
  image.finish_load();

  std::error_code error;
  // a link keeps pointing at the saved file
  std::filesystem::path target = std::filesystem::canonical(path, error);
  if (error) {
    target = path;
  }
  // the old file is only replaced once all of the new one is written
  std::filesystem::path temp_path = target;
  temp_path += ".tmp";

  ofstream output(temp_path, std::ofstream::out | std::ofstream::trunc | std::ios::binary);
  output.imbue(std::locale::classic());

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

  auto writeRGB = [&](colorRGB col) {
    uint8_t r = std::clamp(round(col.r), 0.0, 255.0);
    uint8_t g = std::clamp(round(col.g), 0.0, 255.0);
    uint8_t b = std::clamp(round(col.b), 0.0, 255.0);

    // all items are uint8_t
    writeByte(r);
    writeByte(g);
    writeByte(b);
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
  // 0x02:[6:5] - 0 for horizontal, 1 for falling, 2 for falling with a piano, 3 for horizontal with one
  // 0x02:[4:4] - overview display
  // 0x02:[3:0] - reserved
  uint8_t byte2 = 0;
  byte2 |= (showTempo << 7);
  const uint8_t layout = orientation == ORIENT_FALLING ? 1 + show_piano : 3 * show_piano;
  byte2 |= (layout << 5);
  byte2 |= (show_overview << 4);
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
  // 0x11:[3:3] - set quantization, as [2:2]
  // 0x11:[2:2] - set quantization
  // 0x11:[1:1] - neural track classifier (since v1d)
  // 0x11:[0:0] - reserved
  uint8_t pref2 = 0;
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SHADOW)) << 7);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::NOW_LINE_USE_OVERLAY)) << 6);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::USE_LEVEL_CONTROL)) << 5);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::LIMIT_FPS)) << 4);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_QUANTIZE)) << 3);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_QUANTIZE)) << 2);
  pref2 |= (static_cast<uint8_t>(ctr.option.get(OPTION::USE_LSTM)) << 1);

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

  // 0x1B-0x1D - now line color
  // 0x1E-0x20 - measure line color
  // 0x21-0x23 - sheet color
  // 0x24-0x27 - now line position (4 byte float), as a fraction of the width
  writeRGB(bgNow);
  writeRGB(bgMeasure);
  writeRGB(bgSheet);
  writeByte(static_cast<float>(nowLineX / getWidth()));

  // 0x28:[7:7] - glow
  // 0x28:[6:6] - smooth edges
  // 0x28:[5:5] - encode videos on the CPU
  // 0x28:[4:4] - lay out live measures at a fixed tempo
  // 0x28:[3:3] - measure recordings by the tempo of the file
  // 0x28:[2:0] - reserved
  uint8_t pref5 = 0;
  pref5 |= (static_cast<uint8_t>(ctr.option.get(OPTION::GLOW)) << 7);
  pref5 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SMOOTH_EDGES)) << 6);
  pref5 |= (static_cast<uint8_t>(!ctr.option.get(OPTION::GPU_ENCODER)) << 5);
  pref5 |= (static_cast<uint8_t>(!ctr.option.get(OPTION::FOLLOW_TEMPO_LIVE)) << 4);
  pref5 |= (static_cast<uint8_t>(!ctr.option.get(OPTION::FOLLOW_TEMPO_MIDI)) << 3);
  writeByte(pref5);

  // 0x29:[7:7] - DISPLAY_ORBIT nearby measures
  // 0x29:[6:5] - DISPLAY_ORBIT nearby measures on each side, less one
  // 0x29:[4:4] - DISPLAY_TONNETZ chord path
  // 0x29:[3:3] - DISPLAY_STRINGS sympathetic strings
  // 0x29:[2:0] - reserved
  uint8_t pref6 = 0;
  pref6 |= (static_cast<uint8_t>(ctr.option.get(OPTION::SET_ORBIT_SIDES)) << 7);
  pref6 |= (static_cast<uint8_t>((ctr.option.get(OPTION::ORBIT_SIDES) - 1) & 0b11) << 5);
  pref6 |= (static_cast<uint8_t>(ctr.option.get(OPTION::TONNETZ_PATH)) << 4);
  pref6 |= (static_cast<uint8_t>(ctr.option.get(OPTION::STRING_RESONANCE)) << 3);
  writeByte(pref6);

  // 0x2A-0x2C - sheet note color
  writeRGB(bgSheetNote);

  // 0x2D-0x2F - reserved
  writeUntil(0x2F);

  constexpr double zoom_scale = UNIT_TPS / static_cast<double>(ZOOM_TPS);
  // 0x30-0x33 - DISPLAY_VORONOI zoom level (4 byte float), in pixels per 1 / ZOOM_TPS seconds
  writeByte(static_cast<float>(voronoi_zoom * zoom_scale));

  // 0x34-0x37 - now line position of falling notes (4 byte float), as a fraction of the way up
  writeByte(static_cast<float>(fall_now));

  // 0x38-0x3F - reserved
  writeUntil(0x3F);

  // 0x40-0x43 - zoom level (4 byte float), in pixels per 1 / ZOOM_TPS seconds
  writeByte(static_cast<float>(note_zoom * zoom_scale));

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
  uint32_t midiSize = midiData.size();

  // logQ("midisize marker is", sizeof(midiSize), "bytes");
  output.write(reinterpret_cast<const char*>(&midiSize), sizeof(midiSize));
  // logQ("saved MIDI length is", midiSize, "bytes");
  output.write(midiData.data(), midiData.size());

  // in variable length regime, only write if the marker is set at 0x00[1:1]
  // here, no need to check marker, just check for existence of a loaded image
  if (image.exists()) {
    // first write image type (4bytes)
    output.write(reinterpret_cast<const char*>(&image.format), sizeof(image.format));

    // logQ("WRITE IMGFORMAT", image.format);

    // get size of image data
    uint32_t imageSize = image.file_bytes.size();

    // logQ("saved image length is", imageSize, "bytes");
    output.write(reinterpret_cast<const char*>(&imageSize), sizeof(imageSize));
    // logQ(imageSize);
    output.write(image.file_bytes.data(), imageSize);
  }

  output.close();
  if (!output.fail()) {
    const auto old_status = std::filesystem::status(target, error);
    if (std::filesystem::exists(old_status)) {
      std::filesystem::permissions(temp_path, old_status.permissions(), error);
    }
    std::filesystem::rename(temp_path, target, error);
  }
  if (output.fail() || error) {
    std::filesystem::remove(temp_path, error);
    show_error("unable to save " + path);
    return false;
  }

  fType = FILE_MKI;
  fPath = path;
  logW(LL_INFO, "save MKI:", path);
  return true;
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
