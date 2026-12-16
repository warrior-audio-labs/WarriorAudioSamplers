#include "Sample.hpp"
#include <algorithm>

#if defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
#include <CoreFoundation/CoreFoundation.h>
#endif

std::shared_ptr<SampleBuffer> SampleBuffer::load(const std::string& path) {
	auto buf = std::make_shared<SampleBuffer>();
	buf->path = path;
	size_t slash = path.find_last_of("/\\");
	buf->name = (slash == std::string::npos) ? path : path.substr(slash + 1);
#if defined(__APPLE__)
	CFURLRef url = CFURLCreateFromFileSystemRepresentation(NULL, (const UInt8*)path.c_str(), (CFIndex)path.size(), false);
	if (!url) return buf;
	ExtAudioFileRef af = nullptr;
	OSStatus err = ExtAudioFileOpenURL(url, &af);
	CFRelease(url);
	if (err != noErr || !af) return buf;

	AudioStreamBasicDescription fileFormat{};
	UInt32 propSize = sizeof(fileFormat);
	err = ExtAudioFileGetProperty(af, kExtAudioFileProperty_FileDataFormat, &propSize, &fileFormat);
	if (err != noErr) { ExtAudioFileDispose(af); return buf; }

	int channels = (fileFormat.mChannelsPerFrame >= 2) ? 2 : 1;
	AudioStreamBasicDescription clientFormat{};
	clientFormat.mSampleRate = fileFormat.mSampleRate;
	clientFormat.mFormatID = kAudioFormatLinearPCM;
	clientFormat.mFormatFlags = kAudioFormatFlagIsFloat | kAudioFormatFlagIsPacked;
	clientFormat.mBitsPerChannel = 32;
	clientFormat.mChannelsPerFrame = channels;
	clientFormat.mFramesPerPacket = 1;
	clientFormat.mBytesPerFrame = 4 * channels;
	clientFormat.mBytesPerPacket = 4 * channels;
	err = ExtAudioFileSetProperty(af, kExtAudioFileProperty_ClientDataFormat, sizeof(clientFormat), &clientFormat);
	if (err != noErr) { ExtAudioFileDispose(af); return buf; }

	SInt64 frameCount = 0;
	propSize = sizeof(frameCount);
	err = ExtAudioFileGetProperty(af, kExtAudioFileProperty_FileLengthFrames, &propSize, &frameCount);
	if (err != noErr || frameCount <= 0) { ExtAudioFileDispose(af); return buf; }
	const SInt64 maxFrames = 192000 * 60 * 10;
	if (frameCount > maxFrames) frameCount = maxFrames;

	buf->left.assign((size_t)frameCount, 0.f);
	buf->right.assign((size_t)frameCount, 0.f);
	buf->stereo = (channels == 2);
	buf->sampleRate = (int)std::round(fileFormat.mSampleRate);
	if (buf->sampleRate <= 0) buf->sampleRate = 44100;

	const UInt32 chunk = 4096;
	std::vector<float> interleaved;
	interleaved.resize(chunk * channels);
	UInt64 framesReadTotal = 0;
	while (framesReadTotal < (UInt64)frameCount) {
		UInt32 framesToRead = (UInt32)std::min<UInt64>(chunk, (UInt64)frameCount - framesReadTotal);
		AudioBufferList abl{};
		abl.mNumberBuffers = 1;
		abl.mBuffers[0].mNumberChannels = channels;
		abl.mBuffers[0].mDataByteSize = framesToRead * sizeof(float) * channels;
		abl.mBuffers[0].mData = interleaved.data();
		err = ExtAudioFileRead(af, &framesToRead, &abl);
		if (err != noErr || framesToRead == 0) break;
		for (UInt32 i = 0; i < framesToRead; i++) {
			buf->left[(size_t)framesReadTotal + i] = interleaved[i * channels + 0];
			buf->right[(size_t)framesReadTotal + i] = (channels == 2) ? interleaved[i * channels + 1] : interleaved[i * channels + 0];
		}
		framesReadTotal += framesToRead;
	}
	buf->left.resize((size_t)framesReadTotal);
	buf->right.resize((size_t)framesReadTotal);
	ExtAudioFileDispose(af);
#endif
	return buf;
}
