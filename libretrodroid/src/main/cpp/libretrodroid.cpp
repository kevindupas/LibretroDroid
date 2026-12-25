/*
 *     Copyright (C) 2019  Filippo Scognamiglio
 *
 *     This program is free software: you can redistribute it and/or modify
 *     it under the terms of the GNU General Public License as published by
 *     the Free Software Foundation, either version 3 of the License, or
 *     (at your option) any later version.
 *
 *     This program is distributed in the hope that it will be useful,
 *     but WITHOUT ANY WARRANTY; without even the implied warranty of
 *     MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *     GNU General Public License for more details.
 *
 *     You should have received a copy of the GNU General Public License
 *     along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#include <jni.h>

#include <EGL/egl.h>

#include <string>
#include <utility>
#include <vector>
#include <unordered_set>

#include "libretrodroid.h"
#include "utils/libretrodroidexception.h"
#include "log.h"
#include "core.h"
#include "audio.h"
#include "video.h"
#include "renderers/renderer.h"
#include "fpssync.h"
#include "input.h"
#include "rumble.h"
#include "shadermanager.h"
#include "utils/javautils.h"
#include "environment.h"
#include "renderers/es3/framebufferrenderer.h"
#include "renderers/es2/imagerendereres2.h"
#include "renderers/es3/imagerendereres3.h"
#include "utils/utils.h"
#include "utils/rect.h"
#include "errorcodes.h"
#include "vfs/vfs.h"

namespace libretrodroid {

// NewGBA: frames between two rewind states. One state is shown per frame, so rewinding runs at double speed.
static const unsigned int REWIND_CAPTURE_INTERVAL = 2;

uintptr_t LibretroDroid::callback_get_current_framebuffer() {
    return LibretroDroid::getInstance().handleGetCurrentFrameBuffer();
}

void LibretroDroid::callback_hw_video_refresh(
    const void *data,
    unsigned width,
    unsigned height,
    size_t pitch
) {
    LOGD("hw video refresh callback called %i %i", width, height);
    LibretroDroid::getInstance().handleVideoRefresh(data, width, height, pitch);
}

void LibretroDroid::callback_audio_sample(int16_t left, int16_t right) {
    LOGE("callback audio sample (left, right) has been called");
}

size_t LibretroDroid::callback_set_audio_sample_batch(const int16_t *data, size_t frames) {
    return LibretroDroid::getInstance().handleAudioCallback(data, frames);
}

void LibretroDroid::callback_retro_set_input_poll() {
    // Do nothing in here...
}

int16_t LibretroDroid::callback_set_input_state(
    unsigned int port,
    unsigned int device,
    unsigned int index,
    unsigned int id
) {
    return LibretroDroid::getInstance().handleSetInputState(port, device, index, id);
}

void LibretroDroid::updateAudioSampleRateMultiplier() {
    if (audio) {
        audio->setPlaybackSpeed(frameSpeed);
    }
}

// TODO... Do we really need this?
void LibretroDroid::resetGlobalVariables() {
    core = nullptr;
    audio = nullptr;
    video = nullptr;
    fpsSync = nullptr;
    input = nullptr;
    rumble = nullptr;
}

int LibretroDroid::availableDisks() {
    return Environment::getInstance().getRetroDiskControlCallback() != nullptr
           ? Environment::getInstance().getRetroDiskControlCallback()->get_num_images()
           : 0;
}

int LibretroDroid::currentDisk() {
    return Environment::getInstance().getRetroDiskControlCallback() != nullptr
           ? Environment::getInstance().getRetroDiskControlCallback()->get_image_index()
           : 0;
}

void LibretroDroid::changeDisk(unsigned int index) {
    if (Environment::getInstance().getRetroDiskControlCallback() == nullptr) {
        LOGE("Cannot swap disk. This platform does not support it.");
        return;
    }

    if (index < 0 || index >= Environment::getInstance().getRetroDiskControlCallback()->get_num_images()) {
        LOGE("Requested image index is not valid.");
        return;
    }

    if (Environment::getInstance().getRetroDiskControlCallback()->get_image_index() != index) {
        Environment::getInstance().getRetroDiskControlCallback()->set_eject_state(true);
        Environment::getInstance().getRetroDiskControlCallback()->set_image_index((unsigned) index);
        Environment::getInstance().getRetroDiskControlCallback()->set_eject_state(false);
    }
}

void LibretroDroid::updateVariable(const Variable& variable) {
    Environment::getInstance().updateVariable(variable.key, variable.value);
}

std::vector<Variable> LibretroDroid::getVariables() {
    return Environment::getInstance().getVariables();
}

std::vector<std::vector<struct Controller>> LibretroDroid::getControllers() {
    return Environment::getInstance().getControllers();
}

void LibretroDroid::setControllerType(unsigned int port, unsigned int type) {
    core->retro_set_controller_port_device(port, type);
}

bool LibretroDroid::unserializeState(int8_t *data, size_t size) {
    std::lock_guard<std::mutex> lock(coreLock);
    requireCore();

    Environment::getInstance().markVariablesDirty();
    bool restored = core->retro_unserialize(data, size);
    if (restored) Achievements::getInstance().resetProgress();
    return restored;
}

JNIEXPORT jboolean JNICALL LibretroDroid::unserializeSRAM(int8_t* data, size_t size) {
    std::lock_guard<std::mutex> lock(coreLock);
    requireCore();

    size_t sramSize = core->retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    void *sramState = core->retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);

    if (sramState == nullptr) {
        LOGE("Cannot load SRAM: nullptr in retro_get_memory_data");
        return false;
    }

    // NewGBA: a save may carry the real-time clock right after the SRAM (RETRO_MEMORY_RTC,
    // e.g. MBC3 cartridges such as Pokemon Gold/Silver/Crystal). Same layout as mGBA's .sav files.
    // Saves without the RTC suffix (size <= sramSize) keep loading as before.
    size_t rtcSize = core->retro_get_memory_size(RETRO_MEMORY_RTC);
    void *rtcState = rtcSize > 0 ? core->retro_get_memory_data(RETRO_MEMORY_RTC) : nullptr;
    if (rtcState == nullptr) rtcSize = 0;

    if (size > sramSize + rtcSize) {
        // NewGBA: other emulators append data the core does not expose (mGBA writes 16 bytes of
        // clock after a GBA save). Refusing the file would start a new game over a valid save.
        LOGW("SRAM larger than expected (%zu > %zu + %zu): trailing bytes ignored", size, sramSize, rtcSize);
        size = sramSize + rtcSize;
    }

    size_t sramBytes = size < sramSize ? size : sramSize;
    memcpy(sramState, data, sramBytes);

    if (size > sramSize) {
        memcpy(rtcState, data + sramSize, size - sramSize);
        LOGI("Loaded %zu bytes of RTC data", size - sramSize);
    }

    return true;
}

std::vector<int8_t> LibretroDroid::serializeSRAM() {
    std::lock_guard<std::mutex> lock(coreLock);
    requireCore();

    size_t sramSize = core->retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
    void *sramState = core->retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
    if (sramState == nullptr) sramSize = 0;

    // NewGBA: append the real-time clock (if the cartridge has one) after the SRAM.
    size_t rtcSize = core->retro_get_memory_size(RETRO_MEMORY_RTC);
    void *rtcState = rtcSize > 0 ? core->retro_get_memory_data(RETRO_MEMORY_RTC) : nullptr;
    if (rtcState == nullptr) rtcSize = 0;

    std::vector<int8_t> data(sramSize + rtcSize);
    if (sramSize > 0) memcpy(data.data(), sramState, sramSize);
    if (rtcSize > 0) memcpy(data.data() + sramSize, rtcState, rtcSize);
    return data;
}

void LibretroDroid::onSurfaceChanged(unsigned int width, unsigned int height) {
    LOGD("Performing libretrodroid onSurfaceChanged");
    video->updateScreenSize(width, height);
}

void LibretroDroid::onSurfaceCreated() {
    LOGD("Performing libretrodroid onSurfaceCreated");

    struct retro_system_av_info system_av_info {};
    core->retro_get_system_av_info(&system_av_info);

    video = nullptr;

    Video::RenderingOptions renderingOptions {
        Environment::getInstance().isUseHwAcceleration(),
        system_av_info.geometry.base_width,
        system_av_info.geometry.base_height,
        Environment::getInstance().isUseDepth(),
        Environment::getInstance().isUseStencil(),
        openglESVersion,
        Environment::getInstance().getPixelFormat()
    };

    auto newVideo = new Video(
        renderingOptions,
        fragmentShaderConfig,
        Environment::getInstance().isBottomLeftOrigin(),
        Environment::getInstance().getScreenRotation(),
        skipDuplicateFrames,
        immersiveModeEnabled,
        viewportRect,
        immersiveModeConfig,
        viewportAlignment,
        &secondScreen
    );

    video = std::unique_ptr<Video>(newVideo);
    video->updateCrop(cropRect);
    video->updateAmbient(immersiveModeEnabled, ambientCornerRadius);

    if (Environment::getInstance().getHwContextReset() != nullptr) {
        Environment::getInstance().getHwContextReset()();
    }
}

void LibretroDroid::onMotionEvent(
    unsigned int port,
    unsigned int source,
    float xAxis,
    float yAxis
) {
    LOGD("Received motion event: %d %.2f, %.2f", source, xAxis, yAxis);
    std::lock_guard<std::mutex> lock(coreLock);
    if (input) {
        input->onMotionEvent(port, source, xAxis, yAxis);
    }
}

void LibretroDroid::onTouchEvent(float xAxis, float yAxis) {
    LOGD("Received touch event: %.2f, %.2f", xAxis, yAxis);
    std::lock_guard<std::mutex> lock(coreLock);
    if (input && video) {
        auto [x, y] = video->getLayout().getRelativePosition(xAxis, yAxis);
        input->onMotionEvent(0, Input::MOTION_SOURCE_POINTER, x, y);
    }
}

void LibretroDroid::onKeyEvent(unsigned int port, int action, int keyCode) {
    LOGD("Received key event with action (%d) and keycode (%d)", action, keyCode);
    std::lock_guard<std::mutex> lock(coreLock);
    if (input) {
        input->onKeyEvent(port, action, keyCode);
    }
}

void LibretroDroid::create(
    unsigned int GLESVersion,
    const std::string& soFilePath,
    const std::string& systemDir,
    const std::string& savesDir,
    std::vector<Variable> variables,
    const ShaderManager::Config& shaderConfig,
    float refreshRate,
    bool lowLatencyAudio,
    bool enableVirtualFileSystem,
    bool enableMicrophone,
    bool duplicateFrames,
    std::optional<ImmersiveMode::Config> immersiveModeConfig,
    const std::string& language
) {
    LOGD("Performing libretrodroid create");

    resetGlobalVariables();

    Environment::getInstance().initialize(systemDir, savesDir, &callback_get_current_framebuffer);
    Environment::getInstance().setLanguage(language);
    Environment::getInstance().setEnableVirtualFileSystem(enableVirtualFileSystem);
    Environment::getInstance().setEnableMicrophone(enableMicrophone);

    openglESVersion = GLESVersion;
    screenRefreshRate = refreshRate;
    skipDuplicateFrames = duplicateFrames;
    immersiveModeEnabled = GLESVersion >= 3 && immersiveModeConfig.has_value();
    this->immersiveModeConfig = immersiveModeConfig.value_or(ImmersiveMode::Config{});
    audioEnabled = true;
    frameSpeed = 1;

    core = std::make_unique<Core>(soFilePath);

    // Same order as RetroArch: the environment first, then retro_init, then the other callbacks.
    // Some cores (Mesen) only create their console in retro_init and crash if a callback is set before it.
    core->retro_set_environment(&Environment::callback_environment);

    std::for_each(variables.begin(), variables.end(), [&](const Variable& v) {
        updateVariable(v);
    });

    core->retro_init();

    core->retro_set_video_refresh(&callback_hw_video_refresh);
    core->retro_set_audio_sample(&callback_audio_sample);
    core->retro_set_audio_sample_batch(&callback_set_audio_sample_batch);
    core->retro_set_input_poll(&callback_retro_set_input_poll);
    core->retro_set_input_state(&callback_set_input_state);

    preferLowLatencyAudio = lowLatencyAudio;

    // HW accelerated cores are only supported on opengles 3.
    if (Environment::getInstance().isUseHwAcceleration() && openglESVersion < 3) {
        throw LibretroDroidError("OpenGL ES 3 is required for this Core", ERROR_GL_NOT_COMPATIBLE);
    }

    fragmentShaderConfig = shaderConfig;

    rumble = std::make_unique<Rumble>();
}

void LibretroDroid::loadGameFromPath(const std::string& gamePath) {
    LOGD("Performing libretrodroid loadGameFromPath");
    struct retro_system_info system_info {};
    core->retro_get_system_info(&system_info);

    // The core copies what it needs: this buffer only has to outlive retro_load_game().
    std::vector<char> gameData;
    struct retro_game_info game_info {};
    game_info.path = gamePath.c_str();
    game_info.meta = nullptr;

    if (system_info.need_fullpath) {
        game_info.data = nullptr;
        game_info.size = 0;
    } else {
        gameData = Utils::readFileAsBytes(gamePath);
        game_info.data = gameData.data();
        game_info.size = gameData.size();
    }

    bool result = core->retro_load_game(&game_info);
    if (!result) {
        LOGE("Cannot load game. Leaving.");
        throw std::runtime_error("Cannot load game");
    }

    afterGameLoad();
}

void LibretroDroid::loadGameFromBytes(const int8_t *data, size_t size) {
    LOGD("Performing libretrodroid loadGameFromBytes");

    struct retro_system_info system_info {};
    core->retro_get_system_info(&system_info);

    struct retro_game_info game_info {};
    game_info.path = nullptr;
    game_info.meta = nullptr;

    if (system_info.need_fullpath) {
        game_info.data = nullptr;
        game_info.size = 0;
    } else {
        game_info.data = data;
        game_info.size = size;
    }

    bool result = core->retro_load_game(&game_info);
    if (!result) {
        LOGE("Cannot load game. Leaving.");
        throw std::runtime_error("Cannot load game");
    }

    afterGameLoad();
}

void LibretroDroid::loadGameFromVirtualFiles(std::vector<VFSFile> virtualFiles) {
    LOGD("Performing libretrodroid loadGameFromVirtualFiles");
    struct retro_system_info system_info {};
    core->retro_get_system_info(&system_info);

    if (virtualFiles.empty()) {
        LOGE("Calling loadGameFromVirtualFiles without any file.");
        throw std::runtime_error("Calling loadGameFromVirtualFiles without any file.");
    }

    std::string firstFilePath = virtualFiles[0].getFileName();
    int firstFileFD = virtualFiles[0].getFD();

    bool loadUsingVFS = system_info.need_fullpath || virtualFiles.size() > 1;

    std::vector<char> gameData;
    struct retro_game_info game_info {};
    game_info.path = firstFilePath.c_str();
    game_info.meta = nullptr;

    if (loadUsingVFS) {
        VFS::getInstance().initialize(std::move(virtualFiles));
    }

    if (loadUsingVFS) {
        game_info.data = nullptr;
        game_info.size = 0;
    } else {
        gameData = Utils::readFileAsBytes(firstFileFD);
        game_info.data = gameData.data();
        game_info.size = gameData.size();
    }

    bool result = core->retro_load_game(&game_info);
    if (!result) {
        LOGE("Cannot load game. Leaving.");
        throw std::runtime_error("Cannot load game");
    }

    afterGameLoad();
}

void LibretroDroid::destroy() {
    std::lock_guard<std::mutex> lock(coreLock);

    LOGD("Performing libretrodroid destroy");

    if (Environment::getInstance().getHwContextDestroy() != nullptr) {
        Environment::getInstance().getHwContextDestroy()();
    }

    Achievements::getInstance().unloadGame();

    core->retro_unload_game();
    core->retro_deinit();

    video = nullptr;
    core = nullptr;
    rumble = nullptr;
    rewindBuffer.clear();
    clipBuffer.clear();
    rewindStateSize = 0;
    rewinding = false;
    fpsSync = nullptr;
    audio = nullptr;

    Environment::getInstance().deinitialize();
    VFS::getInstance().deinitialize();
}

void LibretroDroid::resume() {
    LOGD("Performing libretrodroid resume");

    // Called from the UI thread while the emulation thread may still be finishing a frame.
    std::lock_guard<std::mutex> lock(coreLock);

    input = std::make_unique<Input>();

    fpsSync->reset();
    audio->start();
    refreshAspectRatio();
}

void LibretroDroid::pause() {
    LOGD("Performing libretrodroid pause");

    // The frame being emulated reads the input: wait for it before releasing it.
    std::lock_guard<std::mutex> lock(coreLock);
    audio->stop();

    input = nullptr;
}

void LibretroDroid::step() {
    std::lock_guard<std::mutex> lock(coreLock);
    // A request queued just before the game was closed may still arrive.
    if (core == nullptr) return;

    LOGD("Stepping into retro_run()");

    unsigned frames = 1;
    if (fpsSync) {
        unsigned requestedFrames = fpsSync->advanceFrames();

        // If the application runs too slow it's better to just skip those frames.
        frames = std::min(requestedFrames, 2u);
    }

    if (rewinding && rewindBuffer.hasState()) {
        if (frames > 0) stepRewind();
    } else {
        for (size_t i = 0; i < frames * frameSpeed; i++) {
            core->retro_run();
            Achievements::getInstance().doFrame();
        }

        framesSinceCapture += frames;
        if (rewindBuffer.isEnabled() && framesSinceCapture >= REWIND_CAPTURE_INTERVAL) {
            framesSinceCapture = 0;
            captureRewindState();
        }
    }

    if (video && !video->rendersInVideoCallback()) {
        video->renderFrame();
    }

    clipBuffer.tick();

    if (fpsSync) {
        fpsSync->wait();
    }

    if (rumble && rumbleEnabled) {
        rumble->fetchFromEnvironment();
    }

    // Some games override the core geometry at runtime. These fields get updated in retro_run().
    if (video && Environment::getInstance().isGameGeometryUpdated()) {
        Environment::getInstance().clearGameGeometryUpdated();

        video->updateRendererSize(
            Environment::getInstance().getGameGeometryWidth(),
            Environment::getInstance().getGameGeometryHeight()
        );

        dirtyVideo = true;
    }

    if (video && Environment::getInstance().isScreenRotationUpdated()) {
        Environment::getInstance().clearScreenRotationUpdated();

        video->updateRotation(Environment::getInstance().getScreenRotation());
    }
}

float LibretroDroid::getAspectRatio() {
    float gameAspectRatio = Environment::getInstance().retrieveGameSpecificAspectRatio();
    return gameAspectRatio > 0 ? gameAspectRatio : defaultAspectRatio;
}

void LibretroDroid::refreshAspectRatio() {
    video->updateAspectRatio(getAspectRatio());
}

void LibretroDroid::setRumbleEnabled(bool enabled) {
    rumbleEnabled = enabled;
}

bool LibretroDroid::isRumbleEnabled() const {
    return rumbleEnabled;
}

void LibretroDroid::setFrameSpeed(unsigned int speed) {
    frameSpeed = speed;
    updateAudioSampleRateMultiplier();
}

void LibretroDroid::loadAchievements(const std::string& hash, unsigned consoleId) {
    std::lock_guard<std::mutex> lock(coreLock);
    if (core == nullptr) return;
    Achievements::getInstance().loadGame(
        hash, consoleId, Environment::getInstance().getMemoryMap(), core->retro_get_memory_data, core->retro_get_memory_size
    );
}

void LibretroDroid::setClipEnabled(bool enabled) {
    std::lock_guard<std::mutex> lock(coreLock);
    clipBuffer.setEnabled(enabled);
}

std::array<int64_t, 5> LibretroDroid::clipInfo() {
    std::lock_guard<std::mutex> lock(coreLock);
    return {
        (int64_t) clipBuffer.frameCount(), (int64_t) clipBuffer.width(), (int64_t) clipBuffer.height(),
        (int64_t) clipBuffer.sampleRate(), (int64_t) clipBuffer.audioFrames()
    };
}

int64_t LibretroDroid::readClipFrame(size_t index, uint8_t* out, size_t capacity) {
    std::lock_guard<std::mutex> lock(coreLock);
    return clipBuffer.readFrame(index, out, capacity);
}

size_t LibretroDroid::readClipAudio(int16_t* out, size_t maxFrames) {
    std::lock_guard<std::mutex> lock(coreLock);
    return clipBuffer.readAudio(out, maxFrames);
}

void LibretroDroid::setRewindCapacity(size_t bytes) {
    std::lock_guard<std::mutex> lock(coreLock);

    rewindBuffer.setCapacity(bytes);
}

void LibretroDroid::setRewinding(bool enabled) {
    std::lock_guard<std::mutex> lock(coreLock);

    // Restored states carry the colours they were captured with.
    if (rewinding && !enabled) {
        Environment::getInstance().markVariablesDirty();
        Achievements::getInstance().resetProgress();
    }
    rewinding = enabled;
    framesSinceCapture = 0;
}

void LibretroDroid::setAmbient(bool enabled, float cornerRadius) {
    std::lock_guard<std::mutex> lock(coreLock);

    immersiveModeEnabled = enabled && openglESVersion >= 3;
    ambientCornerRadius = cornerRadius;
    if (video) video->updateAmbient(immersiveModeEnabled, ambientCornerRadius);
}

void LibretroDroid::redraw() {
    std::lock_guard<std::mutex> lock(coreLock);
    if (core == nullptr || video == nullptr) return;

    std::vector<int8_t> state(core->retro_serialize_size());
    if (!state.empty() && core->retro_serialize(state.data(), state.size())) {
        // States do not restore the SRAM: keep it aside, in case the game was writing to it.
        size_t sramSize = core->retro_get_memory_size(RETRO_MEMORY_SAVE_RAM);
        auto* sram = (int8_t*) core->retro_get_memory_data(RETRO_MEMORY_SAVE_RAM);
        std::vector<int8_t> savedSram;
        if (sram != nullptr) savedSram.assign(sram, sram + sramSize);

        redrawing = true;
        core->retro_run();
        redrawing = false;

        core->retro_unserialize(state.data(), state.size());
        if (sram != nullptr) memcpy(sram, savedSram.data(), savedSram.size());
        // The state also brought back the colours it was captured with.
        Environment::getInstance().markVariablesDirty();
    }

    if (!video->rendersInVideoCallback()) video->renderFrame();
}

void LibretroDroid::captureRewindState() {
    // The size is cached: asking for it makes the core build a whole state.
    if (rewindStateSize == 0) rewindStateSize = core->retro_serialize_size();
    if (rewindStateSize == 0) return;

    rewindScratch.assign((rewindStateSize + sizeof(uint64_t) - 1) / sizeof(uint64_t), 0);
    if (!core->retro_serialize(rewindScratch.data(), rewindStateSize)) {
        // The state grew (e.g. the save type has just been detected): measure it again next time.
        rewindStateSize = 0;
        return;
    }
    rewindStoredSize = rewindStateSize;
    rewindBuffer.push(rewindScratch);
}

void LibretroDroid::stepRewind() {
    core->retro_unserialize(rewindBuffer.state().data(), rewindStoredSize);
    // One frame is emulated only to draw the restored state; its sound is dropped (see handleAudioCallback).
    core->retro_run();
    rewindBuffer.stepBack();
}

void LibretroDroid::setAudioEnabled(bool enabled) {
    audioEnabled = enabled;
}

void LibretroDroid::setShaderConfig(ShaderManager::Config shaderConfig) {
    fragmentShaderConfig = std::move(shaderConfig);
    if (video) {
        video->updateShaderType(fragmentShaderConfig);
    }
}

void LibretroDroid::handleVideoRefresh(
    const void *data,
    unsigned int width,
    unsigned int height,
    size_t pitch
) {
    if (!redrawing) clipBuffer.onFrame(data, width, height, pitch, Environment::getInstance().getPixelFormat());

    if (video) {
        video->onNewFrame(data, width, height, pitch);

        if (video->rendersInVideoCallback()) {
            video->renderFrame();
        }
    }
}

size_t LibretroDroid::handleAudioCallback(const int16_t *data, size_t frames) {
    if (audio && audioEnabled && !rewinding && !redrawing) {
        audio->write(data, frames);
    }
    // Sound at normal speed only: fast-forwarded sound would run ahead of the picture.
    if (!rewinding && !redrawing && frameSpeed == 1) clipBuffer.onAudio(data, frames);
    return frames;
}

int16_t LibretroDroid::handleSetInputState(
    unsigned int port,
    unsigned int device,
    unsigned int index,
    unsigned int id
) {
    if (input) {
        return input->getInputState(port, device, index, id);
    }
    return 0;
}

uintptr_t LibretroDroid::handleGetCurrentFrameBuffer() {
    if (video) {
        return video->getCurrentFramebuffer();
    }
    return 0;
}

void LibretroDroid::reset() {
    std::lock_guard<std::mutex> lock(coreLock);
    // A request queued just before the game was closed may still arrive.
    if (core == nullptr) return;

    core->retro_reset();
}

void LibretroDroid::requireCore() const {
    if (core == nullptr) throw std::runtime_error("No game is running");
}

std::vector<int8_t> LibretroDroid::serializeState() {
    std::lock_guard<std::mutex> lock(coreLock);
    requireCore();

    std::vector<int8_t> data(core->retro_serialize_size());
    // A failed state would otherwise be stored as if it were valid.
    if (data.empty() || !core->retro_serialize(data.data(), data.size())) {
        throw std::runtime_error("The core could not serialize its state");
    }
    return data;
}

void LibretroDroid::resetCheat() {
    std::lock_guard<std::mutex> lock(coreLock);
    // A request queued just before the game was closed may still arrive.
    if (core == nullptr) return;

    core->retro_cheat_reset();
}

void LibretroDroid::setCheat(unsigned index, bool enabled, const std::string& code) {
    std::lock_guard<std::mutex> lock(coreLock);
    // A request queued just before the game was closed may still arrive.
    if (core == nullptr) return;

    core->retro_cheat_set(index, enabled, code.c_str());
}

bool LibretroDroid::requiresVideoRefresh() const {
    return dirtyVideo;
}

void LibretroDroid::clearRequiresVideoRefresh() {
    dirtyVideo = false;
}

void LibretroDroid::afterGameLoad() {
    struct retro_system_av_info system_av_info {};
    core->retro_get_system_av_info(&system_av_info);

    fpsSync = std::make_unique<FPSSync>(system_av_info.timing.fps, screenRefreshRate);

    double inputSampleRate = system_av_info.timing.sample_rate * fpsSync->getTimeStretchFactor();
    clipBuffer.setSampleRate((unsigned) std::lround(system_av_info.timing.sample_rate));

    audio = std::make_unique<Audio>(
        (int32_t) std::lround(inputSampleRate),
        system_av_info.timing.fps,
        preferLowLatencyAudio
    );

    updateAudioSampleRateMultiplier();

    defaultAspectRatio = findDefaultAspectRatio(system_av_info);
}

float LibretroDroid::findDefaultAspectRatio(const retro_system_av_info& system_av_info) {
    float result = system_av_info.geometry.aspect_ratio;
    if (result < 0) {
        result =
            (float) system_av_info.geometry.base_width / (float) system_av_info.geometry.base_height;
    }
    return result;
}

void LibretroDroid::handleRumbleUpdates(const std::function<void(int, float, float)> &handler) {
    if (rumble && rumbleEnabled) {
        rumble->handleRumbleUpdates(handler);
    }
}

void LibretroDroid::setViewport(Rect viewportRect) {
    this->viewportRect = viewportRect;

    if (video != nullptr) {
        video->updateViewportSize(viewportRect);
    }
}

void LibretroDroid::setCrop(Rect crop) {
    this->cropRect = crop;

    if (video != nullptr) {
        video->updateCrop(crop);
    }
}

void LibretroDroid::setSecondScreen(ANativeWindow* window, Rect crop) {
    secondScreen.setCrop(crop);
    secondScreen.setWindow(window);
}

void LibretroDroid::refreshVideo() {
    std::lock_guard<std::mutex> lock(coreLock);
    if (core == nullptr || video == nullptr || video->rendersInVideoCallback()) return;
    video->renderFrame();
}

void LibretroDroid::onPointerEvent(float x, float y) {
    std::lock_guard<std::mutex> lock(coreLock);
    if (input) {
        bool inside = x >= 0.0F && x <= 1.0F && y >= 0.0F && y <= 1.0F;
        input->onMotionEvent(0, Input::MOTION_SOURCE_POINTER, inside ? x : -10.0F, inside ? y : -10.0F);
    }
}

void LibretroDroid::setViewportAlignment(unsigned int viewportAlignment) {
    this-> viewportAlignment = viewportAlignment;

    if (video) {
        this->video->updateViewportAlignment(viewportAlignment);
    }
}

} //namespace libretrodroid
