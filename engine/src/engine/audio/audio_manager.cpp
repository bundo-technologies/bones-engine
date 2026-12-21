// SPDX-License-Identifier: MIT
//
// Copyright (c) 2022-2026 Gregory Machefer (Fewnity)
//
// This file is part of Bones Engine

#include "audio_manager.h"

#include <cstring>

#if defined(BONES_AUDIO_NIM)
#include <unordered_map>
#include <algorithm>

#include <bones_audio/bindings/audio.h>
#elif defined(_WIN32) || defined(_WIN64)
#include <thread>
#include <chrono>
#include <windows.h>
#include <mmsystem.h>

WAVEHDR waveHdr[2];
HWAVEOUT hWaveOut;
short* audioData = nullptr;
short* audioData2 = nullptr;
int currentBuffer = 0;
#elif defined(__LINUX__)
#include <thread>
#elif defined(__PS3__)
#include <audio/audio.h>
#include <sys/thread.h>
#include <unistd.h>
u64 snd_key;
sys_event_queue_t snd_queue;
audioPortParam params;
audioPortConfig config;
#endif

#include "audio_clip.h"
#if !defined(BONES_AUDIO_NIM)
#include "audio_clip_stream.h"
#endif
#include <engine/engine.h>
#include <engine/file_system/file.h>
#include <engine/asset_management/project_manager.h>
#include <engine/tools/profiler_benchmark.h>
#include <engine/game_elements/gameplay_manager.h>
#include <engine/debug/debug.h>
#include <engine/assertions/assertions.h>
#include <engine/debug/stack_debug_object.h>
#include <engine/constants.h>
#include <engine/tools/endian_utils.h>

#if defined(BONES_AUDIO_NIM)

namespace
{
	struct NimVoice
	{
		std::weak_ptr<AudioSource> source;
		std::shared_ptr<AudioClip> audioClip;
		int voice = 0;
		uint32_t lastPosition = 0;
		uint32_t durationFrames = 0;
		bool pausedByGameState = false;
	};

	struct NimClip
	{
		int clip = 0;
		int voiceCount = 0;
		std::shared_ptr<AudioClip> audioClip;
	};

	std::unordered_map<const AudioClip*, NimClip> s_nimClips;
	std::vector<NimVoice> s_nimVoices;
	constexpr uint32_t s_nimAudioRate = 48000; // bones_audio mixer rate

	bool IsVoiceActive(int voice)
	{
		if (voice <= 0)
			return false;

		// The module encodes the slot generation in the id: comparing the
		// active slot id rejects a voice id recycled by another sound.
		for (int slot = 0; slot < 32; slot++)
		{
			if (ba_voice_active_id(slot) == voice)
				return true;
		}
		return false;
	}

	void ReleaseClip(const std::shared_ptr<AudioClip>& audioClip)
	{
		auto it = s_nimClips.find(audioClip.get());
		if (it == s_nimClips.end())
			return;

		it->second.voiceCount--;
		if (it->second.voiceCount <= 0)
		{
			ba_clip_close(it->second.clip);
			s_nimClips.erase(it);
		}
	}

	void RemoveVoice(size_t index, bool stopVoice)
	{
		const NimVoice voice = s_nimVoices[index];
		if (stopVoice)
			ba_voice_stop(voice.voice);
		s_nimVoices.erase(s_nimVoices.begin() + index);
		ReleaseClip(voice.audioClip);
	}

	int FindVoice(const std::shared_ptr<AudioSource>& source)
	{
		if (!source)
			return -1;

		for (size_t i = 0; i < s_nimVoices.size(); i++)
		{
			if (s_nimVoices[i].source.lock() == source)
				return static_cast<int>(i);
		}
		return -1;
	}

	void StopSourceVoices(const std::shared_ptr<AudioSource>& source)
	{
		int index = FindVoice(source);
		while (index != -1)
		{
			RemoveVoice(static_cast<size_t>(index), true);
			index = FindVoice(source);
		}
	}

	int OpenClip(const std::shared_ptr<AudioClip>& audioClip, bool storedInMemory, const void* memoryData, int memorySize, const char* filePath)
	{
		if (!audioClip)
			return 0;

		auto it = s_nimClips.find(audioClip.get());
		if (it != s_nimClips.end())
			return it->second.clip;

		int clip = 0;
		if (storedInMemory && memoryData && memorySize > 0)
		{
			clip = ba_clip_open_memory(memoryData, memorySize);
		}
		else if (filePath && filePath[0] != '\0')
		{
			clip = ba_clip_open_file(filePath);
		}

		if (clip > 0)
		{
			NimClip& state = s_nimClips[audioClip.get()];
			state.clip = clip;
			state.voiceCount = 0;
			state.audioClip = audioClip;
		}
		return clip;
	}
}

