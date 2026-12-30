/* JE-8086 as an AAP (aap-core) instrument plugin.
 *
 * Wraps the existing engine (src/dsp/je8086_engine.cpp, mpc_engine_t) without
 * changing it:
 *  - stereo audio output (engine renders 44.1 kHz int16; converted to float
 *    and linearly resampled when the host rate differs),
 *  - MIDI2 (UMP) input down-converted to the 3-byte channel messages the
 *    engine accepts, including AAP parameter SysEx8,
 *  - all 180 JP-8000 parameters from jp8000_params.h exposed through the AAP
 *    parameters extension and applied via eng_set(),
 *  - state save/restore through the engine's own "state" key (eng_get/eng_set).
 *
 * The data directory (ROM in <dir>/roms, banks in <dir>/banks, favourites in
 * <dir>) is set from Java (Je8086Application) before instances are created.
 * No ROM ships with the plugin. GPL-3.0, same as the rest of the repo.
 */

#include <aap/android-audio-plugin.h>
#include <aap/ext/midi.h>
#include <aap/ext/parameters.h>
#include <aap/ext/plugin-info.h>
#include <aap/ext/state.h>

#include <jni.h>
#include <android/log.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "engine.h"
#include "jp8000_params.h"

#define JE_LOG_TAG "JE8086-AAP"
#define JE_LOGI(...) __android_log_print(ANDROID_LOG_INFO, JE_LOG_TAG, __VA_ARGS__)

