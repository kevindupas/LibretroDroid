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

package com.swordfish.libretrodroid;

import java.util.List;

public class LibretroDroid {

    static {
        System.loadLibrary("libretrodroid");
    }

    public static final int MOTION_SOURCE_DPAD = 0;
    public static final int MOTION_SOURCE_ANALOG_LEFT = 1;
    public static final int MOTION_SOURCE_ANALOG_RIGHT = 2;
    public static final int MOTION_SOURCE_POINTER = 3;

    public static final int SHADER_DEFAULT = 0;
    public static final int SHADER_CRT = 1;
    public static final int SHADER_LCD = 2;
    public static final int SHADER_SHARP = 3;
    public static final int SHADER_UPSCALE_CUT = 4;
    public static final int SHADER_UPSCALE_CUT2 = 5;
    public static final int SHADER_UPSCALE_CUT3 = 6;

    public static final String SHADER_UPSCALE_CUT_PARAM_USE_DYNAMIC_BLEND = "USE_DYNAMIC_BLEND";
    public static final String SHADER_UPSCALE_CUT_PARAM_BLEND_MIN_CONTRAST_EDGE = "BLEND_MIN_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT_PARAM_BLEND_MAX_CONTRAST_EDGE = "BLEND_MAX_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT_PARAM_BLEND_MIN_SHARPNESS = "BLEND_MIN_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT_PARAM_BLEND_MAX_SHARPNESS = "BLEND_MAX_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT_PARAM_STATIC_BLEND_SHARPNESS = "STATIC_BLEND_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT_PARAM_EDGE_USE_FAST_LUMA = "EDGE_USE_FAST_LUMA";
    public static final String SHADER_UPSCALE_CUT_PARAM_EDGE_MIN_VALUE = "EDGE_MIN_VALUE";
    public static final String SHADER_UPSCALE_CUT_PARAM_EDGE_MIN_CONTRAST = "EDGE_MIN_CONTRAST";

    public static final String SHADER_UPSCALE_CUT2_PARAM_USE_DYNAMIC_BLEND = "USE_DYNAMIC_BLEND";
    public static final String SHADER_UPSCALE_CUT2_PARAM_BLEND_MIN_CONTRAST_EDGE = "BLEND_MIN_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT2_PARAM_BLEND_MAX_CONTRAST_EDGE = "BLEND_MAX_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT2_PARAM_BLEND_MIN_SHARPNESS = "BLEND_MIN_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT2_PARAM_BLEND_MAX_SHARPNESS = "BLEND_MAX_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT2_PARAM_STATIC_BLEND_SHARPNESS = "STATIC_BLEND_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT2_PARAM_EDGE_USE_FAST_LUMA = "EDGE_USE_FAST_LUMA";
    public static final String SHADER_UPSCALE_CUT2_PARAM_SOFT_EDGES_SHARPENING = "SOFT_EDGES_SHARPENING";
    public static final String SHADER_UPSCALE_CUT2_PARAM_SOFT_EDGES_SHARPENING_AMOUNT = "SOFT_EDGES_SHARPENING_AMOUNT";
    public static final String SHADER_UPSCALE_CUT2_PARAM_HARD_EDGES_SEARCH_MAX_ERROR = "HARD_EDGES_SEARCH_MAX_ERROR";

    public static final String SHADER_UPSCALE_CUT3_PARAM_USE_DYNAMIC_BLEND = "USE_DYNAMIC_BLEND";
    public static final String SHADER_UPSCALE_CUT3_PARAM_BLEND_MIN_CONTRAST_EDGE = "BLEND_MIN_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT3_PARAM_BLEND_MAX_CONTRAST_EDGE = "BLEND_MAX_CONTRAST_EDGE";
    public static final String SHADER_UPSCALE_CUT3_PARAM_BLEND_MIN_SHARPNESS = "BLEND_MIN_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT3_PARAM_BLEND_MAX_SHARPNESS = "BLEND_MAX_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT3_PARAM_STATIC_BLEND_SHARPNESS = "STATIC_BLEND_SHARPNESS";
    public static final String SHADER_UPSCALE_CUT3_PARAM_EDGE_USE_FAST_LUMA = "EDGE_USE_FAST_LUMA";
    public static final String SHADER_UPSCALE_CUT3_PARAM_SOFT_EDGES_SHARPENING = "SOFT_EDGES_SHARPENING";
    public static final String SHADER_UPSCALE_CUT3_PARAM_SOFT_EDGES_SHARPENING_AMOUNT = "SOFT_EDGES_SHARPENING_AMOUNT";
    public static final String SHADER_UPSCALE_CUT3_PARAM_HARD_EDGES_SEARCH_MAX_ERROR = "HARD_EDGES_SEARCH_MAX_ERROR";
    public static final String SHADER_UPSCALE_CUT3_PARAM_HARD_EDGES_SEARCH_MAX_DISTANCE = "HARD_EDGES_SEARCH_MAX_DISTANCE";

    public static final int ERROR_LOAD_LIBRARY = 0;
    public static final int ERROR_LOAD_GAME = 1;
    public static final int ERROR_GL_NOT_COMPATIBLE = 2;
    public static final int ERROR_SERIALIZATION = 3;
    public static final int ERROR_CHEAT = 4;
    public static final int ERROR_GENERIC = -1;

    public static native void create(
        int GLESVersion,
        String coreFilePath,
        String systemDir,
        String savesDir,
        Variable[] variables,
        GLRetroShader shaderConfig,
        float refreshRate,
        boolean preferLowLatencyAudio,
        boolean enableVirtualFileSystem,
        boolean enableMicrophone,
        boolean skipDuplicateFrames,
        ImmersiveMode immersiveMode,
        String language
    );