int AudioManager::Init()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	// The module starts the device. A machine without a device is not an
	// error: the game keeps running silently.
	const std::string root = ProjectManager::IsProjectLoaded() ? ProjectManager::GetAssetFolderPath() : std::string();
	ba_init(root.c_str());
	return 0;
}

void AudioManager::Stop()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	for (NimVoice& voice : s_nimVoices)
		ba_voice_stop(voice.voice);
	s_nimVoices.clear();

	for (auto& clip : s_nimClips)
		ba_clip_close(clip.second.clip);
	s_nimClips.clear();

	ba_shutdown();
}

void AudioManager::Update()
{
	ba_update();

	// Sync the voices with their sources and drop the ones that ended
	for (size_t i = s_nimVoices.size(); i > 0; i--)
	{
		const size_t index = i - 1;
		NimVoice& voice = s_nimVoices[index];
		const std::shared_ptr<AudioSource> source = voice.source.lock();
		if (!source || !IsVoiceActive(voice.voice))
		{
			if (source)
				source->m_isPlaying = false;
			RemoveVoice(index, false);
			continue;
		}

		ba_voice_set_gain(voice.voice, source->GetVolume());
		ba_voice_set_pan(voice.voice, source->GetPanning() * 2.0f - 1.0f);
		ba_voice_set_loop(voice.voice, source->IsLooping() ? 1 : 0);

		// The legacy mixer only mixed game sounds while the game was
		// playing; keep that behaviour by pausing the voices.
		const bool gameAllows = source->m_isEditor || GameplayManager::GetGameState() == GameState::Playing;
		if (!gameAllows && !voice.pausedByGameState)
		{
			ba_voice_pause(voice.voice);
			voice.pausedByGameState = true;
		}
		else if (gameAllows && voice.pausedByGameState)
		{
			ba_voice_resume(voice.voice);
			voice.pausedByGameState = false;
		}
	}
}

void AudioManager::PlayAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	if (!audioSource)
		return;

	StopSourceVoices(audioSource);

	const std::shared_ptr<AudioClip> audioClip = audioSource->GetAudioClip();
	if (!audioClip)
		return;

	const AudioClip::AudioMemory& memory = audioClip->GetAudioMemory();
	const bool storedInMemory = audioClip->IsStoredInMemory();
	const std::shared_ptr<File> file = audioClip->GetFile();
	const std::string filePath = file ? file->GetPath() : std::string();
	const int clip = OpenClip(audioClip, storedInMemory, memory.m_data, static_cast<int>(memory.m_dataLength), filePath.c_str());
	if (clip == 0)
	{
		audioSource->m_isPlaying = false;
		return;
	}

	// Count the pending voice before starting it, so a failure releases the
	// clip exactly once.
	s_nimClips[audioClip.get()].voiceCount++;

	const float pan = audioSource->GetPanning() * 2.0f - 1.0f;
	const int voice = ba_voice_play(clip, audioSource->GetVolume(), pan, audioSource->IsLooping() ? 1 : 0);
	if (voice == 0)
	{
		ReleaseClip(audioClip);
		audioSource->m_isPlaying = false;
		return;
	}

	NimVoice newVoice;
	newVoice.source = audioSource;
	newVoice.audioClip = audioClip;
	newVoice.voice = voice;
	s_nimVoices.push_back(newVoice);

	audioSource->m_isPlaying = true;
}

void AudioManager::StopAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	if (audioSource)
	{
		StopSourceVoices(audioSource);
		audioSource->m_isPlaying = false;
	}
}

void AudioManager::PauseAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	const int index = FindVoice(audioSource);
	if (index != -1)
		ba_voice_pause(s_nimVoices[index].voice);
}

void AudioManager::ResumeAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	const int index = FindVoice(audioSource);
	if (index != -1)
		ba_voice_resume(s_nimVoices[index].voice);
}

void AudioManager::RemoveAudioSource(AudioSource* audioSource)
{
	for (size_t i = s_nimVoices.size(); i > 0; i--)
	{
		const size_t index = i - 1;
		const std::shared_ptr<AudioSource> source = s_nimVoices[index].source.lock();
		if (!source || source.get() == audioSource)
			RemoveVoice(index, true);
	}
}

