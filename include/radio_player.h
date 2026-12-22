#pragma once

#include <Arduino.h>
#include "app_types.h"

/**
 * RadioPlayer streams HTTP/ICY MP3 Internet Radio stations over Wi-Fi
 * directly through M5Unified's M5.Speaker (ES8311 codec + AW8737A 1W amp).
 */
class RadioPlayer {
public:
    bool startStation(const RadioStationConfig& station, uint8_t volume, RuntimeState& state);
    void stop(RuntimeState& state);
    void loop(RuntimeState& state);

    bool isPlaying() const { return _playing; }
    void setVolume(uint8_t volume);

private:
    bool _playing = false;
    void* _src = nullptr;     // AudioFileSourceICYStream*
    void* _buff = nullptr;    // AudioFileSourceBuffer*
    void* _out = nullptr;     // AudioOutputM5Speaker*
    void* _mp3 = nullptr;     // AudioGeneratorMP3*
    uint8_t* _psramBuf = nullptr;
};
