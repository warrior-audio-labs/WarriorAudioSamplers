#include "plugin.hpp"
#include "Sample.hpp"
#include "ClipboardPath.hpp"
#include <osdialog.h>
#include <algorithm>
#include <array>
#include <cmath>

// Standard module-menu shortcut fallback for keyboard/RackAccess users.
// RackAccess normally handles Command+Enter (Control+Enter on macOS); if its
// key hook is inactive or throws while building a menu, Rack's own key
// dispatch reaches the module widget and opens the same context menu.
static bool warriorIsModuleMenuKey(int key, int mods, int action) {
	if (action != GLFW_PRESS || (key != GLFW_KEY_ENTER && key != GLFW_KEY_KP_ENTER))
		return false;
	int m = mods & RACK_MOD_MASK;
	if (m == RACK_MOD_CTRL)
		return true;
#if defined ARCH_MAC
	if (m == GLFW_MOD_CONTROL)
		return true;
#endif
	return false;
}


struct MelodySampler : Module {
	static constexpr int NUM_SLOTS = 8;
	static constexpr int MAX_VOICES = 8;

	enum ParamId {
		ENUMS(ROOT_PARAM, NUM_SLOTS),
		ENUMS(TRACK_PARAM, NUM_SLOTS),
		ENUMS(LOOP_PARAM, NUM_SLOTS),
		ENUMS(START_PARAM, NUM_SLOTS),
		ENUMS(END_PARAM, NUM_SLOTS),
		ENUMS(CROSSFADE_PARAM, NUM_SLOTS),
		ENUMS(REVERSE_PARAM, NUM_SLOTS),
		ENUMS(VOLUME_PARAM, NUM_SLOTS),
		ENUMS(MUTE_PARAM, NUM_SLOTS),
		ENUMS(ATTACK_PARAM, NUM_SLOTS),
		ENUMS(DECAY_PARAM, NUM_SLOTS),
		ENUMS(SUSTAIN_PARAM, NUM_SLOTS),
		ENUMS(RELEASE_PARAM, NUM_SLOTS),
		ENUMS(POLY_PARAM, NUM_SLOTS),
		ENUMS(STRETCH_PARAM, NUM_SLOTS),
		POLYPHONY_PARAM,
		HQ_PARAM,
		PARAMS_LEN
	};
	enum InputId {
		ENUMS(PITCH_INPUT, NUM_SLOTS),
		ENUMS(GATE_INPUT, NUM_SLOTS),
		ENUMS(VEL_INPUT, NUM_SLOTS),
		ENUMS(VOLUME_CV_INPUT, NUM_SLOTS),
		ENUMS(START_CV_INPUT, NUM_SLOTS),
		ENUMS(END_CV_INPUT, NUM_SLOTS),
		ENUMS(ATTACK_CV_INPUT, NUM_SLOTS),
		ENUMS(DECAY_CV_INPUT, NUM_SLOTS),
		ENUMS(SUSTAIN_CV_INPUT, NUM_SLOTS),
		ENUMS(RELEASE_CV_INPUT, NUM_SLOTS),
		ENUMS(CROSSFADE_CV_INPUT, NUM_SLOTS),
		ENUMS(MUTE_CV_INPUT, NUM_SLOTS),
		ENUMS(REVERSE_CV_INPUT, NUM_SLOTS),
		ENUMS(LOOP_CV_INPUT, NUM_SLOTS),
		ENUMS(ROOT_CV_INPUT, NUM_SLOTS),
		ENUMS(TRACK_CV_INPUT, NUM_SLOTS),
		ENUMS(POLY_CV_INPUT, NUM_SLOTS),
		ENUMS(HQ_CV_INPUT, NUM_SLOTS),
		ENUMS(STRETCH_CV_INPUT, NUM_SLOTS),
		INPUTS_LEN
	};
	enum OutputId {
		ENUMS(OUT_OUTPUT, NUM_SLOTS),
		MIX_LEFT_OUTPUT,
		MIX_RIGHT_OUTPUT,
		OUTPUTS_LEN
	};
	enum LightId {
		LIGHTS_LEN
	};

