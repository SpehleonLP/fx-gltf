#include "agi_articulation.h"
#include "Support/unsafe_view.hpp"
#include "fx/gltf_tables.h"
#include <yyjson/src/yyjson.h>
#include <cctype>

std::string_view std::to_stringview(AGI::Articulations::Articulation::StageParameters::StageType type)
{
typedef AGI::Articulations::Articulation::StageParameters::StageType StageType;
	switch (type)
	{
	case StageType::xTranslate:   return "xTranslate";  break;
	case StageType::yTranslate:   return "yTranslate";  break;
	case StageType::zTranslate:   return "zTranslate";  break;
	case StageType::xRotate:      return "xRotate";  break;
	case StageType::yRotate:      return "yRotate";  break;
	case StageType::zRotate:      return "zRotate";  break;
	case StageType::xScale:       return "xScale";  break;
	case StageType::yScale:       return "yScale";  break;
	case StageType::zScale:       return "zScale";  break;
	case StageType::uniformScale: return "uniformScale";  break;
		default: throw fx::gltf::invalid_gltf_document("Unknown Articulation.Stage.StageType value");
	}
}

namespace AGI
{

using Schema::UnknownKeys;
using fx::gltf::kDefault;
using Articulation = Articulations::Articulation;
using Stage = Articulation::Stage;

// A stage of type None, or of a type past the list, has no word and cannot be written.
static const char* const k_stageTypeNames[] = { "xTranslate", "yTranslate", "zTranslate", "xRotate", "yRotate", "zRotate",
	"xScale", "yScale", "zScale", "uniformScale" };
static const int32_t k_stageTypeValues[] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 };
static const Schema::EnumWords k_stageTypes{ k_stageTypeNames, k_stageTypeValues, 10 };

static const Schema::Field k_stageFields[] = {
	FX_ROW(Stage, name, String, .write_default = true),
	FX_ROW(Stage, type, Enum, .write_default = true, .enums = &k_stageTypes, .enum_size = 1),
	FX_ROW(Stage, minimumValue, Float, .write_default = true),
	FX_ROW(Stage, maximumValue, Float, .write_default = true),
	FX_ROW(Stage, initialValue, Float, .write_default = true),
	FX_EXTENSIONS_AND_EXTRAS(Stage),
};

// maximumSpeed/maximumAcceleration are NOT stage properties -- they live in
// extras.chachaMaximumSpeed/chachaMaximumAcceleration. Deliberately NO fallback to the legacy
// top-level "maximumVelocity"/"maximumEffort" keys this struct used to serialize: the user
// explicitly ruled out backward compatibility here. A file written by an older fx-gltf that still
// has those top-level keys loses those values on reload -- both members fall back to their 1.f
// default.
static bool ReadStageLimits(void* out, std::string& why)
{
	auto & stage = *static_cast<Stage*>(out);
	yyjson_mut_val* const extras = stage.extensionsAndExtras.extras.root();
	auto const read = [&](char const* key, float & value)
	{
		yyjson_mut_val* const held = yyjson_mut_obj_get(extras, key);
		if(held && !yyjson_mut_is_num(held))
		{
			why = std::string("extras.") + key + " is not a number";
			return false;
		}
		value = held ? float(yyjson_mut_get_num(held)) : 1.f;
		return true;
	};
	return read("chachaMaximumSpeed", stage.maximumSpeed) && read("chachaMaximumAcceleration", stage.maximumAcceleration);
}

static const Schema::Set k_stageSet{ k_stageFields, &kDefault<Stage>, "articulation.stage", UnknownKeys::Ignore, nullptr, ReadStageLimits };

// The typed members are the source of truth: they win over a hand-authored value under the same key,
// and every other key the caller put in extras stays. Only written when they differ from the 1.f
// default, so a stage nobody set these on doesn't gain a meaningless extras entry.
void StoreStageLimits(Articulations & articulations)
{
	auto const store = [](fx::gltf::raw_extras & held, char const* key, float value)
	{
		if(value == 1.f)
		{
			return;
		}
		if(!yyjson_mut_is_obj(held.extras.root()))
		{
			yyjson_mut_doc* const doc = yyjson_mut_doc_new(nullptr);
			yyjson_mut_doc_set_root(doc, yyjson_mut_obj(doc));
			held.extras = Schema::raw_value(doc);
		}
		yyjson_mut_doc* const doc = held.extras.doc();
		yyjson_mut_obj_put(held.extras.root(), yyjson_mut_str(doc, key), yyjson_mut_float(doc, value));
	};
	for(auto & articulation : articulations.articulations)
	{
		for(auto & stage : articulation.stages)
		{
			store(stage.extensionsAndExtras, "chachaMaximumSpeed", stage.maximumSpeed);
			store(stage.extensionsAndExtras, "chachaMaximumAcceleration", stage.maximumAcceleration);
		}
	}
}

