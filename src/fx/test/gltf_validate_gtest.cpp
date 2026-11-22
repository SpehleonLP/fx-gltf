// Each rule a loaded glTF document satisfies, broken one way at a time in a document that otherwise
// satisfies them all. Where a break is reported is part of what is pinned: its path is all an author has.
#include "fx/gltf_validate.h"
#include "fx/gltf.h"
#include "fx/extensions/extensionsandextras.h"
#include "Schema/schema_raw_gtest.h"
#include "Support/load_record.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <climits>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <sstream>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{

using fx::gltf::Accessor;
using fx::gltf::Document;
using CT = Accessor::ComponentType;
using AT = Accessor::Type;
using Path = fx::gltf::Animation::Channel::Target::Path;

std::string Join(std::vector<std::string> const& path)
{
	std::string out;
	for (std::string const& segment : path)
	{
		out += (out.empty() ? "" : "/") + segment;
	}
	return out;
}

bool Reports(load_record const& record, std::string const& path)
{
	return std::any_of(record.validation.begin(), record.validation.end(), [&](load_entry const& entry)
	{
		return entry.severity == load_severity::Error && Join(entry.path) == path && !entry.text.empty();
	});
}

template <typename T>
int32_t AddView(Document & doc, std::vector<T> const& values)
{
	auto const bytes = std::as_bytes(std::span(values));
	auto & buffer = doc.buffers[0];
	while (buffer.data.size() % 4)
	{
		buffer.data.push_back({});
	}
	fx::gltf::BufferView view;
	view.buffer = 0;
	view.byteOffset = uint32_t(buffer.data.size());
	view.byteLength = uint32_t(bytes.size());
	buffer.data.insert(buffer.data.end(), bytes.begin(), bytes.end());
	buffer.byteLength = uint32_t(buffer.data.size());
	doc.bufferViews.push_back(std::move(view));
	return int32_t(doc.bufferViews.size()) - 1;
}

template <typename T>
uint32_t Add(Document & doc, CT component, AT type, std::vector<T> const& values)
{
	Accessor accessor;
	accessor.bufferView = AddView(doc, values);
	accessor.componentType = component;
	accessor.type = type;
	accessor.count = uint32_t(values.size() / size_t(Accessor::GetNoComponentsInType(type)));
	doc.accessors.push_back(std::move(accessor));
	return uint32_t(doc.accessors.size()) - 1;
}

// Where Good() keeps what the rows below break.
enum : uint32_t
{
	kPosition, kJoints, kWeights, kIndices, kMatrices, kTimes, kMoves, kMorphs, kMorph, kNormal, kTangent, kTexCoord, kColor, kTurns
};

void MakeSparse(Document & doc, Accessor & accessor, std::vector<uint16_t> const& indices)
{
	accessor.sparse.count = int32_t(indices.size());
	accessor.sparse.indices.bufferView = uint32_t(AddView(doc, indices));
	accessor.sparse.indices.componentType = CT::UnsignedShort;
	accessor.sparse.values.bufferView = uint32_t(AddView(doc, std::vector<float>(indices.size() * 4)));
}

Document Good()
{
	Document doc;
	doc.buffers.emplace_back();
	auto const floats = [](size_t count) { return std::vector<float>(count); };
	Add(doc, CT::Float, AT::Vec3, floats(12));
	doc.accessors[kPosition].min = doc.accessors[kPosition].max = { 0, 0, 0 };
	Add(doc, CT::UnsignedByte, AT::Vec4, std::vector<uint8_t>{ 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1, 0, 1 });
	Add(doc, CT::Float, AT::Vec4, floats(16));
	Add(doc, CT::UnsignedShort, AT::Scalar, std::vector<uint16_t>{ 0, 1, 2, 1, 2, 3 });
	Add(doc, CT::Float, AT::Mat4, floats(32));
	Add(doc, CT::Float, AT::Scalar, std::vector<float>{ 0, 1 });
	Add(doc, CT::Float, AT::Vec3, floats(6));
	Add(doc, CT::Float, AT::Scalar, floats(2));
	Accessor morph;
	morph.componentType = CT::Float;
	morph.type = AT::Vec3;
	morph.count = 4;
	doc.accessors.push_back(morph);
	MakeSparse(doc, doc.accessors[kMorph], { 1, 3 });
	Add(doc, CT::Float, AT::Vec3, floats(12));
	Add(doc, CT::Float, AT::Vec4, floats(16));
	Add(doc, CT::Float, AT::Vec2, floats(8));
	Add(doc, CT::Float, AT::Vec4, floats(16));
	Add(doc, CT::Float, AT::Vec4, floats(8));

	fx::gltf::Image image;
	image.bufferView = AddView(doc, std::vector<uint8_t>(4));
	doc.images.push_back(std::move(image));
	doc.samplers.emplace_back();
	fx::gltf::Texture texture;
	texture.sampler = texture.source = 0;
	doc.textures.push_back(std::move(texture));
	fx::gltf::Material material;
	material.normalTexture.index = material.occlusionTexture.index = material.emissiveTexture.index = 0;
	material.pbrMetallicRoughness.baseColorTexture.index = material.pbrMetallicRoughness.metallicRoughnessTexture.index = 0;
	doc.materials.push_back(std::move(material));
	doc.cameras.emplace_back();

	fx::gltf::Primitive primitive;
	primitive.attributes = { { "POSITION", kPosition }, { "NORMAL", kNormal }, { "TANGENT", kTangent }, { "TEXCOORD_0", kTexCoord },
		{ "COLOR_0", kColor }, { "JOINTS_0", kJoints }, { "WEIGHTS_0", kWeights }, { "_CUSTOM", kWeights } };
	primitive.targets = { { { "POSITION", kMorph } } };
	primitive.indices = kIndices;
	primitive.material = 0;
	fx::gltf::Mesh mesh;
	mesh.weights = { 0 };
	mesh.primitives = { primitive, primitive };
	doc.meshes.push_back(std::move(mesh));

	doc.nodes.resize(3);
	doc.nodes[0].camera = doc.nodes[0].mesh = doc.nodes[0].skin = 0;
	doc.nodes[0].weights = { 0 };
	doc.nodes[0].children = { 1 };
	doc.nodes[1].children = { 2 };
	fx::gltf::Scene scene;
	scene.nodes = { 0 };
	doc.scenes.push_back(std::move(scene));
	doc.scene = 0;
	fx::gltf::Skin skin;
	skin.joints = { 1, 2 };
	skin.inverseBindMatrices = kMatrices;
	skin.skeleton = 1;
	doc.skins.push_back(std::move(skin));

	fx::gltf::Animation animation;
	animation.samplers.resize(3);
	animation.channels.resize(3);
	uint32_t const outputs[] = { kMoves, kMorphs, kTurns };
	Path const paths[] = { Path::Translation, Path::Weights, Path::Rotation };
	for (int32_t i = 0; i < 3; ++i)
	{
		animation.samplers[size_t(i)].input = kTimes;
		animation.samplers[size_t(i)].output = int32_t(outputs[i]);
		animation.channels[size_t(i)].sampler = i;
		animation.channels[size_t(i)].target.node = 0;
		animation.channels[size_t(i)].target.path = paths[i];
	}
	doc.animations.push_back(std::move(animation));
	return doc;
}