	struct Voice {
		bool active = false;
		bool gate = false;
		double phase = 0.0;      // time position in source frames
		double grainPhase = 0.0;  // phase inside current grain
		double grainPhase2 = 0.0; // phase inside second grain
		double grainStart2 = 0.0;
		int grainAge = 0;
		int grainSize = 1024;
		float env = 0.f;
		float vel = 1.f;
		int midiNote = 60;
		enum Stage { Idle, Attack, Decay, Sustain, Release } stage = Idle;
	};

	struct SlotState {
		std::shared_ptr<SampleBuffer> buffer;
		Voice voices[MAX_VOICES];
		int nextVoice = 0;
		dsp::SchmittTrigger gateTrigger;
		float lastGateV = 0.f;
	};

	SlotState slots[NUM_SLOTS];
	std::mutex sampleMutex;

	MelodySampler() {
		config(PARAMS_LEN, INPUTS_LEN, OUTPUTS_LEN, LIGHTS_LEN);
		for (int i = 0; i < NUM_SLOTS; i++) {
			configParam(ROOT_PARAM + i, 0.f, 127.f, 60.f, string::f("Slot %d Root Note", i + 1), " MIDI");
			getParamQuantity(ROOT_PARAM + i)->snapEnabled = true;
			configParam(TRACK_PARAM + i, 0.f, 1.f, 1.f, string::f("Slot %d Pitch Tracking", i + 1), "%", 0.f, 100.f);
			configSwitch(LOOP_PARAM + i, 0.f, 1.f, 0.f, string::f("Slot %d Loop", i + 1), {"Off", "On"});
			configParam(START_PARAM + i, 0.f, 1.f, 0.f, string::f("Slot %d Start", i + 1), "%", 0.f, 100.f);
			configParam(END_PARAM + i, 0.f, 1.f, 1.f, string::f("Slot %d End", i + 1), "%", 0.f, 100.f);
			configParam(CROSSFADE_PARAM + i, 0.f, 1.f, 0.f, string::f("Slot %d Crossfade", i + 1), "%", 0.f, 100.f);
			configSwitch(REVERSE_PARAM + i, 0.f, 1.f, 0.f, string::f("Slot %d Reverse", i + 1), {"Off", "On"});
			configParam(VOLUME_PARAM + i, 0.f, 2.f, 1.f, string::f("Slot %d Volume", i + 1), "", 2.f, 60.f);
			configSwitch(MUTE_PARAM + i, 0.f, 1.f, 0.f, string::f("Slot %d Mute", i + 1), {"Off", "On"});
			configParam(ATTACK_PARAM + i, 0.f, 5.f, 0.01f, string::f("Slot %d Attack", i + 1), " s");
			configParam(DECAY_PARAM + i, 0.f, 5.f, 0.1f, string::f("Slot %d Decay", i + 1), " s");
			configParam(SUSTAIN_PARAM + i, 0.f, 1.f, 1.f, string::f("Slot %d Sustain", i + 1), "%", 0.f, 100.f);
			configParam(RELEASE_PARAM + i, 0.f, 5.f, 0.2f, string::f("Slot %d Release", i + 1), " s");
			configParam(POLY_PARAM + i, 1.f, (float)MAX_VOICES, 1.f, string::f("Slot %d Polyphony", i + 1));
			getParamQuantity(POLY_PARAM + i)->snapEnabled = true;
			configParam(STRETCH_PARAM + i, 0.25f, 4.f, 1.f, string::f("Slot %d Time Stretch", i + 1), "x");

			configInput(PITCH_INPUT + i, string::f("Slot %d Pitch CV", i + 1));
			configInput(GATE_INPUT + i, string::f("Slot %d Gate", i + 1));
			configInput(VEL_INPUT + i, string::f("Slot %d Velocity CV", i + 1));
			configInput(VOLUME_CV_INPUT + i, string::f("Slot %d Volume CV", i + 1));
			configInput(START_CV_INPUT + i, string::f("Slot %d Start CV", i + 1));
			configInput(END_CV_INPUT + i, string::f("Slot %d End CV", i + 1));
			configInput(ATTACK_CV_INPUT + i, string::f("Slot %d Attack CV", i + 1));
			configInput(DECAY_CV_INPUT + i, string::f("Slot %d Decay CV", i + 1));
			configInput(SUSTAIN_CV_INPUT + i, string::f("Slot %d Sustain CV", i + 1));
			configInput(RELEASE_CV_INPUT + i, string::f("Slot %d Release CV", i + 1));
			configInput(CROSSFADE_CV_INPUT + i, string::f("Slot %d Crossfade CV", i + 1));
			configInput(MUTE_CV_INPUT + i, string::f("Slot %d Mute CV", i + 1));
			configInput(REVERSE_CV_INPUT + i, string::f("Slot %d Reverse CV", i + 1));
			configInput(LOOP_CV_INPUT + i, string::f("Slot %d Loop CV", i + 1));
			configInput(ROOT_CV_INPUT + i, string::f("Slot %d Root Note CV", i + 1));
			configInput(TRACK_CV_INPUT + i, string::f("Slot %d Pitch Tracking CV", i + 1));
			configInput(POLY_CV_INPUT + i, string::f("Slot %d Polyphony CV", i + 1));
			configInput(HQ_CV_INPUT + i, string::f("Slot %d High Quality CV", i + 1));
			configInput(STRETCH_CV_INPUT + i, string::f("Slot %d Time Stretch CV", i + 1));
			configOutput(OUT_OUTPUT + i, string::f("Slot %d Audio", i + 1));
		}
		configParam(POLYPHONY_PARAM, 1.f, (float)MAX_VOICES, 1.f, "Polyphony");
		getParamQuantity(POLYPHONY_PARAM)->snapEnabled = true;
		configSwitch(HQ_PARAM, 0.f, 1.f, 0.f, "High Quality", {"Off", "On"});
		configOutput(MIX_LEFT_OUTPUT, "Mix Left");
		configOutput(MIX_RIGHT_OUTPUT, "Mix Right");
	}

