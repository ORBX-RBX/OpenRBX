#ifndef V8DATAMODEL_STATS_H
#define V8DATAMODEL_STATS_H

#include "v8tree/Instance.h"
#include "v8tree/Service.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>

namespace G3D {
class Stopwatch;
}

namespace RBX {

namespace Profiling {
class Profiler;
}

namespace Stats {

extern char sStats[];

extern char sStatsItem[];

class Item : public DescribedNonCreatable<Item, Instance, sStatsItem>
{
protected:
	double val;
	std::string sValue;

	virtual void update() {}

public:
	Item() : val(0) {}
	Item(const char* name) : DescribedNonCreatable<Item, Instance, sStatsItem>(name), val(0) {}

	const std::string& getStringValue()
	{
		update();
		return sValue;
	}

	double getValue()
	{
		update();
		return val;
	}

	std::string getStringValue2()
	{
		update();
		return sValue;
	}

	void setValue(double val, const std::string& sValue)
	{
		this->val = val;
		this->sValue = sValue;
	}

	void formatMem(uint64_t bytes);

	void formatValue(double val, const char* fmt, ...);

	template <class T>
	void formatValue(const T& value);

	void formatPercent(double value);

	Item* createChildItem(const char* name);

	template <class T>
	Item* createChildItem(const char* name, std::function<T()> func);

	Item* createBoundChildItem(const Profiling::Profiler& p);

	template <class T>
	Item* createBoundChildItem(const char* name, const T& v);

	Item* createBoundMemChildItem(const char* name, const unsigned int& v);

protected:
	bool askAddChild(const Instance* instance) const override { return dynamic_cast<const Item*>(instance) != nullptr; }
};

template <>
void Item::formatValue<double>(const double& value);
template <>
void Item::formatValue<int>(const int& value);
template <>
void Item::formatValue<unsigned int>(const unsigned int& value);
template <>
void Item::formatValue<bool>(const bool& value);
template <>
void Item::formatValue<G3D::Stopwatch>(const G3D::Stopwatch& value);

template <class T>
class TypedStatsItem : public Item
{
protected:
	const std::function<T()> func;

public:
	TypedStatsItem(std::function<T()> func) : func(std::move(func)) {}
	TypedStatsItem(const T* value) : func([value] { return *value; }) {}

	void update() override { formatValue(func()); }
};

class TypedMemItem : public TypedStatsItem<unsigned int>
{
public:
	TypedMemItem(const unsigned int* value) : TypedStatsItem<unsigned int>(value) {}

	void update() override { formatMem(func()); }
};

class StatsService : public DescribedNonCreatable<StatsService, Instance, sStats>, public Service
{
public:
	StatsService() : DescribedNonCreatable<StatsService, Instance, sStats>("Stats") {}

protected:
	bool askAddChild(const Instance* instance) const override { return dynamic_cast<const Item*>(instance) != nullptr; }

	XmlElement* write() override { return nullptr; }

public:
};

template <class T>
Item* Item::createChildItem(const char* name, std::function<T()> func)
{
	std::shared_ptr<Item> item = Creatable<Instance>::create<TypedStatsItem<T>>(func);
	item->setName(name);
	item->setParent(this);
	return item.get();
}

template <class T>
Item* Item::createBoundChildItem(const char* name, const T& v)
{
	std::shared_ptr<Item> item = Creatable<Instance>::create<TypedStatsItem<T>>(&v);
	item->setName(name);
	item->setParent(this);
	return item.get();
}

} // namespace Stats
} // namespace RBX

#endif // V8DATAMODEL_STATS_H