bool Passes(Document const& doc, load_record & record, fx::gltf::buffer_bytes bytes = fx::gltf::buffer_bytes::Loaded)
{
	record = load_record();
	bool const ok = Validate(doc, bytes, record);
	EXPECT_EQ(ok, record.validation.empty());
	EXPECT_TRUE(record.reading.empty());
	return ok;
}

template <typename T>
void Write(Document & doc, uint32_t accessor, size_t lane, T value)
{
	auto const& view = doc.bufferViews[size_t(doc.accessors[accessor].bufferView)];
	std::memcpy(doc.buffers[0].data.data() + view.byteOffset + lane * sizeof(T), &value, sizeof(T));
}

void WriteSparseIndex(Document & doc, size_t at, uint16_t value)
{
	auto const& view = doc.bufferViews[doc.accessors[kMorph].sparse.indices.bufferView];
	std::memcpy(doc.buffers[0].data.data() + view.byteOffset + at * sizeof(value), &value, sizeof(value));
}

// --- rule 1 -----------------------------------------------------------------------------------

struct index_row
{
	char const* path;
	enum { Optional, Required, Unsigned } kind;
	std::function<void(Document &, int64_t)> set;
	std::function<size_t(Document const&)> size;
};

#define INDEX_ROW(path, kind, member, array) \
	{ path, index_row::kind, [](Document & doc, int64_t value) { doc.member = decltype(doc.member)(value); }, \
	  [](Document const& doc) { return doc.array.size(); } }

index_row const kIndexRows[] = {
	INDEX_ROW("accessors/[0]/bufferView", Optional, accessors[0].bufferView, bufferViews),
	INDEX_ROW("accessors/[8]/sparse/indices/bufferView", Unsigned, accessors[kMorph].sparse.indices.bufferView, bufferViews),
	INDEX_ROW("accessors/[8]/sparse/values/bufferView", Unsigned, accessors[kMorph].sparse.values.bufferView, bufferViews),
	INDEX_ROW("bufferViews/[0]/buffer", Required, bufferViews[0].buffer, buffers),
	INDEX_ROW("images/[0]/bufferView", Optional, images[0].bufferView, bufferViews),
	INDEX_ROW("textures/[0]/sampler", Optional, textures[0].sampler, samplers),
	INDEX_ROW("textures/[0]/source", Optional, textures[0].source, images),
	INDEX_ROW("materials/[0]/normalTexture/index", Optional, materials[0].normalTexture.index, textures),
	INDEX_ROW("materials/[0]/occlusionTexture/index", Optional, materials[0].occlusionTexture.index, textures),
	INDEX_ROW("materials/[0]/emissiveTexture/index", Optional, materials[0].emissiveTexture.index, textures),
	INDEX_ROW("materials/[0]/pbrMetallicRoughness/baseColorTexture/index", Optional, materials[0].pbrMetallicRoughness.baseColorTexture.index, textures),
	INDEX_ROW("materials/[0]/pbrMetallicRoughness/metallicRoughnessTexture/index", Optional, materials[0].pbrMetallicRoughness.metallicRoughnessTexture.index, textures),
	INDEX_ROW("meshes/[0]/primitives/[0]/material", Optional, meshes[0].primitives[0].material, materials),
	INDEX_ROW("meshes/[0]/primitives/[0]/indices", Optional, meshes[0].primitives[0].indices, accessors),
	INDEX_ROW("meshes/[0]/primitives/[0]/attributes/POSITION", Unsigned, meshes[0].primitives[0].attributes["POSITION"], accessors),
	INDEX_ROW("meshes/[0]/primitives/[0]/attributes/_CUSTOM", Unsigned, meshes[0].primitives[0].attributes["_CUSTOM"], accessors),
	INDEX_ROW("meshes/[0]/primitives/[0]/targets/[0]/POSITION", Unsigned, meshes[0].primitives[0].targets[0]["POSITION"], accessors),
	INDEX_ROW("nodes/[0]/camera", Optional, nodes[0].camera, cameras),
	INDEX_ROW("nodes/[0]/mesh", Optional, nodes[0].mesh, meshes),
	INDEX_ROW("nodes/[0]/skin", Optional, nodes[0].skin, skins),
	INDEX_ROW("nodes/[0]/children/[0]", Required, nodes[0].children[0], nodes),
	INDEX_ROW("scene", Optional, scene, scenes),
	INDEX_ROW("scenes/[0]/nodes/[0]", Unsigned, scenes[0].nodes[0], nodes),
	INDEX_ROW("skins/[0]/inverseBindMatrices", Optional, skins[0].inverseBindMatrices, accessors),
	INDEX_ROW("skins/[0]/skeleton", Optional, skins[0].skeleton, nodes),
	INDEX_ROW("skins/[0]/joints/[1]", Unsigned, skins[0].joints[1], nodes),
	INDEX_ROW("animations/[0]/samplers/[0]/input", Required, animations[0].samplers[0].input, accessors),
	INDEX_ROW("animations/[0]/samplers/[0]/output", Required, animations[0].samplers[0].output, accessors),
	INDEX_ROW("animations/[0]/channels/[0]/sampler", Required, animations[0].channels[0].sampler, animations[0].samplers),
	INDEX_ROW("animations/[0]/channels/[0]/target/node", Optional, animations[0].channels[0].target.node, nodes),
};
#undef INDEX_ROW