void AudioManager::StopAudioClip(const AudioClip& audioClip)
{
	const auto it = s_nimClips.find(&audioClip);
	if (it != s_nimClips.end())
	{
		ba_clip_close(it->second.clip);
		s_nimClips.erase(it);
	}

	for (size_t i = s_nimVoices.size(); i > 0; i--)
	{
		const size_t index = i - 1;
		if (s_nimVoices[index].audioClip.get() == &audioClip)
		{
			if (const std::shared_ptr<AudioSource> source = s_nimVoices[index].source.lock())
				source->m_isPlaying = false;
			s_nimVoices.erase(s_nimVoices.begin() + index);
		}
	}
}

bool AudioManager::IsSourceActive(const std::shared_ptr<AudioSource>& audioSource)
{
	return FindVoice(audioSource) != -1;
}

bool AudioManager::IsSourcePlaying(const std::shared_ptr<AudioSource>& audioSource)
{
	const int index = FindVoice(audioSource);
	return index != -1 && ba_voice_is_playing(s_nimVoices[index].voice) != 0;
}

float AudioManager::GetSourcePosition(const std::shared_ptr<AudioSource>& audioSource)
{
	const int index = FindVoice(audioSource);
	if (index == -1)
		return 0.0f;

	NimVoice& voice = s_nimVoices[index];
	const uint32_t position = ba_voice_position(voice.voice);
	// The ABI does not expose the clip length: learn it when a looping voice
	// wraps around, and use it for the progress bar.
	if (voice.lastPosition != 0 && position < voice.lastPosition)
		voice.durationFrames = std::max(voice.durationFrames, voice.lastPosition);
	voice.lastPosition = position;

	return static_cast<float>(position) / static_cast<float>(s_nimAudioRate);
}

float AudioManager::GetSourceDuration(const std::shared_ptr<AudioSource>& audioSource)
{
	const int index = FindVoice(audioSource);
	if (index == -1)
		return 0.0f;

	return static_cast<float>(s_nimVoices[index].durationFrames) / static_cast<float>(s_nimAudioRate);
}

#else

bool AudioManager::s_isAdding = false;
Channel* AudioManager::s_channel;
constexpr int buffSize = 1024 * 16;
int halfBuffSize = 0;
int quarterBuffSize = 0;
MyMutex* AudioManager::s_myMutex = nullptr;

#if !defined(BONES_AUDIO_NIM)
#if defined(_WIN32) || defined(_WIN64)
std::thread AudioManager::sendAudioThread;
std::thread AudioManager::fillBufferThread;
#elif defined(__PS3__)
sys_ppu_thread_t AudioManager::sendAudioThread;
sys_ppu_thread_t AudioManager::fillBufferThread;
#endif
#endif

static_assert(buffSize % 16 == 0, "buffSize must be a multiple of 16");
static_assert(AUDIO_BUFFER_SIZE % 16 == 0, "AUDIO_BUFFER_SIZE must be a multiple of 16");


short MixSoundToBuffer(short bufferValue, short soundValue)
{
	int newVal = bufferValue + soundValue;
	// Clamp value
	if (newVal > INT16_MAX)
		newVal = INT16_MAX;
	else if (newVal < -32768)
		newVal = -32768;

	return newVal;
}