static const Schema::Field k_articulationFields[] = {
	FX_ROW(Articulation, name, String),
	FX_LIST(Articulation, stages, k_stageSet),
	FX_FLOATS(Articulation, pointingVector, 3, .write_default = true),
};
static const Schema::Set k_articulationSet{ k_articulationFields, &kDefault<Articulation>, "articulation", UnknownKeys::Ignore };

static const Schema::Field k_articulationsFields[] = {
	FX_LIST(Articulations, articulations, k_articulationSet),
};
const Schema::Set kArticulationsSet{ k_articulationsFields, &kDefault<Articulations>, "AGI_articulations", UnknownKeys::Ignore };

static const Schema::Field k_nodeArticulationFields[] = {
	FX_ROW(NodeArticulation, articulationName, String),
	FX_ROW(NodeArticulation, isAttachPoint, Bool),
};
const Schema::Set kNodeArticulationSet{ k_nodeArticulationFields, &kDefault<NodeArticulation>, "AGI_articulations", UnknownKeys::Ignore };

int Articulations::Find(std::string_view name) const
{
	if(name.empty())
	{
		return -1;
	}
	for(size_t i = 0; i < articulations.size(); ++i)
	{
		if(articulations[i].name == name)
		{
			return int(i);
		}
	}
	return -1;
}

bool Articulations::Articulation::empty() const
{
	return stages.empty()
		&& name.empty()
		&& pointingVector == fx::gltf::defaults::NullVec3;
}

AGI_Lock AGI_LockFromArticulations(Articulations::Articulation const& it)
{
	int lock = AGI_Lock::All;

	for(auto const& stage : it.stages)
	{
		int id = 1 << ((int)stage.type-1);

		if(stage.minimumValue != stage.maximumValue)
		{
			(int&)lock &= ~id;
		}
	}
	
	return (AGI_Lock)lock;
}

AGI_Lock AGI_LockFromArticulations(unsafe_view<Articulations::Articulation::StageParameters> stages)
{
	int lock = AGI_Lock::All;

	for(auto const& stage : stages)
	{
		int id = 1 << ((int)stage.type-1);

		if(stage.minimumValue != stage.maximumValue)
		{
			(int&)lock &= ~id;
		}
	}
	
	return (AGI_Lock)lock;
}

// A node name opts axes out of articulation: `LOCK…<group><axes>…[:rest]`, groups T, R, S with
// axes x y z (u, uniform scale, in S), or a whole `_`-delimited token `all`. The parse stops at
// ':' and never reads past the view; each group is read once.
AGI_Lock AGI_LockFromString(std::string_view name)
{
	if(name.substr(0, 4) != "LOCK")
		return {};

	std::string_view const tokens = name.substr(0, name.find(':'));
	// `all` is a whole token, so `LOCK_Tx_ball` is not All; the scan starts after the prefix.
	for(size_t b = 4; b <= tokens.size();)
	{
		size_t e = tokens.find('_', b);
		if(e == std::string_view::npos) e = tokens.size();
		if(tokens.substr(b, e - b) == "all")
			return All;
		b = e + 1;
	}

	int lock = 0;
	for(size_t i = tokens.find_first_of("TRS"); i != std::string_view::npos; i = tokens.find_first_of("TRS", i))
	{
		char const group = tokens[i++];
		int flags = 0;
		for(; i < tokens.size(); ++i)
		{
			int const c = std::tolower(static_cast<unsigned char>(tokens[i]));
			if('x' <= c && c <= 'z')           flags |= 1 << (c - 'x');
			else if(c == 'u' && group == 'S')  flags |= 8;
			else                               break;
		}
		lock |= flags << (group == 'T' ? 0 : group == 'R' ? 3 : 6);
	}
	return (AGI_Lock)lock;
}

}