TEST(GltfValidate, GoodDocumentPasses)
{
	load_record record;
	EXPECT_TRUE(Passes(Good(), record)) << FormatLoadRecord(record);
	EXPECT_TRUE(Passes(Good(), record, fx::gltf::buffer_bytes::Skipped)) << FormatLoadRecord(record);
	EXPECT_TRUE(Passes(Document(), record)) << FormatLoadRecord(record);
}

TEST(GltfValidate, EveryIndexIsInRangeOrItsSentinel)
{
	for (index_row const& row : kIndexRows)
	{
		SCOPED_TRACE(row.path);
		int64_t const size = int64_t(row.size(Good()));
		std::vector<int64_t> bad = { size, -2, INT32_MAX, INT32_MIN };
		if (row.kind != index_row::Optional)
		{
			bad.push_back(-1); // UINT32_MAX where the member is unsigned
		}
		for (int64_t const value : bad)
		{
			Document doc = Good();
			row.set(doc, value);
			for (auto const bytes : { fx::gltf::buffer_bytes::Loaded, fx::gltf::buffer_bytes::Skipped })
			{
				load_record record;
				EXPECT_FALSE(Passes(doc, record, bytes)) << value;
				EXPECT_TRUE(Reports(record, row.path)) << value << "\n" << FormatLoadRecord(record);
			}
		}
		if (row.kind == index_row::Optional)
		{
			Document doc = Good();
			row.set(doc, -1);
			load_record record;
			EXPECT_TRUE(Passes(doc, record)) << FormatLoadRecord(record);
		}
	}
}

// --- the rules about what the document says of its data ---------------------------------------

struct break_row
{
	char const* name;
	char const* path;
	void (*apply)(Document &);
	bool needsBytes{false};
};

fx::gltf::Primitive & Prim(Document & doc)
{
	return doc.meshes[0].primitives[0];
}

fx::gltf::BufferView & ViewOf(Document & doc, uint32_t accessor)
{
	return doc.bufferViews[size_t(doc.accessors[accessor].bufferView)];
}

void Dangle(Document & doc, char const* name, AT type, uint32_t count)
{
	Accessor accessor;
	accessor.componentType = CT::Float;
	accessor.type = type;
	accessor.count = count;
	doc.accessors.push_back(std::move(accessor));
	Prim(doc).attributes[name] = uint32_t(doc.accessors.size()) - 1;
}