void AudioManager::FillChannelBuffer(short* buffer, uint64_t length, Channel* channel)
{
	// Reset buffer
	for (uint64_t i = 0; i < length; i++)
	{
		uint64_t leftBufferIndex = i * 2;
		uint64_t rightBufferIndex = 1 + i * 2;
		buffer[leftBufferIndex] = 0;
		buffer[rightBufferIndex] = 0;
	}

	AudioManager::s_myMutex->Lock();

	// For each sound, add it's buffer to the sound buffer and change seek of audio stream
	size_t playedSoundsCount = channel->m_playedSoundsCount;
	for (size_t soundIndex = 0; soundIndex < playedSoundsCount; soundIndex++)
	{
		PlayedSound* sound = channel->m_playedSounds[soundIndex];

		// Waiting to be deleted by the fill thread
		if (sound->m_needRemove)
		{
			continue;
		}

		// Security checks
		if(sound->m_bufferSeekPosition < halfBuffSize && sound->m_needFillFirstHalfBuffer)
		{
			continue;
		}
		else if(sound->m_bufferSeekPosition >= halfBuffSize && sound->m_needFillSecondHalfBuffer)
		{
			continue;
		}

#if defined(EDITOR)
		if (sound->m_isPlaying && ((sound->m_audioSource.lock() && sound->m_audioSource.lock()->m_isEditor) || GameplayManager::GetGameState() == GameState::Playing))
#else
		if (sound->m_isPlaying)
#endif
		{
			const std::unique_ptr<AudioClipStream>& stream = sound->m_audioClipStream;
#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
			const float leftPan = std::max<float>(0.0f, std::min<float>(0.5f, 1 - sound->m_pan)) * 2;
			const float rightPan = std::max<float>(0.0f, std::min<float>(0.5f, sound->m_pan)) * 2;
#else
			const float leftPan = std::max(0.0f, std::min(0.5f, 1 - sound->m_pan)) * 2;
			const float rightPan = std::max(0.0f, std::min(0.5f, sound->m_pan)) * 2;
#endif
			const float leftVolume = sound->m_volume * leftPan;
			const float rightVolume = sound->m_volume * rightPan;
			const uint32_t channelCount = stream->GetChannelCount();
			short* rightBuf = nullptr;
			short* leftBuf = nullptr;
			const uint32_t frequency = stream->GetFrequency();
			const uint64_t sampleCount = stream->GetSampleCount();
			uint64_t leftBufferIndex = 0;
			uint64_t rightBufferIndex = 0;
			const short* soundBuffer = sound->m_buffer;

			bool deleteAudio = false;
			for (uint64_t i = 0; i < length; i++)
			{
				// Add audio clip stream buffer to the channel buffer
				leftBufferIndex = i * 2;
				rightBufferIndex = 1 + i * 2;
				leftBuf = &buffer[leftBufferIndex];
				rightBuf = &buffer[rightBufferIndex];
				if (channelCount == 2)
				{
					*leftBuf = MixSoundToBuffer(*leftBuf, (short)(soundBuffer[sound->m_bufferSeekPosition] * leftVolume));
					*rightBuf = MixSoundToBuffer(*rightBuf, (short)(soundBuffer[sound->m_bufferSeekPosition + 1] * rightVolume));
				}
				else
				{
					*leftBuf = MixSoundToBuffer(*leftBuf, (short)(soundBuffer[sound->m_bufferSeekPosition] * leftVolume));
					*rightBuf = MixSoundToBuffer(*rightBuf, (short)(soundBuffer[sound->m_bufferSeekPosition] * rightVolume));
				}

				sound->m_seekNext += frequency;

				// Check if the buffer seek position needs to be moved or reset
				while (sound->m_seekNext >= SOUND_FREQUENCY)
				{
					sound->m_seekNext -= SOUND_FREQUENCY;
					if (channelCount == 2)
					{
						sound->m_bufferSeekPosition += 2;
						sound->m_audioSeekPosition += 2;
					}
					else
					{
						sound->m_bufferSeekPosition += 1;
						sound->m_audioSeekPosition += 1;
					}

					if (sound->m_audioSeekPosition >= sampleCount) // If the stream ends, reset the seek or stop the stream
					{
						if (sound->m_loop)
						{
							sound->m_audioSeekPosition = 0;
						}
						else
						{
							deleteAudio = true;
							break;
						}
					}
					if (sound->m_bufferSeekPosition == halfBuffSize) // If the buffer seek reach the middle of the buffer, ask for a new stream read
					{
						sound->m_needFillFirstHalfBuffer = true;
					}
					else if (sound->m_bufferSeekPosition == buffSize) // If the buffer seek reach the end, reset the buffer seek and ask for a new stream read
					{
						sound->m_bufferSeekPosition = 0;
						sound->m_needFillSecondHalfBuffer = true;
					}
				}
				if (deleteAudio)
				{
					break;
				}
			}

			// If the played sound needs to be deleted.
			// Only the fill thread deletes played sounds: it may be using this sound while the mutex is unlocked
			if (deleteAudio)
			{
				sound->m_needRemove = true;
				continue;
			}
		}
	}
	AudioManager::s_myMutex->Unlock();
}