namespace {

constexpr int kEngineSampleRate = 44100;

std::mutex g_data_dir_mutex;
std::string g_data_dir;

std::string data_dir() {
    std::lock_guard<std::mutex> lock(g_data_dir_mutex);
    return g_data_dir;
}

struct Instance {
    void *engine = nullptr;
    AndroidAudioPluginHost host{};
    std::string plugin_id;
    int32_t sample_rate = kEngineSampleRate;
    bool active = false;
    std::vector<int16_t> scratch;
    std::string cached_state;
};

Instance *self(AndroidAudioPlugin *plugin) {
    return static_cast<Instance *>(plugin->plugin_specific);
}

void ensure_engine(Instance *inst) {
    if (inst->engine)
        return;
    const std::string dir = data_dir();
    JE_LOGI("creating engine, data dir: %s", dir.c_str());
    inst->engine = mpc_engine()->create(dir.c_str());
}

void apply_parameter(Instance *inst, int32_t index, double plain_value) {
    if (!inst->engine || index < 0 || index >= JP_PARAM_COUNT)
        return;
    const jp_param_t &q = jp_params[index];
    long value = std::lround(plain_value);
    value = std::clamp<long>(value, q.vmin, q.vmax);
    // Enum parameters: eng_set() expects the option index, not the value.
    if (q.nopts > 0)
        value -= q.vmin;
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%ld", value);
    mpc_engine()->set(inst->engine, q.key, buf);
}

void forward_midi1(Instance *inst, uint8_t status, uint8_t data1, uint8_t data2) {
    if (!inst->engine)
        return;
    const uint8_t msg[3] = {status, data1, data2};
    const uint8_t type = status & 0xF0;
    const int len = (type == 0xC0 || type == 0xD0) ? 2 : 3;
    mpc_engine()->midi(inst->engine, msg, len);
}

int ump_word_count(uint32_t word) {
    switch (word >> 28) {
        case 0x0: case 0x1: case 0x2: case 0x6: case 0x7: return 1;
        case 0x3: case 0x4: case 0x8: case 0x9: case 0xA: return 2;
        case 0xB: case 0xC: return 3;
        default: return 4; // 0x5 SysEx8/MDS and reserved 128-bit types
    }
}

void process_ump(Instance *inst, const uint32_t *words, int word_count) {
    if (word_count < 1)
        return;
    const uint32_t w0 = words[0];
    const uint32_t message_type = w0 >> 28;

    if (message_type == 0x2) {
        // MIDI 1.0 channel voice: [2g][status][data1][data2]
        forward_midi1(inst, (w0 >> 16) & 0xFF, (w0 >> 8) & 0x7F, w0 & 0x7F);
        return;
    }
    if (message_type == 0x5 && word_count >= 4) {
        // AAP parameter change SysEx8.
        uint8_t group, channel, key, extra;
        uint16_t index;
        uint32_t transport;
        if (aapReadMidi2ParameterSysex8(&group, &channel, &key, &extra, &index, &transport,
                                        words[0], words[1], words[2], words[3]) &&
            index < JP_PARAM_COUNT) {
            const jp_param_t &q = jp_params[index];
            const double plain = aapParameterTransportUint32ToPlain(q.vmin, q.vmax, transport);
            apply_parameter(inst, index, plain);
        }
        return;
    }
    if (message_type != 0x4 || word_count < 2)
        return; // utility/JR timestamps and SysEx are not forwarded (v1)

    // MIDI 2.0 channel voice, down-converted to MIDI 1.0 for the engine.
    const uint8_t status = (w0 >> 16) & 0xFF;
    const uint8_t type = status & 0xF0;
    const uint8_t index = (w0 >> 8) & 0x7F;
    const uint32_t data = words[1];
    switch (type) {
        case 0x80: case 0x90: // note off/on: velocity is 16-bit at the top
            forward_midi1(inst, status, index, (data >> 25) & 0x7F);
            break;
        case 0xA0: // poly pressure
        case 0xB0: // control change
            forward_midi1(inst, status, index, (data >> 25) & 0x7F);
            break;
        case 0xC0: // program change: program in the top byte of data
            forward_midi1(inst, status, (data >> 24) & 0x7F, 0);
            break;
        case 0xD0: // channel pressure
            forward_midi1(inst, status, (data >> 25) & 0x7F, 0);
            break;
        case 0xE0: { // pitch bend: 32-bit -> 14-bit
            const uint32_t bend14 = data >> 18;
            forward_midi1(inst, status, bend14 & 0x7F, (bend14 >> 7) & 0x7F);
            break;
        }
        default:
            break; // NRPN/ACC/per-note: parameters arrive via SysEx8 instead
    }
}

void plugin_prepare(AndroidAudioPlugin *plugin, int32_t sample_rate, aap_buffer_t *) {
    Instance *inst = self(plugin);
    inst->sample_rate = sample_rate > 0 ? sample_rate : kEngineSampleRate;
    ensure_engine(inst);
}

void plugin_activate(AndroidAudioPlugin *plugin) {
    Instance *inst = self(plugin);
    ensure_engine(inst);
    inst->active = true;
}

void plugin_deactivate(AndroidAudioPlugin *plugin) {
    self(plugin)->active = false;
}

void plugin_process(AndroidAudioPlugin *plugin, aap_buffer_t *buffer,
                    int32_t frame_count, int64_t /*timeout_ns*/) {
    Instance *inst = self(plugin);
    if (!inst->active || !buffer || frame_count <= 0)
        return;
    ensure_engine(inst);

    // MIDI2 input (whole block first; no sample-accurate timing in v1).
    if (buffer->get_event_buffer) {
        auto *header = static_cast<AAPMidiBufferHeader *>(
            buffer->get_event_buffer(buffer, AAP_PORT_DIRECTION_INPUT, 0));
        if (header && header->length >= sizeof(uint32_t)) {
            const auto *words = reinterpret_cast<const uint32_t *>(header + 1);
            const int total_words = static_cast<int>(header->length / sizeof(uint32_t));
            for (int i = 0; i < total_words;) {
                const int count = ump_word_count(words[i]);
                if (i + count > total_words)
                    break;
                process_ump(inst, words + i, count);
                i += count;
            }
        }
    }

    if (!buffer->get_audio_channels || !buffer->get_audio_channel_count)
        return;
    const int32_t channels = buffer->get_audio_channel_count(buffer, AAP_PORT_DIRECTION_OUTPUT, 0);
    if (channels <= 0)
        return;
    float **outs = buffer->get_audio_channels(buffer, AAP_PORT_DIRECTION_OUTPUT, 0);
    if (!outs || !outs[0])
        return;
    float *out_l = outs[0];
    float *out_r = channels > 1 && outs[1] ? outs[1] : outs[0];

    if (!inst->engine) {
        std::fill(out_l, out_l + frame_count, 0.0f);
        if (out_r != out_l)
            std::fill(out_r, out_r + frame_count, 0.0f);
        return;
    }

    // Engine renders 44.1 kHz int16 stereo; resample linearly if needed.
    const double ratio = static_cast<double>(kEngineSampleRate) / inst->sample_rate;
    const int in_frames = static_cast<int>(std::ceil(frame_count * ratio)) + 2;
    if (static_cast<int>(inst->scratch.size()) < in_frames * 2)
        inst->scratch.resize(in_frames * 2);
    mpc_engine()->render(inst->engine, inst->scratch.data(), in_frames);

    for (int32_t i = 0; i < frame_count; i++) {
        const double pos = i * ratio;
        const int i0 = static_cast<int>(pos);
        const double frac = pos - i0;
        const int i1 = std::min(i0 + 1, in_frames - 1);
        const float l = static_cast<float>(
            (inst->scratch[i0 * 2] * (1.0 - frac) + inst->scratch[i1 * 2] * frac) / 32768.0);
        const float r = static_cast<float>(
            (inst->scratch[i0 * 2 + 1] * (1.0 - frac) + inst->scratch[i1 * 2 + 1] * frac) / 32768.0);
        out_l[i] = l;
        if (out_r != out_l)
            out_r[i] = r;
        else
            out_l[i] = (l + r) * 0.5f;
    }
}

aap_plugin_info_t plugin_get_plugin_info(AndroidAudioPlugin *plugin) {
    Instance *inst = self(plugin);
    auto *ext = static_cast<aap_host_plugin_info_extension_t *>(
        inst->host.get_extension(&inst->host, AAP_PLUGIN_INFO_EXTENSION_URI));
    if (ext && ext->get)
        return ext->get(ext, &inst->host, inst->plugin_id.c_str());
    return aap_plugin_info_t{};
}

// --- parameters extension -------------------------------------------------

int32_t params_get_count(aap_parameters_extension_t *, AndroidAudioPlugin *) {
    return JP_PARAM_COUNT;
}

aap_parameter_info_t params_get(aap_parameters_extension_t *, AndroidAudioPlugin *, int32_t index) {
    aap_parameter_info_t info{};
    if (index < 0 || index >= JP_PARAM_COUNT) {
        info.stable_id = -1;
        return info;
    }
    const jp_param_t &q = jp_params[index];
    info.stable_id = static_cast<int16_t>(index);
    std::snprintf(info.display_name, sizeof(info.display_name), "%s", q.key);
    std::snprintf(info.path, sizeof(info.path), "/JP-8000");
    info.min_value = q.vmin;
    info.max_value = q.vmax;
    info.default_value = q.def;
    info.per_note_enabled = false;
    return info;
}

double params_get_property(aap_parameters_extension_t *, AndroidAudioPlugin *,
                           int32_t parameter_id, int32_t property_id) {
    if (parameter_id < 0 || parameter_id >= JP_PARAM_COUNT)
        return 0;
    const jp_param_t &q = jp_params[parameter_id];
    switch (property_id) {
        case AAP_PARAMETER_PROPERTY_MIN_VALUE: return q.vmin;
        case AAP_PARAMETER_PROPERTY_MAX_VALUE: return q.vmax;
        case AAP_PARAMETER_PROPERTY_DEFAULT_VALUE: return q.def;
        case AAP_PARAMETER_PROPERTY_IS_DISCRETE: return q.nopts > 0 ? 1 : 0;
        case AAP_PARAMETER_PROPERTY_QUANTIZED_TYPE:
            return q.nopts > 0 ? AAP_PARAMETER_QUANTIZED_TYPE_INTEGER : 0;
        default: return 0;
    }
}

int32_t params_get_enum_count(aap_parameters_extension_t *, AndroidAudioPlugin *, int32_t) {
    return 0; // enum labels stay in the MPC skin table for now
}

aap_parameter_enum_t params_get_enum(aap_parameters_extension_t *, AndroidAudioPlugin *,
                                     int32_t, int32_t) {
    return aap_parameter_enum_t{};
}

aap_parameters_extension_t parameters_extension{
    nullptr, params_get_count, params_get, params_get_property,
    params_get_enum_count, params_get_enum};

// --- state extension --------------------------------------------------------

std::string read_engine_state(Instance *inst) {
    if (!inst->engine)
        return {};
    std::vector<char> buf(512 * 1024);
    const int written = mpc_engine()->get(inst->engine, "state", buf.data(),
                                          static_cast<int>(buf.size()));
    if (written <= 0)
        return {};
    return std::string(buf.data(), std::min<size_t>(written, buf.size() - 1));
}

size_t state_get_size(aap_state_extension_t *, AndroidAudioPlugin *plugin) {
    Instance *inst = self(plugin);
    ensure_engine(inst);
    inst->cached_state = read_engine_state(inst);
    return inst->cached_state.size() + 1;
}

void state_get(aap_state_extension_t *, AndroidAudioPlugin *plugin, aap_state_t *destination) {
    Instance *inst = self(plugin);
    if (inst->cached_state.empty()) {
        ensure_engine(inst);
        inst->cached_state = read_engine_state(inst);
    }
    if (!destination || !destination->data)
        return;
    const size_t size = std::min(destination->data_size, inst->cached_state.size() + 1);
    std::memcpy(destination->data, inst->cached_state.c_str(), size);
    destination->data_size = size;
}

void state_set(aap_state_extension_t *, AndroidAudioPlugin *plugin, aap_state_t *source) {
    Instance *inst = self(plugin);
    ensure_engine(inst);
    if (!inst->engine || !source || !source->data || source->data_size == 0)
        return;
    std::string json(static_cast<const char *>(source->data), source->data_size);
    mpc_engine()->set(inst->engine, "state", json.c_str());
}

aap_state_extension_t state_extension{nullptr, state_get_size, state_get, state_set};

// --- MIDI extension -----------------------------------------------------------

aap_midi_mapping_policy midi_get_mapping_policy(aap_midi_extension_t *, AndroidAudioPlugin *) {
    // The engine consumes CC (bank select) and program change itself, so the
    // host must not remap them to parameters/presets.
    return static_cast<aap_midi_mapping_policy>(
        AAP_PARAMETERS_MAPPING_POLICY_CC | AAP_PARAMETERS_MAPPING_POLICY_PROGRAM);
}

aap_midi_extension_t midi_extension{nullptr, midi_get_mapping_policy};

void *plugin_get_extension(AndroidAudioPlugin *, const char *uri) {
    if (std::strcmp(uri, AAP_PARAMETERS_EXTENSION_URI) == 0)
        return &parameters_extension;
    if (std::strcmp(uri, AAP_STATE_EXTENSION_URI) == 0)
        return &state_extension;
    if (std::strcmp(uri, AAP_MIDI_EXTENSION_URI) == 0)
        return &midi_extension;
    return nullptr;
}

AndroidAudioPlugin *plugin_instantiate(AndroidAudioPluginFactory *,
                                       const char *plugin_unique_id,
                                       AndroidAudioPluginHost *host) {
    auto *inst = new Instance();
    inst->host = *host;
    inst->plugin_id = plugin_unique_id ? plugin_unique_id : "";
    return new AndroidAudioPlugin{
        inst,
        plugin_prepare,
        plugin_activate,
        plugin_process,
        plugin_deactivate,
        plugin_get_extension,
        plugin_get_plugin_info,
    };
}

void plugin_release(AndroidAudioPluginFactory *, AndroidAudioPlugin *plugin) {
    Instance *inst = self(plugin);
    if (inst->engine)
        mpc_engine()->destroy(inst->engine);
    delete inst;
    delete plugin;
}

AndroidAudioPluginFactory factory{plugin_instantiate, plugin_release, nullptr};

} // namespace

extern "C" {

AAP_PUBLIC_API AndroidAudioPluginFactory *GetAndroidAudioPluginFactory() {
    return &factory;
}

JNIEXPORT void JNICALL
Java_org_bodriodroid_je8086_Je8086Application_nativeSetDataDir(JNIEnv *env, jclass, jstring path) {
    const char *chars = env->GetStringUTFChars(path, nullptr);
    if (chars) {
        std::lock_guard<std::mutex> lock(g_data_dir_mutex);
        g_data_dir = chars;
        env->ReleaseStringUTFChars(path, chars);
    }
}

} // extern "C"
