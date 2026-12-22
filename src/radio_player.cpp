#include "radio_player.h"

#include <M5Unified.h>
#include <AudioFileSourceBuffer.h>
#include <AudioFileSourceICYStream.h>
#include <AudioGeneratorMP3.h>
#include <AudioOutput.h>

// Official M5Unified AudioOutput adapter: streams decoded PCM into M5.Speaker
// so M5Unified manages ES8311 codec, AW8737A amplifier (GPIO46), and I2S cleanly.
class AudioOutputM5Speaker : public AudioOutput {
public:
    explicit AudioOutputM5Speaker(m5::Speaker_Class* m5sound, uint8_t virtual_sound_channel = 0)
        : _m5sound(m5sound), _virtual_ch(virtual_sound_channel) {}

    ~AudioOutputM5Speaker() override { stop(); }

    bool begin() override { return true; }

    bool ConsumeSample(int16_t sample[2]) override {
        if (_tri_buffer_index < tri_buf_size) {
            _tri_buffer[_tri_index][_tri_buffer_index]     = sample[0];
            _tri_buffer[_tri_index][_tri_buffer_index + 1] = sample[1];
            _tri_buffer_index += 2;
            return true;
        }
        flush();
        return false;
    }

    void flush() override {
        if (_tri_buffer_index) {
            _m5sound->playRaw(_tri_buffer[_tri_index], _tri_buffer_index, hertz, true, 1, _virtual_ch);
            _tri_index = (_tri_index < 2) ? (_tri_index + 1) : 0;
            _tri_buffer_index = 0;
        }
    }

    bool stop() override {
        flush();
        _m5sound->stop(_virtual_ch);
        return true;
    }

private:
    m5::Speaker_Class* _m5sound;
    uint8_t _virtual_ch;
    static constexpr size_t tri_buf_size = 1536;
    int16_t _tri_buffer[3][tri_buf_size];
    size_t _tri_buffer_index = 0;
    size_t _tri_index = 0;
};

static RuntimeState* g_radioState = nullptr;

static void icyMetadataCallback(void* cbData, const char* type, bool isUnicode, const char* str) {
    (void)cbData;
    (void)isUnicode;
    if (g_radioState && str && strlen(str) > 0 && strcmp(type, "StreamTitle") == 0) {
        strncpy(g_radioState->radio_meta, str, sizeof(g_radioState->radio_meta) - 1);
        g_radioState->radio_meta[sizeof(g_radioState->radio_meta) - 1] = '\0';
        Serial.printf("[RADIO] Now Playing: %s\n", g_radioState->radio_meta);
    }
}

bool RadioPlayer::startStation(const RadioStationConfig& station, uint8_t volume, RuntimeState& state) {
    stop(state);

    if (strlen(station.url) < 8) return false;
    g_radioState = &state;

    // Initialize speaker cleanly via M5Unified (enables ES8311 + AW8737A GPIO46)
    auto spkCfg = M5.Speaker.config();
    spkCfg.sample_rate = 44100;
    spkCfg.task_pinned_core = 1;
    spkCfg.dma_buf_len = 256;
    spkCfg.dma_buf_count = 16;
    M5.Speaker.config(spkCfg);
    M5.Speaker.begin();
    M5.Speaker.setVolume(volume);

    // Allocate 32 KB streaming ring buffer in PSRAM for smooth jitter-free playback
    _psramBuf = (uint8_t*)ps_malloc(32768);
    if (!_psramBuf) {
        Serial.println("[RADIO] PSRAM buffer alloc failed");
        return false;
    }

    auto* src  = new AudioFileSourceICYStream(station.url);
    src->RegisterMetadataCB(icyMetadataCallback, nullptr);
    auto* buff = new AudioFileSourceBuffer(src, _psramBuf, 32768);
    auto* out  = new AudioOutputM5Speaker(&M5.Speaker, 0);
    auto* mp3  = new AudioGeneratorMP3();

    _src  = src;
    _buff = buff;
    _out  = out;
    _mp3  = mp3;

    if (!mp3->begin(buff, out)) {
        Serial.printf("[RADIO] Failed to start stream: %s\n", station.url);
        stop(state);
        strncpy(state.radio_status, "Stream error", sizeof(state.radio_status) - 1);
        return false;
    }

    _playing = true;
    state.radio_playing = true;
    strncpy(state.radio_status, "Playing", sizeof(state.radio_status) - 1);
    state.radio_meta[0] = '\0';
    Serial.printf("[RADIO] Streaming %s (%s)\n", station.name, station.url);
    return true;
}

void RadioPlayer::loop(RuntimeState& state) {
    if (!_playing || !_mp3) return;
    auto* mp3 = static_cast<AudioGeneratorMP3*>(_mp3);
    if (mp3->isRunning()) {
        if (!mp3->loop()) {
            Serial.println("[RADIO] Stream ended");
            stop(state);
        }
    } else {
        stop(state);
    }
}

void RadioPlayer::setVolume(uint8_t volume) {
    M5.Speaker.setVolume(volume);
}

void RadioPlayer::stop(RuntimeState& state) {
    if (_mp3) {
        auto* mp3 = static_cast<AudioGeneratorMP3*>(_mp3);
        if (mp3->isRunning()) mp3->stop();
        delete mp3;
        _mp3 = nullptr;
    }
    if (_out) {
        delete static_cast<AudioOutputM5Speaker*>(_out);
        _out = nullptr;
    }
    if (_buff) {
        delete static_cast<AudioFileSourceBuffer*>(_buff);
        _buff = nullptr;
    }
    if (_src) {
        delete static_cast<AudioFileSourceICYStream*>(_src);
        _src = nullptr;
    }
    if (_psramBuf) {
        free(_psramBuf);
        _psramBuf = nullptr;
    }
    M5.Speaker.stop();
    _playing = false;
    state.radio_playing = false;
    strncpy(state.radio_status, "Stopped", sizeof(state.radio_status) - 1);
}