#if defined(__PS3__)
void audio_thread(void *arg)
{
	while (true)
	{
		u64 current_block = *(u64*)((u64)config.readIndex);
		f32 *dataStart = (f32*)((u64)config.audioDataStart);
		u32 audio_block_index = (current_block + 1)%config.numBlocks;

		sys_event_t event;
		s32 ret = sysEventQueueReceive(snd_queue, &event, 20*1000);
		f32* buf = dataStart + config.channelCount*AUDIO_BLOCK_SAMPLES*audio_block_index;

		int16_t wave_buf[AUDIO_BLOCK_SAMPLES * 2] = { 0 };
		AudioManager::FillChannelBuffer((short*)wave_buf, AUDIO_BLOCK_SAMPLES, AudioManager::s_channel);
		for (int i2 = 0; i2 < AUDIO_BLOCK_SAMPLES * 2; i2++)
		{
			buf[i2] = (wave_buf[i2]) / 32768.0f;
		}
		if (!Engine::IsRunning(false))
		{
			break;
		}
		usleep(2);
	}
	
	sysThreadExit(0);
}
#endif



#if defined(_WIN32) || defined(_WIN64)
int audio_thread()
{
	while (true)
	{
		if (!Engine::IsRunning(true))
			return 0;

		WAVEHDR* w = &waveHdr[currentBuffer];
		// If the audio header needs audio data
		if (w->dwFlags & WHDR_DONE)
		{
			waveOutUnprepareHeader(hWaveOut, w, sizeof(WAVEHDR));

			// Select current buffer
			short* buffToUse = audioData;
			if (currentBuffer == 1)
				buffToUse = audioData2;

			// Send audio data
			AudioManager::FillChannelBuffer((short*)buffToUse, quarterBuffSize, AudioManager::s_channel);
			w->lpData = reinterpret_cast<LPSTR>(buffToUse);
			w->dwBufferLength = buffSize;
			w->dwFlags = 0;
			waveOutPrepareHeader(hWaveOut, w, sizeof(WAVEHDR));
			waveOutWrite(hWaveOut, w, sizeof(WAVEHDR));

			// Change buffer
			currentBuffer = (currentBuffer + 1) % 2;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
}
#endif

#if defined(__PS3__)
void fillAudioBufferThread(void* args)
#else
int fillAudioBufferThread()
#endif
{
	while (true)
	{
		if (!Engine::IsRunning(false))
		{
#if defined(__PS3__)
			break;
#else
			return 0;	
#endif
		}

		AudioManager::s_myMutex->Lock();
		size_t playedSoundsCount = AudioManager::s_channel->m_playedSoundsCount;

		// Fill each stream buffers
		for (size_t soundIndex = 0; soundIndex < playedSoundsCount; soundIndex++)
		{
			PlayedSound* sound = AudioManager::s_channel->m_playedSounds[soundIndex];

			if (sound->m_needRemove)
			{
				// Remove played sound
				AudioManager::s_channel->m_playedSounds.erase(AudioManager::s_channel->m_playedSounds.begin() + soundIndex);
				AudioManager::s_channel->m_playedSoundsCount--;
				delete sound;
				soundIndex--;
				playedSoundsCount--;
				continue;
			}

			const std::unique_ptr<AudioClipStream>& stream = sound->m_audioClipStream;

			size_t bufferSizeToUse = quarterBuffSize;
			if (stream->GetChannelCount() == 1)
			{
				bufferSizeToUse = halfBuffSize;
			}

			if (sound->m_needFillFirstHalfBuffer)
			{
				AudioManager::s_myMutex->Unlock();
				const uint64_t newSeek = stream->FillBuffer(bufferSizeToUse, sound->m_buffer, sound->m_loop);
				if (newSeek != 0)
				{
					sound->m_audioSeekPosition = newSeek;
				}
				AudioManager::s_myMutex->Lock();
				sound->m_needFillFirstHalfBuffer = false;
			}
			else if (sound->m_needFillSecondHalfBuffer)
			{
				AudioManager::s_myMutex->Unlock();
				const uint64_t newSeek = stream->FillBuffer(bufferSizeToUse, sound->m_buffer + halfBuffSize, sound->m_loop);
				if (newSeek != 0)
				{
					sound->m_audioSeekPosition = newSeek;
				}
				AudioManager::s_myMutex->Lock();
				sound->m_needFillSecondHalfBuffer = false;
			}
		}

		// Get audio sources values
		if (Engine::s_canUpdateAudio)
		{
			const size_t count = AudioManager::s_channel->m_playedSoundsCount;
			for (size_t i = 0; i < count; i++)
			{
				PlayedSound* playedSound = AudioManager::s_channel->m_playedSounds[i];
				// The audio source has been destroyed, stop the sound (a looping sound would play forever)
				if (playedSound->m_audioSource.expired())
				{
					playedSound->m_needRemove = true;
					continue;
				}
				const std::shared_ptr<AudioSource> audioSource = playedSound->m_audioSource.lock();
				if (audioSource) 
				{
					playedSound->m_volume = audioSource->GetVolume();
					playedSound->m_pan = audioSource->GetPanning();
					playedSound->m_isPlaying = audioSource->IsPlaying();
					playedSound->m_loop = audioSource->IsLooping();
				}
			}
		}
		AudioManager::s_myMutex->Unlock();


#if defined(__PS3__)
		sysThreadYield();
		usleep(16);
#else
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
#endif
	}

#if defined(__PS3__)
	sysThreadExit(0);
#endif
}


Channel::Channel()
{
}

int AudioManager::Init()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	halfBuffSize = buffSize / 2;
	quarterBuffSize = buffSize / 4;

	s_myMutex = new MyMutex("AudioMutex");
	s_channel = new Channel();

#if defined(_WIN32) || defined(_WIN64)
	audioData = new short[buffSize];
	audioData2 = new short[buffSize];

	XASSERT(audioData != nullptr, "[AudioManager::Init] audioData is null");
	XASSERT(audioData2 != nullptr, "[AudioManager::Init] audioData2 is null");

	WAVEFORMATEX waveFormat;
	waveFormat.wFormatTag = WAVE_FORMAT_PCM;
	waveFormat.nChannels = 2;
	waveFormat.nSamplesPerSec = 44100;
	waveFormat.nAvgBytesPerSec = 44100 * 2 * 2;
	waveFormat.nBlockAlign = 4;
	waveFormat.wBitsPerSample = 16;
	waveFormat.cbSize = 0;

	if (waveOutOpen(&hWaveOut, WAVE_MAPPER, &waveFormat, CALLBACK_NULL, 0, CALLBACK_FUNCTION) != MMSYSERR_NOERROR)
	{
		return -1;
	}

	for (int i = 0; i < 2; i++)
	{
		waveHdr[i].dwBytesRecorded = 0;
		waveHdr[i].dwUser = 0;
		waveHdr[i].dwLoops = 0;
		waveHdr[i].dwFlags = WHDR_DONE;
	}

	sendAudioThread = std::thread(audio_thread);
	fillBufferThread = std::thread(fillAudioBufferThread);
#elif __PS3__
	int ret = audioInit();
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioInit error code: " + std::to_string(ret));
		return -1;
	}
	u32 portNum;

	//set some parameters we want
	//either 2 or 8 channel
	params.numChannels = AUDIO_PORT_2CH;
	//8 16 or 32 block buffer
	params.numBlocks = AUDIO_BLOCK_8;
	//extended attributes
	params.attrib = 0;
	//sound level (1 is default)
	params.level = 1;

	ret = audioPortOpen(&params, &portNum);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioPortOpen " + std::to_string(ret));
		return -1;
	}

	ret = audioGetPortConfig(portNum, &config);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioGetPortConfig " + std::to_string(ret));
		return -1;
	}

	ret = audioCreateNotifyEventQueue(&snd_queue, &snd_key);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioCreateNotifyEventQueue " + std::to_string(ret));
		return -1;
	}

	ret = audioSetNotifyEventQueue(snd_key);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioSetNotifyEventQueue " + std::to_string(ret));
		return -1;
	}

	ret = sysEventQueueDrain(snd_queue);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] sysEventQueueDrain " + std::to_string(ret));
		return -1;
	}

	ret = audioPortStart(portNum);
	if (ret != 0)
	{
		Debug::PrintError("[AudioManager::Init] audioPortStart " + std::to_string(ret));
		return -1;
	}

	uint64_t prio = 1500;
	size_t stacksize = 0x10000;
	char* audioThreadname = new char[13]; // TODO fix this small leak

	strcpy(audioThreadname, "audio_thread");
	void *threadarg = (void*)0x1337;
	int tret = sysThreadCreate(&sendAudioThread, audio_thread, threadarg, prio, stacksize, THREAD_JOINABLE, audioThreadname);

	uint64_t prio2 = 1500;
	size_t stacksize2 = 0x100000;
	char *audioBufferThreadname = new char[22];// TODO fix this small leak
	strcpy(audioBufferThreadname, "fillAudioBufferThread");
	int tret2 = sysThreadCreate(&fillBufferThread, fillAudioBufferThread, threadarg, prio2, stacksize2, THREAD_JOINABLE, audioBufferThreadname);