	void loadSlot(int slot, const std::string& path) {
		auto buf = SampleBuffer::load(path);
		std::lock_guard<std::mutex> lock(sampleMutex);
		if (slot < 0 || slot >= NUM_SLOTS) return;
		slots[slot].buffer = buf;
		for (auto& v : slots[slot].voices) { v = Voice(); }
	}

	void clearSlot(int slot) {
		std::lock_guard<std::mutex> lock(sampleMutex);
		if (slot < 0 || slot >= NUM_SLOTS) return;
		slots[slot].buffer.reset();
		for (auto& v : slots[slot].voices) { v = Voice(); }
	}

	Voice* allocVoice(SlotState& slot, int maxVoices) {
		// find free
		for (int i = 0; i < maxVoices; i++) {
			int idx = (slot.nextVoice + i) % maxVoices;
			if (!slot.voices[idx].active && slot.voices[idx].stage == Voice::Idle) {
				slot.nextVoice = (idx + 1) % maxVoices;
				return &slot.voices[idx];
			}
		}
		// steal oldest
		int idx = slot.nextVoice % maxVoices;
		slot.nextVoice = (idx + 1) % maxVoices;
		return &slot.voices[idx];
	}

	void process(const ProcessArgs& args) override {
		float mixL = 0.f;
		float mixR = 0.f;
		int globalPoly = clamp((int)std::round(params[POLYPHONY_PARAM].getValue()), 1, MAX_VOICES);
		bool globalHq = params[HQ_PARAM].getValue() > 0.5f;

		for (int i = 0; i < NUM_SLOTS; i++) {
			std::shared_ptr<SampleBuffer> buffer;
			{
				std::lock_guard<std::mutex> lock(sampleMutex);
				buffer = slots[i].buffer;
			}
			float outL = 0.f;
			float outR = 0.f;
			bool muted = params[MUTE_PARAM + i].getValue() > 0.5f || (inputs[MUTE_CV_INPUT + i].isConnected() && inputs[MUTE_CV_INPUT + i].getVoltage() >= 1.f);
			float volume = clamp(params[VOLUME_PARAM + i].getValue() + (inputs[VOLUME_CV_INPUT + i].isConnected() ? inputs[VOLUME_CV_INPUT + i].getVoltage() * 0.2f : 0.f), 0.f, 2.f);
			float root = clamp(params[ROOT_PARAM + i].getValue() + (inputs[ROOT_CV_INPUT + i].isConnected() ? inputs[ROOT_CV_INPUT + i].getVoltage() * 12.f : 0.f), 0.f, 127.f);
			float track = clamp(params[TRACK_PARAM + i].getValue() + (inputs[TRACK_CV_INPUT + i].isConnected() ? inputs[TRACK_CV_INPUT + i].getVoltage() / 10.f : 0.f), 0.f, 1.f);
			bool loop = (params[LOOP_PARAM + i].getValue() > 0.5f) || (inputs[LOOP_CV_INPUT + i].isConnected() && inputs[LOOP_CV_INPUT + i].getVoltage() >= 1.f);
			bool reverse = (params[REVERSE_PARAM + i].getValue() > 0.5f) || (inputs[REVERSE_CV_INPUT + i].isConnected() && inputs[REVERSE_CV_INPUT + i].getVoltage() >= 1.f);
			int poly = clamp((int)std::round(params[POLY_PARAM + i].getValue() + (inputs[POLY_CV_INPUT + i].isConnected() ? inputs[POLY_CV_INPUT + i].getVoltage() : 0.f)), 1, MAX_VOICES);
			if (poly <= 1) poly = globalPoly;
			bool hq = globalHq || (inputs[HQ_CV_INPUT + i].isConnected() && inputs[HQ_CV_INPUT + i].getVoltage() >= 1.f);
			float stretch = clamp(params[STRETCH_PARAM + i].getValue() + (inputs[STRETCH_CV_INPUT + i].isConnected() ? inputs[STRETCH_CV_INPUT + i].getVoltage() * 0.2f : 0.f), 0.25f, 4.f);
			float startNorm = clamp(params[START_PARAM + i].getValue() + (inputs[START_CV_INPUT + i].isConnected() ? inputs[START_CV_INPUT + i].getVoltage() / 10.f : 0.f), 0.f, 1.f);
			float endNorm = clamp(params[END_PARAM + i].getValue() + (inputs[END_CV_INPUT + i].isConnected() ? inputs[END_CV_INPUT + i].getVoltage() / 10.f : 0.f), 0.f, 1.f);
			if (endNorm < startNorm) std::swap(startNorm, endNorm);
			if (endNorm - startNorm < 0.001f) endNorm = std::min(1.f, startNorm + 0.001f);
			float crossfade = clamp(params[CROSSFADE_PARAM + i].getValue() + (inputs[CROSSFADE_CV_INPUT + i].isConnected() ? inputs[CROSSFADE_CV_INPUT + i].getVoltage() / 10.f : 0.f), 0.f, 1.f);
			float attack = std::max(0.0005f, params[ATTACK_PARAM + i].getValue() + (inputs[ATTACK_CV_INPUT + i].isConnected() ? inputs[ATTACK_CV_INPUT + i].getVoltage() * 0.2f : 0.f));
			float decay = std::max(0.0005f, params[DECAY_PARAM + i].getValue() + (inputs[DECAY_CV_INPUT + i].isConnected() ? inputs[DECAY_CV_INPUT + i].getVoltage() * 0.2f : 0.f));
			float sustain = clamp(params[SUSTAIN_PARAM + i].getValue() + (inputs[SUSTAIN_CV_INPUT + i].isConnected() ? inputs[SUSTAIN_CV_INPUT + i].getVoltage() / 10.f : 0.f), 0.f, 1.f);
			float release = std::max(0.0005f, params[RELEASE_PARAM + i].getValue() + (inputs[RELEASE_CV_INPUT + i].isConnected() ? inputs[RELEASE_CV_INPUT + i].getVoltage() * 0.2f : 0.f));

			float gateV = inputs[GATE_INPUT + i].getVoltage();
			bool gateHigh = gateV >= 1.f;
			bool wasHigh = slots[i].lastGateV >= 1.f;
			slots[i].lastGateV = gateV;

			// Trigger on rising edge (monophonic trigger per slot; poly voices allocated)
			if (gateHigh && !wasHigh && buffer && buffer->loaded()) {
				Voice* v = allocVoice(slots[i], poly);
				v->active = true;
				v->gate = true;
				v->stage = Voice::Attack;
				v->env = 0.f;
				float pitchV = inputs[PITCH_INPUT + i].isConnected() ? inputs[PITCH_INPUT + i].getVoltage() : 0.f;
				v->midiNote = clamp((int)std::round(root + pitchV * 12.f * track), 0, 127);
				v->vel = inputs[VEL_INPUT + i].isConnected() ? clamp(inputs[VEL_INPUT + i].getVoltage() / 10.f, 0.f, 1.f) : clamp(gateV / 10.f, 0.1f, 1.f);
				size_t startFrame = (size_t)std::floor(startNorm * (float)(buffer->frames() - 1));
				size_t endFrame = (size_t)std::floor(endNorm * (float)(buffer->frames() - 1));
				if (endFrame <= startFrame) endFrame = std::min(buffer->frames() - 1, startFrame + 1);
				v->phase = reverse ? (double)endFrame : (double)startFrame;
				v->grainPhase = 0.0;
				v->grainPhase2 = 0.0;
				v->grainAge = 0;
				v->grainSize = (int)clamp((int)std::round(APP->engine->getSampleRate() * 0.04), 256, 4096);
			}
			// Release on falling edge: release all active gated voices for this slot
			if (!gateHigh && wasHigh) {
				for (int vi = 0; vi < poly; vi++) {
					if (slots[i].voices[vi].active && slots[i].voices[vi].gate) {
						slots[i].voices[vi].gate = false;
						slots[i].voices[vi].stage = Voice::Release;
					}
				}
			}

			if (buffer && buffer->loaded() && !muted) {
				size_t startFrame = (size_t)std::floor(startNorm * (float)(buffer->frames() - 1));
				size_t endFrame = (size_t)std::floor(endNorm * (float)(buffer->frames() - 1));
				if (endFrame <= startFrame) endFrame = std::min(buffer->frames() - 1, startFrame + 1);
				size_t loopLen = (endFrame > startFrame) ? (endFrame - startFrame) : 1;
				size_t cfFrames = (size_t)std::floor(crossfade * 0.25f * (float)loopLen);

				for (int vi = 0; vi < poly; vi++) {
					Voice& v = slots[i].voices[vi];
					if (!v.active || v.stage == Voice::Idle) continue;

					// Envelope
					float envStepA = 1.f / std::max(1.f, attack * args.sampleRate);
					float envStepD = 1.f / std::max(1.f, decay * args.sampleRate);
					float envStepR = 1.f / std::max(1.f, release * args.sampleRate);
					switch (v.stage) {
						case Voice::Attack:
							v.env += envStepA;
							if (v.env >= 1.f) { v.env = 1.f; v.stage = Voice::Decay; }
							break;
						case Voice::Decay:
							v.env -= envStepD * (1.f - sustain);
							if (v.env <= sustain) { v.env = sustain; v.stage = Voice::Sustain; }
							break;
						case Voice::Sustain:
							v.env = sustain;
							if (!v.gate) v.stage = Voice::Release;
							break;
						case Voice::Release:
							v.env -= envStepR * std::max(0.001f, v.env);
							if (v.env <= 0.0005f) { v.env = 0.f; v.active = false; v.stage = Voice::Idle; continue; }
							break;
						default: break;
					}

					// Pitch and time-stretch
					double semis = ((double)v.midiNote - (double)root) * (double)track;
					double pitchRate = std::pow(2.0, semis / 12.0);
					double srRatio = (double)buffer->sampleRate / std::max(1.0, (double)args.sampleRate);
					float sampL = 0.f, sampR = 0.f;
					bool useGranular = std::fabs(stretch - 1.0f) > 0.01f;

					if (!useGranular) {
						double p = v.phase;
						sampL = hq ? buffer->sampleLHQ(p) : buffer->sampleL(p);
						sampR = hq ? buffer->sampleRHQ(p) : buffer->sampleR(p);
						// Simple crossfade near loop end when looping
						if (loop && cfFrames > 0) {
							double distToEnd = reverse ? (p - (double)startFrame) : ((double)endFrame - p);
							if (distToEnd >= 0.0 && distToEnd < (double)cfFrames) {
								float t = (float)(distToEnd / (double)cfFrames);
								float fadeOut = clamp(t, 0.f, 1.f);
								double crossPos = reverse ? ((double)endFrame - distToEnd) : ((double)startFrame + distToEnd);
								float csL = buffer->sampleL(crossPos);
								float csR = buffer->sampleR(crossPos);
								sampL = sampL * fadeOut + csL * (1.f - fadeOut);
								sampR = sampR * fadeOut + csR * (1.f - fadeOut);
							}
						}
					} else {
						// Granular pitch-preserving time stretch (2 overlapping grains)
						if (v.grainSize < 256) v.grainSize = (int)clamp((int)std::round(args.sampleRate * 0.04), 256, 4096);
						int gSize = v.grainSize;
						auto grainWindow = [&](int age) -> float {
							float x = (float)age / (float)std::max(1, gSize);
							return 0.5f - 0.5f * std::cos(2.f * float(M_PI) * x); // Hann
						};
						double gp = v.phase + v.grainPhase;
						if (gp < (double)startFrame) gp = (double)startFrame;
						if (gp > (double)endFrame) gp = (double)endFrame;
						float w1 = grainWindow(v.grainAge);
						float g1L = hq ? buffer->sampleLHQ(gp) : buffer->sampleL(gp);
						float g1R = hq ? buffer->sampleRHQ(gp) : buffer->sampleR(gp);
						sampL += g1L * w1;
						sampR += g1R * w1;

						// second grain half-window offset
						int age2 = v.grainAge + gSize / 2;
						if (age2 >= gSize) age2 -= gSize;
						double gp2 = v.phase + v.grainPhase2;
						if (gp2 < (double)startFrame) gp2 = (double)startFrame;
						if (gp2 > (double)endFrame) gp2 = (double)endFrame;
						float w2 = grainWindow(age2);
						float g2L = hq ? buffer->sampleLHQ(gp2) : buffer->sampleL(gp2);
						float g2R = hq ? buffer->sampleRHQ(gp2) : buffer->sampleR(gp2);
						sampL += g2L * w2;
						sampR += g2R * w2;
						// normalize overlap
						float wsum = w1 + w2;
						if (wsum > 0.0001f) { sampL /= wsum; sampR /= wsum; }

						// advance grains by pitch
						double pitchStep = pitchRate * srRatio;
						v.grainPhase += reverse ? -pitchStep : pitchStep;
						v.grainPhase2 += reverse ? -pitchStep : pitchStep;
						v.grainAge++;
						if (v.grainAge >= gSize) {
							v.grainAge = 0;
							v.grainPhase = 0.0;
							// move time position by stretch amount for this grain window
							double timeStep = (double)gSize * stretch * srRatio;
							if (reverse) v.phase -= timeStep; else v.phase += timeStep;
						}
						if (age2 == 0) {
							v.grainPhase2 = 0.0;
						}
					}

					outL += sampL * v.env * v.vel;
					outR += sampR * v.env * v.vel;

					// Advance (normal mode advances by pitch*stretch; granular already advanced)
					if (!useGranular) {
						double speed = pitchRate * stretch * srRatio;
						if (reverse) {
							v.phase -= speed;
							if (v.phase <= (double)startFrame) {
								if (loop) v.phase = (double)endFrame;
								else { v.active = false; v.stage = Voice::Idle; }
							}
						} else {
							v.phase += speed;
							if (v.phase >= (double)endFrame) {
								if (loop) v.phase = (double)startFrame;
								else { v.active = false; v.stage = Voice::Idle; }
							}
						}
					} else {
						if (reverse) {
							if (v.phase <= (double)startFrame) {
								if (loop) v.phase = (double)endFrame;
								else { v.active = false; v.stage = Voice::Idle; }
							}
						} else {
							if (v.phase >= (double)endFrame) {
								if (loop) v.phase = (double)startFrame;
								else { v.active = false; v.stage = Voice::Idle; }
							}
						}
					}
				}
			}

			outL *= volume;
			outR *= volume;
			float outMono = (outL + outR) * 0.5f;
			outputs[OUT_OUTPUT + i].setVoltage(clamp(outMono * 5.f, -10.f, 10.f));
			mixL += outL;
			mixR += outR;
		}
		float outMixL = mixL;
		float outMixR = mixR;
		bool leftConnected = outputs[MIX_LEFT_OUTPUT].isConnected();
		bool rightConnected = outputs[MIX_RIGHT_OUTPUT].isConnected();
		if (leftConnected && !rightConnected) {
			outMixL = (mixL + mixR) * 0.5f;
			outMixR = 0.f;
		} else if (!leftConnected && rightConnected) {
			outMixR = (mixL + mixR) * 0.5f;
			outMixL = 0.f;
		}
		outputs[MIX_LEFT_OUTPUT].setVoltage(clamp(outMixL * 5.f, -10.f, 10.f));
		outputs[MIX_RIGHT_OUTPUT].setVoltage(clamp(outMixR * 5.f, -10.f, 10.f));
	}

