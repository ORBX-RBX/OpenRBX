#ifndef UTIL_SOUND_H
#define UTIL_SOUND_H

#include "reflection/property.h"
#include "reflection/reflection.h"
#include "reflection/type.h"
#include "util/AudioSystem.h"
#include "util/ContentProvider.h"
#include "util/RunStateOwner.h"
#include "util/SoundWorld.h"
#include "v8tree/Instance.h"
#include "v8tree/Service.h"

#include <cstddef>
#include <map>
#include <memory>
#include <string>

extern char sStockSound[];

namespace RBX {

class PartInstance;

namespace Soundscape {

extern char sSoundService[];

extern char sSoundChannel[];

class SoundId : public ContentId
{
public:
	SoundId() {}

	SoundId(const std::string& id) : ContentId(id) {}

	SoundId(const char* id) : ContentId(id) {}

	SoundId(const ContentId& id) : ContentId(id) {}
};

class Sound
{
public:
	Sound(const Sound&) = delete;
	Sound& operator=(const Sound&) = delete;

	Sound(Audio::System* system, SoundId id, bool is3D);
	~Sound();

	const std::shared_ptr<Audio::SoundData>& get(bool allowSync = false);
	void detatch();
	void release();
	std::size_t getMemoryUsed() const;

private:
	std::shared_ptr<Audio::SoundData> data;
	Audio::System* system;

public:
	int refCount;
	const SoundId id;
	const bool is3D;
};

class SoundChannel;

enum ReverbType
{
	NoReverb = 0,
	GenericReverb = 1,
	PaddedCell = 2,
	Room = 3,
	Bathroom = 4,
	LivingRoom = 5,
	StoneRoom = 6,
	Auditorium = 7,
	ConcertHall = 8,
	Cave = 9,
	Arena = 10,
	Hangar = 11,
	CarpettedHallway = 12,
	Hallway = 13,
	StoneCorridor = 14,
	Alley = 15,
	Forest = 16,
	City = 17,
	Mountains = 18,
	Quarry = 19,
	Plain = 20,
	ParkingLot = 21,
	SewerPipe = 22,
	UnderWater = 23
};

class SoundService : public DescribedCreatable<SoundService, Instance, sSoundService>,
					 public Service,
					 public Listener<RunService, Heartbeat>
{
private:
	using StockSounds = std::map<SoundType, std::shared_ptr<SoundChannel>>;

	std::unique_ptr<Audio::System> system;
	StockSounds stockSounds;
	float dopplerscale;
	float distancefactor;
	float rolloffscale;

	std::shared_ptr<Instance> statsItem;
	ReverbType ambientReverb;
	double nextGarbageCollectTime;

	using LoadedSounds = std::map<SoundId, std::shared_ptr<Sound>>;

	LoadedSounds loadedSounds;
	LoadedSounds loaded3DSounds;

	bool mySoundDisabled;

public:
	static bool soundDisabled;

	std::shared_ptr<Sound> loadSound(SoundId id, bool is3D);

	bool enabled() const { return system != nullptr; }

	void disable();

	SoundService();

	~SoundService() override;

	void playSound(SoundType soundType);

	std::string getVersion() const { return system->getVersion(); }

private:
	static void getSoundStats(
		const LoadedSounds& sounds, unsigned int& numSounds, unsigned int& numUnusedSounds, std::size_t& memoryUsed
	);

public:
	void getSoundStats(unsigned int& numSounds, unsigned int& numUnusedSounds, std::size_t& memoryUsed) const;

	ReverbType getAmbientReverb() const { return ambientReverb; }

	void setAmbientReverb(const ReverbType& value);

	static Reflection::BoundProp<float, 1> prop_dopplerscale;
	static Reflection::BoundProp<float, 1> prop_distancefactor;
	static Reflection::BoundProp<float, 1> prop_rolloffscale;
	static Reflection::EnumPropDescriptor<SoundService, ReverbType> prop_AmbientReverb;

private:
	void openAudio();
	void closeAudio();
	void garbageCollectSounds();
	static void gcSounds(LoadedSounds& sounds);

protected:
	void onEvent(const RunService* source, Heartbeat event) override;
	void onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider) override;

private:
	void loadStockSounds();
	void loadStockSound(SoundType soundType, std::string file);
	void update3DSettings();
	void on3DSettingChanged(const Reflection::PropertyDescriptor&) { update3DSettings(); }
	void updateAmbientReverb();

	friend class SoundChannel;
};

class SoundChannel : public DescribedCreatable<SoundChannel, Instance, sSoundChannel>,
					 public Listener<RunService, Heartbeat>
{
public:
	SoundChannel();

	~SoundChannel() override;

	void setSoundId(SoundId value);
	SoundId getSoundId() const;

	float getVolume() const;
	void setVolume(float value);

	bool getLooped() const;
	void setLooped(bool value);

	bool getPlaying() const;
	void setPlaying(bool value);

	int getPlayCount() const;
	void setPlayCount(int value);

	void play();
	void pause();
	void stop();

	bool isPlaying() const;
	bool isPaused() const;

	static Reflection::BoundProp<bool, 1> sound_desc_playOnRemove;

protected:
	bool askSetParent(const Instance* parent) const override;

	void onAncestorChanged(const AncestorChanged& event) override;

	void onServiceProvider(const ServiceProvider* oldProvider, const ServiceProvider* newProvider) override;

	void onEvent(const RunService* source, Heartbeat event) override;

private:
	void updateListenState();
	void updateLooped();
	void update3D(const Audio::Channel& channel);
	void playSound(Instance* context, bool allowSync = false);
	void playSound();
	void releaseChannel();

public:
	void onChannelEnd();

private:
	std::shared_ptr<Sound> sound;
	Audio::Channel channel;
	SoundId soundId;
	float volume;
	bool playOnRemove;
	bool is3D : 1;
	bool looped : 1;
	bool playing : 1;
	bool pendingPlay : 1;
	bool soundDisabled : 1;
	int playCount;
	int pendingPlayTicks;
	PartInstance* part;
};

} // namespace Soundscape

void registerSound();

namespace Reflection {

template <>
const Type& Type::singleton<Soundscape::SoundId>();
template <>
void TypedPropertyDescriptor<Soundscape::SoundId>::readValue(
	DescribedBase* instance, const XmlElement* element, IReferenceBinder& binder
) const;
template <>
void TypedPropertyDescriptor<Soundscape::SoundId>::writeValue(const DescribedBase* instance, XmlElement* element) const;
template <>
bool TypedPropertyDescriptor<Soundscape::SoundId>::hasStringValue() const;
template <>
std::string TypedPropertyDescriptor<Soundscape::SoundId>::getStringValue(const DescribedBase* instance) const;
template <>
bool TypedPropertyDescriptor<Soundscape::SoundId>::setStringValue(
	DescribedBase* instance, const std::string& text
) const;

} // namespace Reflection

} // namespace RBX

#endif // UTIL_SOUND_H