    public static native void loadGameFromPath(String gameFilePath);
    public static native void loadGameFromBytes(byte[] gameFileBytes);
    public static native void loadGameFromVirtualFiles(List<DetachedVirtualFile> virtualFiles);
    public static native void resume();

    public static native void onSurfaceCreated();
    public static native void onSurfaceChanged(int width, int height);

    public static native void pause();
    public static native void destroy();

    public static native void step(GLRetroView retroView);

    public static native void reset();

    public static native void setRumbleEnabled(boolean enabled);
    public static native void setFrameSpeed(int speed);

    /** Sensors the core asked for: mask of {@link #SENSOR_ACCELEROMETER}, {@link #SENSOR_GYROSCOPE}, {@link #SENSOR_ILLUMINANCE}. Any thread. */
    public static native int getEnabledSensors();
    /** Latest reading for a libretro sensor id (SENSOR_ID_ constants). Any thread. */
    public static native void setSensorValue(int id, float value);

    public static final int SENSOR_ACCELEROMETER = 1;
    public static final int SENSOR_GYROSCOPE = 2;
    public static final int SENSOR_ILLUMINANCE = 4;

    public static final int SENSOR_ID_ACCELEROMETER_X = 0;
    public static final int SENSOR_ID_ACCELEROMETER_Y = 1;
    public static final int SENSOR_ID_ACCELEROMETER_Z = 2;
    public static final int SENSOR_ID_GYROSCOPE_X = 3;
    public static final int SENSOR_ID_GYROSCOPE_Y = 4;
    public static final int SENSOR_ID_GYROSCOPE_Z = 5;
    public static final int SENSOR_ID_ILLUMINANCE = 6;
    public static native void setAudioEnabled(boolean enabled);
    public static native void setRewindCapacity(int bytes);
    public static native void setRewinding(boolean enabled);

    // RetroAchievements. The native side queues web requests and events; the caller sends the
    // requests, hands the answers back, and reads the events. Texts are UTF-8 JSON. Any thread.
    public static native void raLogin(String username, String secret, boolean password);
    public static native void raLogout();
    /** After the game is loaded. [hash]: MD5 of the ROM. [consoleId]: 4 Game Boy, 5 Advance, 6 Color. */
    public static native void raLoadGame(String hash, int consoleId);
    /** Which of these ROM hashes have achievements on the console, and the user's progress. Answers with a "library" event. */
    public static native void raSyncLibrary(int consoleId, String[] hashes);
    /** Achievements of a game and the user's unlocks, without loading it. Answers with a "gameinfo" event. */
    public static native void raFetchGame(int raGameId);
    /** RetroAchievements hash of a ROM file, as UTF-8; empty when it cannot be computed. Reads the file: call off the main thread. */
    public static native byte[] raHashFile(int consoleId, String path);
    public static native void raIdle();
    public static native byte[] raTakeRequests();
    /** [status]: HTTP status, or 0 when the server could not be reached. */
    public static native void raRespond(int id, int status, byte[] body);
    public static native byte[] raTakeEvents();
    public static native byte[] raSnapshot();
    public static native byte[] raUserAgentClause();

    /** Keeps the last thirty seconds of the game for a video clip. */
    public static native void setClipEnabled(boolean enabled);
    /** frames, width, height, sample rate, stereo audio frames. Read while the game is paused. */
    public static native long[] getClipInfo();
    /** Frame [index] (oldest first) as RGB565 into a direct buffer; its time in microseconds, or -1. */
    public static native long readClipFrame(int index, java.nio.ByteBuffer buffer);
    /** Newest stereo frames (16-bit, native order) into a direct buffer; how many were written. */
    public static native int readClipAudio(java.nio.ByteBuffer buffer, int maxFrames);
    public static native void redraw();
    public static native void setAmbient(boolean enabled, float cornerRadius);
    public static native void setShaderConfig(GLRetroShader shader);
    public static native void setViewport(float x, float y, float width, float height);
    public static native void setViewportAlignment(int viewportAlignment);
    /** NewGBA: part of the frame drawn on the main surface (0..1, origin at the top left of the picture). */
    public static native void setCrop(float x, float y, float width, float height);
    /** NewGBA: a second window showing another part of the frame; a null surface removes it. Any thread. */
    public static native void setSecondScreen(android.view.Surface surface, float x, float y, float width, float height);
    /** NewGBA: pointer position in the whole frame (0..1); outside means released. */
    public static native void onPointerEvent(float x, float y);
    /** NewGBA: draws the last frame again (GL thread), for a second screen that appeared while paused. */
    public static native void refreshVideo();

    public static native byte[] serializeState();
    public static native boolean unserializeState(byte[] state);

    public static native void setCheat(int index, boolean enable, String code);
    public static native void resetCheat();

    public static native byte[] serializeSRAM();
    public static native boolean unserializeSRAM(byte[] sram);

    public static native void updateVariable(Variable variable);
    public static native Variable[] getVariables();

    public static native int availableDisks();
    public static native int currentDisk();
    public static native void changeDisk(int index);

    public static native void onMotionEvent(int port, int motionSource, float xAxis, float yAxis);
    public static native void onTouchEvent(float xAxis, float yAxis);

    public static native void onKeyEvent(int port, int action, int keyCode);

    public static native void refreshAspectRatio();

    public static native Controller[][] getControllers();
    public static native void setControllerType(int port, int type);
}