	json_t* dataToJson() override {
		json_t* rootJ = json_object();
		json_t* slotsJ = json_array();
		for (int i = 0; i < NUM_SLOTS; i++) {
			json_t* sJ = json_object();
			std::shared_ptr<SampleBuffer> buffer;
			{
				std::lock_guard<std::mutex> lock(sampleMutex);
				buffer = slots[i].buffer;
			}
			json_object_set_new(sJ, "path", buffer ? json_string(buffer->path.c_str()) : json_null());
			json_array_append_new(slotsJ, sJ);
		}
		json_object_set_new(rootJ, "slots", slotsJ);
		return rootJ;
	}

	void dataFromJson(json_t* rootJ) override {
		if (!rootJ) return;
		json_t* slotsJ = json_object_get(rootJ, "slots");
		if (!slotsJ || !json_is_array(slotsJ)) return;
		size_t n = std::min((size_t)NUM_SLOTS, json_array_size(slotsJ));
		for (size_t i = 0; i < n; i++) {
			json_t* sJ = json_array_get(slotsJ, i);
			if (!sJ) continue;
			json_t* pathJ = json_object_get(sJ, "path");
			if (pathJ && json_is_string(pathJ)) {
				const char* path = json_string_value(pathJ);
				if (path && *path) {
					loadSlot((int)i, path);
				}
			}
		}
	}
};