break_row const kBreaks[] = {
	// 2: extents
	{ "view past its buffer", "bufferViews/[0]", [](Document & doc) { doc.bufferViews[0].byteLength = doc.buffers[0].byteLength + 1; } },
	{ "view offset past its buffer", "bufferViews/[0]", [](Document & doc) { doc.bufferViews[0].byteOffset = doc.buffers[0].byteLength; } },
	{ "view extent wraps 32 bits", "bufferViews/[0]", [](Document & doc) { doc.bufferViews[0].byteOffset = UINT32_MAX - 3; doc.bufferViews[0].byteLength = 48; } },
	{ "accessor one past its view", "accessors/[0]", [](Document & doc) { doc.accessors[kPosition].byteOffset = 1; } },
	{ "accessor count past its view", "accessors/[5]", [](Document & doc) { doc.accessors[kTimes].count = 3; } },
	{ "accessor offset wraps 32 bits", "accessors/[0]", [](Document & doc) { doc.accessors[kPosition].byteOffset = UINT32_MAX - 11; } },
	{ "accessor count times stride wraps 64 bits' low half", "accessors/[0]", [](Document & doc) { doc.accessors[kPosition].count = 0x15555556u; ViewOf(doc, kPosition).byteStride = 12; } },
	{ "empty accessor past its view", "accessors/[0]", [](Document & doc) { doc.accessors[kPosition].count = 0; doc.accessors[kPosition].byteOffset = 49; } },
	{ "stride puts the last element past the view", "accessors/[0]", [](Document & doc) { ViewOf(doc, kPosition).byteStride = 16; } },
	{ "stride smaller than the element", "accessors/[0]", [](Document & doc) { ViewOf(doc, kPosition).byteStride = 8; } },
	{ "unknown component type", "accessors/[0]/componentType", [](Document & doc) { doc.accessors[kPosition].componentType = CT(5127); } },
	{ "no component type", "accessors/[0]/componentType", [](Document & doc) { doc.accessors[kPosition].componentType = CT::None; } },
	{ "signed int component", "accessors/[0]/componentType", [](Document & doc) { doc.accessors[kPosition].componentType = CT::Int; } },
	{ "no element type", "accessors/[0]/type", [](Document & doc) { doc.accessors[kPosition].type = AT::None; } },
	{ "sparse count past the accessor", "accessors/[8]/sparse/count", [](Document & doc) { doc.accessors[kMorph].sparse.count = 5; } },
	{ "negative sparse count", "accessors/[8]/sparse/count", [](Document & doc) { doc.accessors[kMorph].sparse.count = -1; } },
	{ "sparse index type is signed", "accessors/[8]/sparse/indices/componentType", [](Document & doc) { doc.accessors[kMorph].sparse.indices.componentType = CT::Short; } },
	{ "sparse index type is float", "accessors/[8]/sparse/indices/componentType", [](Document & doc) { doc.accessors[kMorph].sparse.indices.componentType = CT::Float; } },
	{ "sparse indices past their view", "accessors/[8]/sparse/indices", [](Document & doc) { doc.accessors[kMorph].sparse.indices.byteOffset = 1; } },
	{ "sparse indices offset wraps 32 bits", "accessors/[8]/sparse/indices", [](Document & doc) { doc.accessors[kMorph].sparse.indices.byteOffset = UINT32_MAX - 3; } },
	{ "sparse values past their view", "accessors/[8]/sparse/values", [](Document & doc) { doc.accessors[kMorph].sparse.values.byteOffset = 12; } },

	// 3: bytes
	{ "buffer shorter than its length", "buffers/[0]", [](Document & doc) { doc.buffers[0].data.pop_back(); }, true },
	{ "file shorter than the length", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 4; doc.buffers[1].uri = "unread.bin"; }, true },
	{ "accessor in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; ViewOf(doc, kNormal).buffer = 1; }, true },
	{ "image in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[size_t(doc.images[0].bufferView)].buffer = 1; }, true },
	{ "sparse indices in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[doc.accessors[kMorph].sparse.indices.bufferView].buffer = 1; }, true },
	{ "sparse values in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[doc.accessors[kMorph].sparse.values.bufferView].buffer = 1; }, true },

	// 4: forest
	{ "node is its own child", "nodes/[0]", [](Document & doc) { doc.nodes[0].children = { 0 }; } },
	{ "two parents", "nodes/[1]/children/[0]", [](Document & doc) { doc.nodes[0].children.push_back(2); } },
	{ "one parent names a child twice", "nodes/[0]/children/[1]", [](Document & doc) { doc.nodes[0].children.push_back(1); } },
	{ "cycle", "nodes/[0]", [](Document & doc) { doc.nodes[2].children = { 0 }; } },

	// 5: counts
	{ "attribute of another count", "meshes/[0]/primitives/[0]/attributes/NORMAL", [](Document & doc) { doc.accessors[kNormal].count = 3; } },
	{ "custom attribute of another count", "meshes/[0]/primitives/[0]/attributes/_CUSTOM", [](Document & doc) { Dangle(doc, "_CUSTOM", AT::Scalar, 5); } },
	{ "morph target of another count", "meshes/[0]/primitives/[0]/targets/[0]/POSITION", [](Document & doc) { doc.accessors[kMorph].count = 5; } },
	{ "primitives of a mesh differ in morph targets", "meshes/[0]/primitives/[1]/targets", [](Document & doc) { doc.meshes[0].primitives[1].targets.clear(); } },
	{ "mesh weights without a target each", "meshes/[0]/weights", [](Document & doc) { doc.meshes[0].weights = { 0, 0 }; } },
	{ "node weights without a target each", "nodes/[0]/weights", [](Document & doc) { doc.nodes[0].weights = { 0, 0 }; } },
	{ "fewer inverse bind matrices than joints", "skins/[0]/inverseBindMatrices", [](Document & doc) { doc.accessors[kMatrices].count = 1; } },
	{ "more inverse bind matrices than joints", "skins/[0]/inverseBindMatrices", [](Document & doc) { doc.skins[0].joints = { 1 }; } },
	{ "skin without joints", "skins/[0]/joints", [](Document & doc) { doc.skins[0].joints.clear(); } },
	{ "fewer values than keys", "animations/[0]/channels/[0]", [](Document & doc) { doc.accessors[kMoves].count = 1; } },
	{ "cubic output without tangents", "animations/[0]/channels/[0]", [](Document & doc) { doc.animations[0].samplers[0].interpolation = fx::gltf::Animation::Sampler::Type::CubicSpline; } },
	{ "weights without one per target", "animations/[0]/channels/[1]", [](Document & doc) { for(auto & p : doc.meshes[0].primitives) { p.targets.push_back(p.targets[0]); } doc.meshes[0].weights = doc.nodes[0].weights = { 0, 0 }; } },
	{ "weights of a mesh with no targets", "animations/[0]/channels/[1]", [](Document & doc) { for(auto & p : doc.meshes[0].primitives) { p.targets.clear(); } doc.meshes[0].weights.clear(); doc.nodes[0].weights.clear(); } },
	{ "sampler without keys", "animations/[0]/samplers/[0]/input", [](Document & doc) { doc.accessors[kTimes].count = 0; } },

	// 6: types
	{ "indices are signed", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { doc.accessors[kIndices].componentType = CT::Short; } },
	{ "indices are float", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { Prim(doc).indices = kTimes; } },
	{ "indices are vectors", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { doc.accessors[kIndices].type = AT::Vec2; doc.accessors[kIndices].count = 3; } },
	{ "indices are spaced", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { ViewOf(doc, kIndices).byteStride = 4; doc.accessors[kIndices].count = 3; } },
	{ "inverse bind matrices are not MAT4", "skins/[0]/inverseBindMatrices", [](Document & doc) { doc.skins[0].inverseBindMatrices = kTurns; } },
	{ "inverse bind matrices are not FLOAT", "skins/[0]/inverseBindMatrices", [](Document & doc) { doc.accessors[kMatrices].componentType = CT::UnsignedInt; } },
	{ "animation input is not FLOAT", "animations/[0]/samplers/[0]/input", [](Document & doc) { doc.accessors[kTimes].componentType = CT::UnsignedInt; } },
	{ "animation input is not SCALAR", "animations/[0]/samplers/[0]/input", [](Document & doc) { doc.animations[0].samplers[0].input = kMoves; } },
	{ "translation is not VEC3", "animations/[0]/channels/[0]", [](Document & doc) { doc.animations[0].samplers[0].output = kMorphs; } },
	{ "scale is not VEC3", "animations/[0]/channels/[0]", [](Document & doc) { doc.animations[0].channels[0].target.path = Path::Scale; doc.animations[0].samplers[0].output = kTurns; } },
	{ "rotation is not VEC4", "animations/[0]/channels/[2]", [](Document & doc) { doc.animations[0].samplers[2].output = kMoves; } },
	{ "weights are not SCALAR", "animations/[0]/channels/[1]", [](Document & doc) { doc.animations[0].samplers[1].output = kMoves; } },
	{ "POSITION is not VEC3", "meshes/[0]/primitives/[0]/attributes/POSITION", [](Document & doc) { Dangle(doc, "POSITION", AT::Vec2, 4); } },
	{ "POSITION has no min", "meshes/[0]/primitives/[0]/attributes/POSITION", [](Document & doc) { doc.accessors[kPosition].min.clear(); } },
	{ "POSITION has a short max", "meshes/[0]/primitives/[0]/attributes/POSITION", [](Document & doc) { doc.accessors[kPosition].max.pop_back(); } },
	{ "NORMAL is not VEC3", "meshes/[0]/primitives/[0]/attributes/NORMAL", [](Document & doc) { Dangle(doc, "NORMAL", AT::Vec4, 4); } },
	{ "TANGENT is not VEC4", "meshes/[0]/primitives/[0]/attributes/TANGENT", [](Document & doc) { Dangle(doc, "TANGENT", AT::Vec3, 4); } },
	{ "TEXCOORD is not VEC2", "meshes/[0]/primitives/[0]/attributes/TEXCOORD_0", [](Document & doc) { Dangle(doc, "TEXCOORD_0", AT::Vec3, 4); } },
	{ "COLOR is neither VEC3 nor VEC4", "meshes/[0]/primitives/[0]/attributes/COLOR_0", [](Document & doc) { Dangle(doc, "COLOR_0", AT::Vec2, 4); } },
	{ "JOINTS is not VEC4", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc) { doc.accessors[kJoints].type = AT::Vec2; } },
	{ "JOINTS is signed", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc) { doc.accessors[kJoints].componentType = CT::Byte; } },
	{ "JOINTS is FLOAT", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc) { Prim(doc).attributes["JOINTS_0"] = kWeights; } },
	{ "WEIGHTS is not VEC4", "meshes/[0]/primitives/[0]/attributes/WEIGHTS_0", [](Document & doc) { Dangle(doc, "WEIGHTS_0", AT::Vec3, 4); } },
	{ "morph TANGENT is not VEC3", "meshes/[0]/primitives/[0]/targets/[0]/TANGENT", [](Document & doc) { Prim(doc).targets[0]["TANGENT"] = kTangent; } },

	// 7: content
	{ "index past the vertices", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { Write<uint16_t>(doc, kIndices, 5, 4); }, true },
	{ "index with no vertices", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { Prim(doc).attributes.clear(); Prim(doc).targets[0].clear(); }, true },
	{ "joint past the skin", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc) { Write<uint8_t>(doc, kJoints, 15, 2); }, true },
	{ "joint past the smaller of two skins", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc)
	{
		doc.skins.emplace_back().joints = { 2 };
		doc.nodes[2].mesh = 0;
		doc.nodes[2].skin = 1;
	}, true },
	{ "sparse index past the accessor", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 1, 4); }, true },
	{ "sparse indices out of order", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 0, 3); WriteSparseIndex(doc, 1, 1); }, true },
	{ "sparse index twice", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 0, 3); }, true },
	{ "substituted index past the vertices", "meshes/[0]/primitives/[0]/indices", [](Document & doc)
	{
		Accessor & accessor = doc.accessors[kIndices];
		MakeSparse(doc, accessor, { 0 });
		auto const& view = doc.bufferViews[accessor.sparse.values.bufferView];
		std::memset(doc.buffers[0].data.data() + view.byteOffset, 4, 1);
	}, true },
	{ "index past the vertices under a substitute", "meshes/[0]/primitives/[0]/indices", [](Document & doc)
	{
		MakeSparse(doc, doc.accessors[kIndices], { 0 });
		Write<uint16_t>(doc, kIndices, 0, 4);
	}, true },
};