#endif
	return 0;
}

void AudioManager::Stop()
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

#if defined(_WIN32) || defined(_WIN64)

	sendAudioThread.join();
	fillBufferThread.join();

	// Stop WaveOut
	waveOutReset(hWaveOut);
	waveOutUnprepareHeader(hWaveOut, &waveHdr[0], sizeof(WAVEHDR));
	waveOutUnprepareHeader(hWaveOut, &waveHdr[1], sizeof(WAVEHDR));
	waveOutClose(hWaveOut);

	delete[] audioData;
	delete[] audioData2;
#elif __PS3__
	uint64_t returnValue = 0;
	sysThreadJoin(sendAudioThread, &returnValue);
	sysThreadJoin(fillBufferThread, &returnValue);
	int ret = audioQuit();
#endif
}

PlayedSound::PlayedSound()
{
}

PlayedSound::~PlayedSound()
{
	STACK_DEBUG_OBJECT(STACK_LOW_PRIORITY);

	free(m_buffer);
}

void AudioManager::Update()
{
	// The legacy mixer runs in its own fill thread.
}

void AudioManager::PauseAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	// The legacy mixer reads AudioSource::m_isPlaying.
	(void)audioSource;
}

void AudioManager::ResumeAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	// The legacy mixer reads AudioSource::m_isPlaying.
	(void)audioSource;
}