struct MelodySamplerWidget : ModuleWidget {
	MelodySamplerWidget(MelodySampler* module) {
		setModule(module);
		setPanel(createPanel(asset::plugin(pluginInstance, "res/MelodySampler.svg")));

		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, 0)));
		addChild(createWidget<ScrewSilver>(Vec(RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));
		addChild(createWidget<ScrewSilver>(Vec(box.size.x - 2 * RACK_GRID_WIDTH, RACK_GRID_HEIGHT - RACK_GRID_WIDTH)));

		// Global
		addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(8.f, 10.f)), module, MelodySampler::POLYPHONY_PARAM));
		addParam(createParamCentered<CKSS>(mm2px(Vec(18.f, 10.f)), module, MelodySampler::HQ_PARAM));

		for (int i = 0; i < MelodySampler::NUM_SLOTS; i++) {
			float y = 24.f + i * 12.2f;
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(4.f, y)), module, MelodySampler::PITCH_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(10.f, y)), module, MelodySampler::GATE_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(16.f, y)), module, MelodySampler::VEL_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(22.f, y)), module, MelodySampler::VOLUME_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(28.f, y)), module, MelodySampler::START_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(34.f, y)), module, MelodySampler::END_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(40.f, y)), module, MelodySampler::ATTACK_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(46.f, y)), module, MelodySampler::DECAY_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(52.f, y)), module, MelodySampler::SUSTAIN_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(58.f, y)), module, MelodySampler::RELEASE_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(64.f, y)), module, MelodySampler::CROSSFADE_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(70.f, y)), module, MelodySampler::MUTE_CV_INPUT + i));
			addInput(createInputCentered<PJ301MPort>(mm2px(Vec(76.f, y)), module, MelodySampler::REVERSE_CV_INPUT + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(85.f, y)), module, MelodySampler::ROOT_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(87.f, y)), module, MelodySampler::TRACK_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(95.f, y)), module, MelodySampler::START_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(103.f, y)), module, MelodySampler::END_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(111.f, y)), module, MelodySampler::CROSSFADE_PARAM + i));
			addParam(createParamCentered<CKSS>(mm2px(Vec(119.f, y)), module, MelodySampler::LOOP_PARAM + i));
			addParam(createParamCentered<CKSS>(mm2px(Vec(126.f, y)), module, MelodySampler::REVERSE_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(135.f, y)), module, MelodySampler::ATTACK_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(143.f, y)), module, MelodySampler::DECAY_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(151.f, y)), module, MelodySampler::SUSTAIN_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(159.f, y)), module, MelodySampler::RELEASE_PARAM + i));
			addParam(createParamCentered<RoundBlackKnob>(mm2px(Vec(167.f, y)), module, MelodySampler::VOLUME_PARAM + i));
			addParam(createParamCentered<CKSS>(mm2px(Vec(175.f, y)), module, MelodySampler::MUTE_PARAM + i));
			addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(184.f, y)), module, MelodySampler::OUT_OUTPUT + i));
		}
		addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(182.f, 118.f)), module, MelodySampler::MIX_LEFT_OUTPUT));
		addOutput(createOutputCentered<PJ301MPort>(mm2px(Vec(190.f, 118.f)), module, MelodySampler::MIX_RIGHT_OUTPUT));
	}

		void onSelectKey(const SelectKeyEvent& e) override {
		if (warriorIsModuleMenuKey(e.key, e.mods, e.action)) {
			createContextMenu();
			e.consume(this);
			return;
		}
		ModuleWidget::onSelectKey(e);
	}
	void onHoverKey(const HoverKeyEvent& e) override {
		if (warriorIsModuleMenuKey(e.key, e.mods, e.action)) {
			createContextMenu();
			e.consume(this);
			return;
		}
		ModuleWidget::onHoverKey(e);
	}