TEST(GltfValidate, EveryBreakIsRefusedWhereItIs)
{
	for (break_row const& row : kBreaks)
	{
		SCOPED_TRACE(row.name);
		Document doc = Good();
		row.apply(doc);
		load_record record;
		EXPECT_FALSE(Passes(doc, record));
		EXPECT_TRUE(Reports(record, row.path)) << FormatLoadRecord(record);
		// Skipped bytes lift the rules about bytes and no other.
		EXPECT_EQ(Passes(doc, record, fx::gltf::buffer_bytes::Skipped), row.needsBytes) << FormatLoadRecord(record);
	}
}

// The restart value names no vertex, whatever the vertex count.
template <typename T>
void ExpectRestartRefused(CT component, uint32_t vertices)
{
	for (T const index : { T(T(-1) - 1), T(-1) })
	{
		Document doc;
		doc.buffers.emplace_back();
		fx::gltf::Primitive primitive;
		primitive.attributes["_CUSTOM"] = 0;
		primitive.indices = 1;
		Accessor custom;
		custom.componentType = CT::UnsignedByte;
		custom.type = AT::Scalar;
		custom.count = vertices;
		doc.accessors.push_back(std::move(custom));
		Add(doc, component, AT::Scalar, std::vector<T>{ 0, index, 0 });
		doc.meshes.emplace_back().primitives.push_back(std::move(primitive));
		load_record record;
		EXPECT_EQ(Passes(doc, record), index != T(-1)) << FormatLoadRecord(record);
		EXPECT_EQ(Reports(record, "meshes/[0]/primitives/[0]/indices"), index == T(-1));
	}
}

TEST(GltfValidate, RestartValueIsNoIndex)
{
	ExpectRestartRefused<uint8_t>(CT::UnsignedByte, 300);
	ExpectRestartRefused<uint16_t>(CT::UnsignedShort, 70000);
	ExpectRestartRefused<uint32_t>(CT::UnsignedInt, UINT32_MAX);
}

// What looks like a break and is none.
TEST(GltfValidate, AllowedShapes)
{
	struct { char const* name; void (*apply)(Document &); } const rows[] = {
		{ "sparse count 0 names no views", [](Document & doc) { auto & s = doc.accessors[kPosition].sparse; s.indices.bufferView = s.values.bufferView = 99; } },
		{ "accessor without a view", [](Document & doc) { doc.accessors[kNormal].bufferView = -1; } },
		{ "interleaved view", [](Document & doc) { ViewOf(doc, kNormal).byteStride = 12; } },
		{ "last element ends with the view, short of a stride", [](Document & doc)
		{
			doc.bufferViews[size_t(doc.accessors[kNormal].bufferView)].byteLength = 3 * 16 + 12;
			doc.bufferViews[size_t(doc.accessors[kNormal].bufferView)].byteStride = 16;
			doc.bufferViews[size_t(doc.accessors[kNormal].bufferView)].byteOffset = 0;
		} },
		{ "index view stride is the element", [](Document & doc) { ViewOf(doc, kIndices).byteStride = 2; } },
		{ "channel without a node", [](Document & doc) { doc.animations[0].channels[1].target.node = -1; } },
		{ "cubic output", [](Document & doc)
		{
			doc.animations[0].samplers[0].interpolation = fx::gltf::Animation::Sampler::Type::CubicSpline;
			doc.animations[0].samplers[0].output = int32_t(Add(doc, CT::Float, AT::Vec3, std::vector<float>(18)));
		} },
		{ "buffer nothing filled and nothing reads", [](Document & doc) { doc.buffers.emplace_back().byteLength = 64; } },
		{ "joints past a skin no node pairs with the mesh", [](Document & doc) { doc.skins.emplace_back().joints = { 2 }; } },
		{ "joints of a mesh no node skins", [](Document & doc) { doc.nodes[0].skin = -1; Write<uint8_t>(doc, kJoints, 0, 200); } },
		{ "unindexed primitive", [](Document & doc) { Prim(doc).indices = -1; } },
		{ "empty mesh, scene and animation", [](Document & doc) { doc.meshes.emplace_back(); doc.scenes.emplace_back(); doc.animations.emplace_back(); } },
		{ "buffer longer than its length", [](Document & doc) { doc.buffers[0].data.resize(doc.buffers[0].data.size() + 3); } },
		{ "primitive mode nothing draws", [](Document & doc) { Prim(doc).mode = fx::gltf::Primitive::Mode(200); } },
	};
	for (auto const& row : rows)
	{
		SCOPED_TRACE(row.name);
		Document doc = Good();
		row.apply(doc);
		load_record record;
		EXPECT_TRUE(Passes(doc, record)) << FormatLoadRecord(record);
	}
}