bool AudioManager::IsSourceActive(const std::shared_ptr<AudioSource>& audioSource)
{
	if (!audioSource || !s_channel)
		return false;

	s_myMutex->Lock();
	bool found = false;
	for (PlayedSound* playedSound : s_channel->m_playedSounds)
	{
		if (!playedSound->m_needRemove && playedSound->m_audioSource.lock() == audioSource)
		{
			found = true;
			break;
		}
	}
	s_myMutex->Unlock();
	return found;
}

bool AudioManager::IsSourcePlaying(const std::shared_ptr<AudioSource>& audioSource)
{
	if (!audioSource || !s_channel)
		return false;

	s_myMutex->Lock();
	bool playing = false;
	for (PlayedSound* playedSound : s_channel->m_playedSounds)
	{
		if (!playedSound->m_needRemove && playedSound->m_audioSource.lock() == audioSource)
		{
			playing = playedSound->m_isPlaying;
			break;
		}
	}
	s_myMutex->Unlock();
	return playing;
}

float AudioManager::GetSourcePosition(const std::shared_ptr<AudioSource>& audioSource)
{
	if (!audioSource || !s_channel)
		return 0.0f;

	float position = 0.0f;
	s_myMutex->Lock();
	for (PlayedSound* playedSound : s_channel->m_playedSounds)
	{
		if (!playedSound->m_needRemove && playedSound->m_audioSource.lock() == audioSource && playedSound->m_audioClipStream)
		{
			const uint32_t frequency = playedSound->m_audioClipStream->GetFrequency();
			if (frequency != 0)
				position = static_cast<float>(playedSound->m_audioSeekPosition) / static_cast<float>(frequency);
			break;
		}
	}
	s_myMutex->Unlock();
	return position;
}

float AudioManager::GetSourceDuration(const std::shared_ptr<AudioSource>& audioSource)
{
	if (!audioSource || !s_channel)
		return 0.0f;

	float duration = 0.0f;
	s_myMutex->Lock();
	for (PlayedSound* playedSound : s_channel->m_playedSounds)
	{
		if (!playedSound->m_needRemove && playedSound->m_audioSource.lock() == audioSource && playedSound->m_audioClipStream)
		{
			const uint32_t frequency = playedSound->m_audioClipStream->GetFrequency();
			if (frequency != 0)
				duration = static_cast<float>(playedSound->m_audioClipStream->GetSampleCount()) / static_cast<float>(frequency);
			break;
		}
	}
	s_myMutex->Unlock();
	return duration;
}