void appendContextMenu(Menu* menu) override {
	try {
		MelodySampler* module = dynamic_cast<MelodySampler*>(this->module);
		if (!module) return;
		menu->addChild(new MenuSeparator);
		menu->addChild(createMenuLabel("Load sample (opens file dialog)"));
		for (int i = 0; i < MelodySampler::NUM_SLOTS; i++) {
			int slot = i;
			std::string label = string::f("Slot %02d: Load sample...", i + 1);
			{
				std::lock_guard<std::mutex> lock(module->sampleMutex);
				if (module->slots[i].buffer && module->slots[i].buffer->loaded()) {
					label = string::f("Slot %02d: %s (replace...)", i + 1, module->slots[i].buffer->name.c_str());
				}
			}
			menu->addChild(createMenuItem(label, "", [=]() {
				char* pathC = osdialog_file(OSDIALOG_OPEN, NULL, NULL, osdialog_filters_parse("WAV:wav;AIFF:aif,aiff;FLAC:flac;MP3:mp3;OGG:ogg"));
				if (!pathC) return;
				std::string path = pathC;
				std::free(pathC);
				module->loadSlot(slot, path);
			}));
			menu->addChild(createMenuItem(string::f("Slot %02d: Paste from Finder", i + 1), "", [=]() {
				std::string path = getClipboardFilePath();
				if (!path.empty()) {
					module->loadSlot(slot, path);
				}
			}));
		}
		menu->addChild(new MenuSeparator);
		for (int i = 0; i < MelodySampler::NUM_SLOTS; i++) {
			int slot = i;
			menu->addChild(createMenuItem(string::f("Slot %02d: Clear sample", i + 1), "", [=]() {
				module->clearSlot(slot);
			}));
		}
		} catch (...) {
		// Never throw into Rack menu building (RackAccess catches exceptions).
	}
}
};

Model* modelMelodySampler = createModel<MelodySampler, MelodySamplerWidget>("MelodySampler");