TEST(GltfValidate, DeepNodeChain)
{
	constexpr int32_t kDepth = 100'000;
	Document doc;
	doc.nodes.resize(kDepth);
	for (int32_t i = 1; i < kDepth; ++i)
	{
		doc.nodes[size_t(i) - 1].children = { i };
	}
	load_record record;
	EXPECT_TRUE(Passes(doc, record)) << FormatLoadRecord(record);

	doc.nodes[kDepth - 1].children = { 0 };
	EXPECT_FALSE(Passes(doc, record));
	EXPECT_EQ(record.validation.size(), 1u);
	EXPECT_TRUE(Reports(record, "nodes/[0]")) << FormatLoadRecord(record);
}

TEST(GltfValidate, ListsSoManyAndCountsTheRest)
{
	Document doc;
	doc.textures.resize(fx::gltf::kMaxValidationEntries + 7);
	for (auto & texture : doc.textures)
	{
		texture.source = 3;
	}
	load_record record;
	EXPECT_FALSE(Passes(doc, record));
	ASSERT_EQ(record.validation.size(), fx::gltf::kMaxValidationEntries + 1);
	EXPECT_EQ(record.validation.back().text, "7 more problems are not listed");
	EXPECT_TRUE(record.validation.back().path.empty());

	doc.textures.resize(fx::gltf::kMaxValidationEntries);
	EXPECT_FALSE(Passes(doc, record));
	EXPECT_EQ(record.validation.size(), fx::gltf::kMaxValidationEntries);
}

// --- what Unpack decodes ----------------------------------------------------------------------

struct extension_row
{
	char const* path;
	bool optional;
	char const* json; // of the scope's `extensions`, the index its one %d
	fx::gltf::raw_extras & (*scope)(Document &);
	int32_t size;
	bool inExtras{false};
};

fx::gltf::raw_extras & MaterialScope(Document & doc) { return doc.materials[0].extensionsAndExtras; }
fx::gltf::raw_extras & TextureScope(Document & doc) { return doc.textures[0].extensionsAndExtras; }
fx::gltf::raw_extras & MeshScope(Document & doc) { return doc.meshes[0].extensionsAndExtras; }
fx::gltf::raw_extras & PrimitiveScope(Document & doc) { return doc.meshes[0].primitives[1].extensionsAndExtras; }
fx::gltf::raw_extras & NodeScope(Document & doc) { return doc.nodes[1].extensionsAndExtras; }
fx::gltf::raw_extras & SceneScope(Document & doc) { return doc.scenes[0].extensionsAndExtras; }
fx::gltf::raw_extras & AnimationScope(Document & doc) { return doc.animations[0].extensionsAndExtras; }

// Good() has one texture, image, material, mesh, skin of two joints, and three nodes. The document's
// own extensions, unless a row replaces them, name two variants and one light of either kind.
#define TEXTURE_ROW(extension, key) \
	{ "materials/[0]/extensions/" extension "/" key "/index", true, "{\"" extension "\":{\"" key "\":{\"index\":%d}}}", MaterialScope, 1 }