void AudioManager::PlayAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	XASSERT(audioSource != nullptr, "[AudioManager::PlayAudioSource] audioSource is null");

	bool found = false;

	if (audioSource->GetAudioClip() == nullptr)
		return;

	AudioManager::s_myMutex->Lock();

	// Find if the audio source is already playing

	const size_t count = s_channel->m_playedSoundsCount;
	for (size_t i = 0; i < count; i++)
	{
		const auto& playedSound = s_channel->m_playedSounds[i];
		// Ignore finished sounds waiting to be deleted
		if (!playedSound->m_needRemove && playedSound->m_audioSource.lock() == audioSource)
		{
			found = true;
			break;
		}
	}
	AudioManager::s_myMutex->Unlock();

	if (!found)
	{
		// create PlayedSound and copy audio source values
		PlayedSound* newPlayedSound = new PlayedSound();
		newPlayedSound->m_buffer = (short*)calloc((size_t)buffSize, sizeof(short));
		newPlayedSound->m_audioClipStream = std::make_unique<AudioClipStream>();
		newPlayedSound->m_audioClipStream->OpenStream(*audioSource->GetAudioClip());
		newPlayedSound->m_audioClip = audioSource->GetAudioClip().get();
		// Invalid or unsupported file (only mono and stereo are supported)
		if (newPlayedSound->m_audioClipStream->GetChannelCount() == 0)
		{
			delete newPlayedSound;
			return;
		}
		newPlayedSound->m_audioSource = audioSource;
		newPlayedSound->m_bufferSeekPosition = 0;
		newPlayedSound->m_needFillFirstHalfBuffer = true;
		newPlayedSound->m_needFillSecondHalfBuffer = true;

		newPlayedSound->m_volume = audioSource->GetVolume();
		newPlayedSound->m_pan = audioSource->GetPanning();
		newPlayedSound->m_isPlaying = audioSource->IsPlaying();
		newPlayedSound->m_loop = audioSource->IsLooping();

		AudioManager::s_myMutex->Lock();
		s_channel->m_playedSounds.push_back(newPlayedSound);
		s_channel->m_playedSoundsCount++;
		AudioManager::s_myMutex->Unlock();
	}
}

void AudioManager::StopAudioSource(const std::shared_ptr<AudioSource>& audioSource)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	XASSERT(audioSource != nullptr, "[AudioManager::StopAudioSource] audioSource is null");

	AudioManager::s_myMutex->Lock();

	// Stop every sound of the audio source: a finished sound waiting to be deleted can be in the list before the playing one
	const size_t count = s_channel->m_playedSoundsCount;
	for (size_t i = 0; i < count; i++)
	{
		PlayedSound* playedSound = s_channel->m_playedSounds[i];
		if (playedSound->m_audioSource.lock() == audioSource)
		{
			playedSound->m_needRemove = true;
		}
	}

	AudioManager::s_myMutex->Unlock();
}

void AudioManager::StopAudioClip(const AudioClip& audioClip)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	AudioManager::s_myMutex->Lock();
	for (PlayedSound* playedSound : s_channel->m_playedSounds)
	{
		if (playedSound->m_audioClip == &audioClip)
		{
			playedSound->m_needRemove = true;
		}
	}
	AudioManager::s_myMutex->Unlock();

#if defined(_WIN32) || defined(_WIN64) || defined(__LINUX__)
	// Wait for the fill thread to delete the sounds, it may be reading the clip memory
	for (int tryCount = 0; tryCount < 500; tryCount++)
	{
		bool isUsed = false;
		AudioManager::s_myMutex->Lock();
		for (const PlayedSound* playedSound : s_channel->m_playedSounds)
		{
			if (playedSound->m_audioClip == &audioClip)
			{
				isUsed = true;
				break;
			}
		}
		AudioManager::s_myMutex->Unlock();

		if (!isUsed || !Engine::IsRunning(false))
			break;

		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
#endif
}

/// <summary>
/// Remove an audio source from the audio source list
/// </summary>
/// <param name="light"></param>
void AudioManager::RemoveAudioSource(AudioSource* audioSource)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

	XASSERT(audioSource != nullptr, "[AudioManager::RemoveAudioSource] audioSource is null");

	AudioManager::s_myMutex->Lock();
	size_t audioSourceIndex = 0;
	bool found = false;

	// Find audio source index

	const size_t count = s_channel->m_playedSoundsCount;
	for (size_t i = 0; i < count; i++)
	{
		if (s_channel->m_playedSounds[i]->m_audioSource.lock().get() == audioSource)
		{
			audioSourceIndex = i;
			found = true;
			break;
		}
	}

	if (found)
	{
		PlayedSound* playedSound = s_channel->m_playedSounds[audioSourceIndex];
		playedSound->m_needRemove = true;
	}

	AudioManager::s_myMutex->Unlock();
}

#endif // BONES_AUDIO_NIM

MyMutex::MyMutex([[maybe_unused]] const std::string& mutexName)
{
	STACK_DEBUG_OBJECT(STACK_HIGH_PRIORITY);

#if defined(__PS3__)
	sysMutexAttrInitialize(mattr);
	sysMutexCreate(&mutex, &mattr);
#endif
}