extension_row const kExtensionRows[] = {
	TEXTURE_ROW("KHR_materials_pbrSpecularGlossiness", "diffuseTexture"),
	TEXTURE_ROW("KHR_materials_pbrSpecularGlossiness", "specularGlossinessTexture"),
	TEXTURE_ROW("KHR_materials_clearcoat", "clearcoatTexture"),
	TEXTURE_ROW("KHR_materials_clearcoat", "clearcoatRoughnessTexture"),
	TEXTURE_ROW("KHR_materials_clearcoat", "clearcoatNormalTexture"),
	TEXTURE_ROW("KHR_materials_sheen", "sheenColorTexture"),
	TEXTURE_ROW("KHR_materials_sheen", "sheenRoughnessTexture"),
	TEXTURE_ROW("KHR_materials_specular", "specularTexture"),
	TEXTURE_ROW("KHR_materials_specular", "specularColorTexture"),
	TEXTURE_ROW("KHR_materials_anisotropy", "anisotropyTexture"),
	TEXTURE_ROW("KHR_materials_iridescence", "iridescenceTexture"),
	TEXTURE_ROW("KHR_materials_iridescence", "iridescenceThicknessTexture"),
	TEXTURE_ROW("KHR_materials_transmission", "transmissionTexture"),
	TEXTURE_ROW("KHR_materials_volume", "thicknessTexture"),
	TEXTURE_ROW("KHR_materials_diffuse_transmission", "diffuseTransmissionTexture"),
	TEXTURE_ROW("KHR_materials_diffuse_transmission", "diffuseTransmissionColorTexture"),
	{ "materials/[0]/extensions/KRE_materials_lobes/sheen/colorTexture/index", true,
		R"({"KRE_materials_lobes":{"sheen":{"colorTexture":{"index":%d}}}})", MaterialScope, 1 },
	{ "materials/[0]/extensions/KRE_materials_lobes/sheen/roughnessTexture/index", true,
		R"({"KRE_materials_lobes":{"sheen":{"roughnessTexture":{"index":%d}}}})", MaterialScope, 1 },
	{ "textures/[0]/extensions/KRE_texture_dds/source", true, R"({"KRE_texture_dds":{"source":%d}})", TextureScope, 1 },
	{ "textures/[0]/extensions/KRE_texture_dds/source", true, R"({"MSFT_texture_dds":{"source":%d}})", TextureScope, 1 },
	{ "meshes/[0]/extensions/MSFT_lod/ids/[1]", false, R"({"MSFT_lod":{"ids":[0,%d]}})", MeshScope, 1 },
	{ "meshes/[0]/extras/Lifaundi_JointsUsed/[0]/skin", true, R"({"Lifaundi_JointsUsed":[{"skin":%d,"joints":[0]}]})", MeshScope, 1, true },
	{ "meshes/[0]/extras/Lifaundi_JointsUsed/[0]/joints/[1]", false, R"({"Lifaundi_JointsUsed":[{"skin":0,"joints":[0,%d]}]})", MeshScope, 2, true },
	{ "meshes/[0]/primitives/[1]/extensions/KHR_materials_variants/mappings/[0]/material", true,
		R"({"KHR_materials_variants":{"mappings":[{"material":%d,"variants":[0]}]}})", PrimitiveScope, 1 },
	{ "meshes/[0]/primitives/[1]/extensions/KHR_materials_variants/mappings/[0]/variants/[1]", false,
		R"({"KHR_materials_variants":{"mappings":[{"material":0,"variants":[0,%d]}]}})", PrimitiveScope, 2 },
	{ "nodes/[1]/extensions/KHR_lights_punctual/light", true, R"({"KHR_lights_punctual":{"light":%d}})", NodeScope, 1 },
	{ "nodes/[1]/extensions/MSFT_lod/ids/[0]", false, R"({"MSFT_lod":{"ids":[%d]}})", NodeScope, 3 },
	{ "nodes/[1]/extensions/EXT_mesh_gpu_instancing/attributes/SCALE", false, R"({"EXT_mesh_gpu_instancing":{"attributes":{"SCALE":%d}}})", NodeScope, 14 },
	{ "scenes/[0]/extensions/EXT_lights_image_based/light", true, R"({"EXT_lights_image_based":{"light":%d}})", SceneScope, 1 },
	{ "animations/[0]/extensions/KRE_root_motion/residual/input", true, R"({"KRE_root_motion":{"residual":{"input":%d}}})", AnimationScope, 14 },
	{ "animations/[0]/extensions/KRE_root_motion/residual/output", true, R"({"KRE_root_motion":{"residual":{"output":%d}}})", AnimationScope, 14 },
	{ "animations/[0]/extensions/KRE_root_motion/residual/target_node", true, R"({"KRE_root_motion":{"residual":{"target_node":%d}}})", AnimationScope, 3 },
	{ "animations/[0]/extensions/KRE_root_motion/attach_node", true, R"({"KRE_root_motion":{"attach_node":%d}})", AnimationScope, 3 },
};
#undef TEXTURE_ROW

TEST(GltfValidate, EveryIndexUnpackDecodesIsInRangeOrItsSentinel)
{
	for (extension_row const& row : kExtensionRows)
	{
		SCOPED_TRACE(row.json);
		for (int32_t const value : { row.size - 1, -1, row.size, -2, INT32_MAX, INT32_MIN })
		{
			Document doc = Good();
			doc.extensionsAndExtras.extensions = SchemaRaw::Raw("%s",
				R"({"KHR_lights_punctual":{"lights":[{"type":"point"}]},"KHR_materials_variants":{"variants":[{"name":"a"},{"name":"b"}]},)"
				R"("EXT_lights_image_based":{"lights":[{"specularImages":[]}]}})");
			std::string text(row.json);
			text.replace(text.find("%d"), 2, std::to_string(value));
			auto & scope = row.scope(doc);
			(row.inExtras ? scope.extras : scope.extensions) = SchemaRaw::Raw("%s", text.c_str());

			load_record record;
			fx::ExtensionsAndExtras ee;
			bool const good = value == row.size - 1 || (value == -1 && row.optional);
			EXPECT_EQ(ee.Unpack(doc, record), good) << value << "\n" << FormatLoadRecord(record);
			EXPECT_EQ(Reports(record, row.path), !good) << value << "\n" << FormatLoadRecord(record);
		}
	}
}

TEST(GltfValidate, UnpackRefusesAnUnknownRequiredExtension)
{
	Document doc = Good();
	doc.extensionsRequired = { "KHR_texture_transform", "EXT_nobody_knows" };
	load_record record;
	fx::ExtensionsAndExtras ee;
	EXPECT_FALSE(ee.Unpack(doc, record));
	EXPECT_EQ(record.validation.size(), 1u);
	EXPECT_TRUE(Reports(record, "extensionsRequired/[1]")) << FormatLoadRecord(record);
}

}

namespace
{

// A triangle of three points and three 16-bit indices. Its 42 bytes are tri.bin's, or a GLB's BIN chunk.
std::string TriangleText(std::string const& buffer)
{
	return R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":42)" + buffer + R"(}],
		"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":6}],
		"accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[0,0,0]},
			{"bufferView":1,"componentType":5123,"count":3,"type":"SCALAR"}],
		"meshes":[{"primitives":[{"attributes":{"POSITION":0},"indices":1}]}]})";
}

constexpr char kExternal[] = R"(,"uri":"tri.bin")";

std::string TriangleBytes(char last)
{
	std::string bytes(42, '\0');
	bytes[38] = 1;
	bytes[40] = last;
	return bytes;
}

std::string Chunk(uint32_t type, std::string bytes)
{
	bytes.resize((bytes.size() + 3) & ~size_t(3), ' ');
	uint32_t const header[] = { uint32_t(bytes.size()), type };
	return std::string(reinterpret_cast<char const*>(header), sizeof(header)) + bytes;
}

std::string Glb(std::string const& chunks)
{
	uint32_t const header[] = { fx::gltf::detail::GLBHeaderMagic, 2, uint32_t(12 + chunks.size()) };
	return std::string(reinterpret_cast<char const*>(header), sizeof(header)) + chunks;
}

// Every loader, through a real directory: what a file beside the document holds is part of the rules.
class GltfLoad : public ::testing::Test
{
protected:
	std::filesystem::path dir;
	load_record record;

	void SetUp() override
	{
		auto const* info = ::testing::UnitTest::GetInstance()->current_test_info();
		dir = std::filesystem::temp_directory_path() / ("gltf_load_" + std::string(info->name()) + "_" + std::to_string(getpid()));
		std::filesystem::create_directories(dir);
	}

	void TearDown() override
	{
		std::error_code ec;
		std::filesystem::remove_all(dir, ec);
	}

	std::string Write(char const* name, std::string const& bytes)
	{
		auto const path = (dir / name).string();
		std::ofstream(path, std::ios::binary) << bytes;
		return path;
	}

	std::string WriteTriangle(std::string const& bytes)
	{
		Write("tri.bin", bytes);
		return Write("tri.gltf", TriangleText(kExternal));
	}
};

}

TEST_F(GltfLoad, EveryLoaderReturnsASafeDocumentOrNone)
{
	using fx::gltf::Load;
	using fx::gltf::LoadFromBinary;
	using fx::gltf::LoadFromText;
	namespace detail = fx::gltf::detail;
	for (char const last : { '\2', '\3' })
	{
		auto const text = WriteTriangle(TriangleBytes(last));
		auto const packed = Glb(Chunk(detail::GLBChunkJSON, TriangleText("")) + Chunk(detail::GLBChunkBIN, TriangleBytes(last)));
		auto const glb = Write("tri.glb", packed);
		// A .glb whose buffer is beside it, not in it.
		auto const beside = Write("beside.glb", Glb(Chunk(detail::GLBChunkJSON, TriangleText(kExternal))));
		std::function<std::optional<Document>(load_record &)> const loaders[] = {
			[&](load_record & r) { return Load(text, r); },
			[&](load_record & r) { return Load(glb, r); },
			[&](load_record & r) { return Load(beside, r); },
			[&](load_record & r) { return LoadFromText(text, r); },
			[&](load_record & r) { std::istringstream in(TriangleText(kExternal)); return LoadFromText(in, dir.string(), r); },
			[&](load_record & r) { return LoadFromBinary(glb, r); },
			[&](load_record & r) { return LoadFromBinary(beside, r); },
			[&](load_record & r) { std::istringstream in(packed); return LoadFromBinary(in, dir.string(), r); },
			[&](load_record & r)
			{
				auto const bytes = std::as_bytes(std::span(packed));
				return LoadFromBinary(std::vector<std::byte>(bytes.begin(), bytes.end()), glb, r);
			},
		};
		for (size_t i = 0; i < std::size(loaders); ++i)
		{
			load_record loaded;
			auto const doc = loaders[i](loaded);
			EXPECT_EQ(doc.has_value(), last == 2) << "loader " << i << " " << FormatLoadRecord(loaded);
			EXPECT_EQ(Reports(loaded, "meshes/[0]/primitives/[0]/indices"), last != 2) << "loader " << i << " " << FormatLoadRecord(loaded);
			EXPECT_TRUE(loaded.reading.empty()) << "loader " << i;
			if (doc)
			{
				EXPECT_EQ(doc->buffers[0].data.size(), 42u);
			}
		}
	}
}

TEST_F(GltfLoad, SkippedBuffersHoldEveryRuleButTheContentOnes)
{
	auto const path = WriteTriangle(TriangleBytes(3));
	auto doc = fx::gltf::LoadFromText(path, record, true);
	ASSERT_TRUE(doc) << FormatLoadRecord(record);
	EXPECT_TRUE(record.validation.empty());

	// The bytes and the rules about them arrive together.
	EXPECT_FALSE(fx::gltf::LoadExternalBuffers(*doc, path, record));
	EXPECT_TRUE(Reports(record, "meshes/[0]/primitives/[0]/indices")) << FormatLoadRecord(record);

	WriteTriangle(TriangleBytes(2));
	record = {};
	doc = fx::gltf::LoadFromText(path, record, true);
	ASSERT_TRUE(doc);
	EXPECT_TRUE(fx::gltf::LoadExternalBuffers(*doc, path, record)) << FormatLoadRecord(record);

	std::string text = TriangleText(kExternal);
	text.replace(text.find(R"("indices":1)"), 11, R"("indices":7)");
	record = {};
	EXPECT_FALSE(fx::gltf::LoadFromText(Write("bad.gltf", text), record, true));
	EXPECT_TRUE(Reports(record, "meshes/[0]/primitives/[0]/indices")) << FormatLoadRecord(record);
}

TEST_F(GltfLoad, AnExternalFileShorterThanItsBufferIsRefused)
{
	auto const path = WriteTriangle(TriangleBytes(2).substr(0, 41));
	EXPECT_FALSE(fx::gltf::LoadFromText(path, record));
	ASSERT_EQ(record.reading.size(), 1u) << FormatLoadRecord(record);
	EXPECT_EQ(Join(record.reading[0].path), "buffers/[0]");

	record = {};
	auto doc = fx::gltf::LoadFromText(path, record, true);
	ASSERT_TRUE(doc);
	EXPECT_FALSE(fx::gltf::LoadExternalBuffers(*doc, path, record));

	record = {};
	EXPECT_TRUE(fx::gltf::LoadFromText(WriteTriangle(TriangleBytes(2) + "more"), record)) << FormatLoadRecord(record);
}

TEST_F(GltfLoad, ABufferWithNeitherUriNorChunkIsRefusedWhereItIsUsed)
{
	EXPECT_FALSE(fx::gltf::LoadFromText(Write("used.gltf", TriangleText("")), record));
	EXPECT_FALSE(record.validation.empty());
	record = {};
	EXPECT_TRUE(fx::gltf::LoadFromText(Write("unused.gltf",
		R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4}],"bufferViews":[{"buffer":0,"byteLength":4}]})"), record)) << FormatLoadRecord(record);
}

TEST_F(GltfLoad, AFileThatIsNoDocumentIsRefused)
{
	for (std::string const& bytes : { std::string(), std::string("{}"), std::string("glT"), std::string("glTF"), std::string("not json") })
	{
		record = {};
		EXPECT_FALSE(fx::gltf::Load(Write("no.gltf", bytes), record)) << bytes;
		EXPECT_FALSE(record.reading.empty()) << bytes;
		record = {};
		EXPECT_FALSE(fx::gltf::LoadFromBinary(Write("no.glb", bytes), record)) << bytes;
		EXPECT_FALSE(record.reading.empty()) << bytes;
	}
	record = {};
	EXPECT_FALSE(fx::gltf::Load(dir / "absent.gltf", record));
	EXPECT_FALSE(record.reading.empty());
}
