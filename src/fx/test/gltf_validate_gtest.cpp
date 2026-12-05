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
constexpr auto Cubic = fx::gltf::Animation::Sampler::Type::CubicSpline;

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
	auto & buffer = doc.buffers[0];
	while (buffer.data.size() % 4)
	{
		buffer.data.push_back({});
	}
	fx::gltf::BufferView view;
	view.buffer = 0;
	view.byteOffset = uint32_t(buffer.data.size());
	view.byteLength = uint32_t(values.size() * sizeof(T));
	buffer.data.resize(view.byteOffset + view.byteLength);
	std::memcpy(buffer.data.data() + view.byteOffset, values.data(), view.byteLength);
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

// Where Good() keeps what the rows below break. It has two of everything, and the rows break the second, or the first by name.
enum : uint32_t
{
	kPosition, kJoints, kWeights, kIndices, kMatrices, kTimes, kMoves, kMorphs, kMorph, kNormal, kTangent, kTexCoord, kColor, kTurns, kJoints1, kWeights1,
	kRotations, kShorts, kWhole // one row's own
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
	Add(doc, CT::UnsignedShort, AT::Scalar, std::vector<uint16_t>{ 0, 0, 0, 1, 2, 1, 2, 3 });
	doc.accessors[kIndices].byteOffset = 4;
	doc.accessors[kIndices].count = 6;
	Add(doc, CT::Float, AT::Mat4, floats(32));
	Add(doc, CT::Float, AT::Scalar, std::vector<float>{ 0, 1 });
	Add(doc, CT::Float, AT::Vec3, floats(6));
	Add(doc, CT::Float, AT::Scalar, floats(4));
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
	Add(doc, CT::Float, AT::Vec4, floats(24));
	// Four vertices of a FLOAT VEC4 and, after it, an unsigned short VEC4.
	Add(doc, CT::UnsignedShort, AT::Vec4, std::vector<uint16_t>(4 * 12));
	doc.bufferViews.back().byteStride = 24;
	doc.accessors[kJoints1].byteOffset = 16;
	doc.accessors[kJoints1].count = 4;
	doc.accessors.push_back(doc.accessors[kJoints1]);
	doc.accessors[kWeights1].byteOffset = 0;
	doc.accessors[kWeights1].componentType = CT::Float;

	for (int32_t i = 0; i < 2; ++i)
	{
		fx::gltf::Image image;
		image.bufferView = AddView(doc, std::vector<uint8_t>(4));
		doc.images.push_back(std::move(image));
		doc.samplers.emplace_back();
		fx::gltf::Texture texture;
		texture.sampler = texture.source = i;
		doc.textures.push_back(std::move(texture));
		fx::gltf::Material material;
		material.normalTexture.index = material.occlusionTexture.index = material.emissiveTexture.index = i;
		material.pbrMetallicRoughness.baseColorTexture.index = material.pbrMetallicRoughness.metallicRoughnessTexture.index = i;
		doc.materials.push_back(std::move(material));
		doc.cameras.emplace_back();

		fx::gltf::Primitive primitive;
		primitive.attributes = { { "POSITION", kPosition }, { "NORMAL", kNormal }, { "TANGENT", kTangent }, { "TEXCOORD_0", kTexCoord },
			{ "COLOR_0", kColor }, { "JOINTS_0", kJoints }, { "WEIGHTS_0", kWeights }, { "JOINTS_1", kJoints1 }, { "WEIGHTS_1", kWeights1 },
			{ "_CUSTOM", kWeights } };
		primitive.targets = { { { "POSITION", kMorph } }, { { "POSITION", kMorph } } };
		primitive.indices = kIndices;
		primitive.material = i;
		fx::gltf::Mesh mesh;
		mesh.weights = { 0, 0 };
		mesh.primitives = { primitive, primitive };
		doc.meshes.push_back(std::move(mesh));

		fx::gltf::Node node;
		node.camera = node.mesh = node.skin = i;
		node.weights = { 0, 0 };
		doc.nodes.push_back(std::move(node));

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
		for (int32_t k = 0; k < 3; ++k)
		{
			animation.samplers[size_t(k)].input = kTimes;
			animation.samplers[size_t(k)].output = int32_t(outputs[k]);
			animation.channels[size_t(k)].sampler = k;
			animation.channels[size_t(k)].target.node = i;
			animation.channels[size_t(k)].target.path = paths[k];
		}
		animation.samplers[2].interpolation = Cubic;
		doc.animations.push_back(std::move(animation));
	}

	doc.nodes.resize(5);
	doc.nodes[0].children = { 1, 3 };
	doc.nodes[1].children = { 2 };
	doc.scenes.resize(2);
	doc.scenes[0].nodes = { 0 };
	doc.scenes[1].nodes = { 0, 4 };
	doc.scene = 1;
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
void Write(Document & doc, uint32_t accessor, size_t element, size_t lane, T value)
{
	Accessor const& it = doc.accessors[accessor];
	auto const& view = doc.bufferViews[size_t(it.bufferView)];
	size_t const stride = view.byteStride ? view.byteStride : size_t(it.GetTypeSizeInBytes());
	std::memcpy(doc.buffers[0].data.data() + view.byteOffset + it.byteOffset + element * stride + lane * sizeof(T), &value, sizeof(T));
}

// Puts `value` in place of one lane of element 0 of an accessor of unsigned shorts.
void Substitute(Document & doc, uint32_t accessor, size_t lane, uint16_t value)
{
	MakeSparse(doc, doc.accessors[accessor], { 0 });
	auto const& view = doc.bufferViews[doc.accessors[accessor].sparse.values.bufferView];
	std::memcpy(doc.buffers[0].data.data() + view.byteOffset + lane * sizeof(value), &value, sizeof(value));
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
	INDEX_ROW("accessors/[15]/bufferView", Optional, accessors[kWeights1].bufferView, bufferViews),
	INDEX_ROW("accessors/[8]/sparse/indices/bufferView", Unsigned, accessors[kMorph].sparse.indices.bufferView, bufferViews),
	INDEX_ROW("accessors/[8]/sparse/values/bufferView", Unsigned, accessors[kMorph].sparse.values.bufferView, bufferViews),
	INDEX_ROW("bufferViews/[17]/buffer", Required, bufferViews[17].buffer, buffers),
	INDEX_ROW("images/[1]/bufferView", Optional, images[1].bufferView, bufferViews),
	INDEX_ROW("textures/[1]/sampler", Optional, textures[1].sampler, samplers),
	INDEX_ROW("textures/[1]/source", Optional, textures[1].source, images),
	INDEX_ROW("materials/[1]/normalTexture/index", Optional, materials[1].normalTexture.index, textures),
	INDEX_ROW("materials/[1]/occlusionTexture/index", Optional, materials[1].occlusionTexture.index, textures),
	INDEX_ROW("materials/[1]/emissiveTexture/index", Optional, materials[1].emissiveTexture.index, textures),
	INDEX_ROW("materials/[1]/pbrMetallicRoughness/baseColorTexture/index", Optional, materials[1].pbrMetallicRoughness.baseColorTexture.index, textures),
	INDEX_ROW("materials/[1]/pbrMetallicRoughness/metallicRoughnessTexture/index", Optional, materials[1].pbrMetallicRoughness.metallicRoughnessTexture.index, textures),
	INDEX_ROW("meshes/[1]/primitives/[1]/material", Optional, meshes[1].primitives[1].material, materials),
	INDEX_ROW("meshes/[1]/primitives/[1]/indices", Optional, meshes[1].primitives[1].indices, accessors),
	INDEX_ROW("meshes/[1]/primitives/[1]/attributes/POSITION", Unsigned, meshes[1].primitives[1].attributes["POSITION"], accessors),
	INDEX_ROW("meshes/[1]/primitives/[1]/attributes/_CUSTOM", Unsigned, meshes[1].primitives[1].attributes["_CUSTOM"], accessors),
	INDEX_ROW("meshes/[1]/primitives/[1]/targets/[1]/POSITION", Unsigned, meshes[1].primitives[1].targets[1]["POSITION"], accessors),
	INDEX_ROW("nodes/[1]/camera", Optional, nodes[1].camera, cameras),
	INDEX_ROW("nodes/[1]/mesh", Optional, nodes[1].mesh, meshes),
	INDEX_ROW("nodes/[1]/skin", Optional, nodes[1].skin, skins),
	INDEX_ROW("nodes/[0]/children/[1]", Required, nodes[0].children[1], nodes),
	INDEX_ROW("scene", Optional, scene, scenes),
	INDEX_ROW("scenes/[1]/nodes/[1]", Unsigned, scenes[1].nodes[1], nodes),
	INDEX_ROW("skins/[1]/inverseBindMatrices", Optional, skins[1].inverseBindMatrices, accessors),
	INDEX_ROW("skins/[1]/skeleton", Optional, skins[1].skeleton, nodes),
	INDEX_ROW("skins/[1]/joints/[1]", Unsigned, skins[1].joints[1], nodes),
	INDEX_ROW("animations/[1]/samplers/[2]/input", Required, animations[1].samplers[2].input, accessors),
	INDEX_ROW("animations/[1]/samplers/[2]/output", Required, animations[1].samplers[2].output, accessors),
	INDEX_ROW("animations/[1]/channels/[2]/sampler", Required, animations[1].channels[2].sampler, animations[1].samplers),
	INDEX_ROW("animations/[1]/channels/[2]/target/node", Optional, animations[1].channels[2].target.node, nodes),
	// the first of each
	INDEX_ROW("accessors/[0]/bufferView", Optional, accessors[kPosition].bufferView, bufferViews),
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
	INDEX_ROW("meshes/[0]/primitives/[0]/targets/[0]/POSITION", Unsigned, meshes[0].primitives[0].targets[0]["POSITION"], accessors),
	INDEX_ROW("nodes/[0]/camera", Optional, nodes[0].camera, cameras),
	INDEX_ROW("nodes/[0]/mesh", Optional, nodes[0].mesh, meshes),
	INDEX_ROW("nodes/[0]/skin", Optional, nodes[0].skin, skins),
	INDEX_ROW("nodes/[0]/children/[0]", Required, nodes[0].children[0], nodes),
	INDEX_ROW("scenes/[0]/nodes/[0]", Unsigned, scenes[0].nodes[0], nodes),
	INDEX_ROW("skins/[0]/inverseBindMatrices", Optional, skins[0].inverseBindMatrices, accessors),
	INDEX_ROW("skins/[0]/skeleton", Optional, skins[0].skeleton, nodes),
	INDEX_ROW("skins/[0]/joints/[0]", Unsigned, skins[0].joints[0], nodes),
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
	return doc.meshes[1].primitives[1];
}

fx::gltf::BufferView & ViewOf(Document & doc, uint32_t accessor)
{
	return doc.bufferViews[size_t(doc.accessors[accessor].bufferView)];
}

uint32_t Zeros(Document & doc, AT type, uint32_t count)
{
	Accessor accessor;
	accessor.componentType = CT::Float;
	accessor.type = type;
	accessor.count = count;
	doc.accessors.push_back(std::move(accessor));
	return uint32_t(doc.accessors.size()) - 1;
}

void Dangle(Document & doc, char const* name, AT type, uint32_t count)
{
	Prim(doc).attributes[name] = Zeros(doc, type, count);
}

// Gives a sampler an output of as many elements as it had.
void Retype(Document & doc, size_t sampler, AT type)
{
	int32_t & output = doc.animations[1].samplers[sampler].output;
	output = int32_t(Zeros(doc, type, doc.accessors[size_t(output)].count));
}

break_row const kBreaks[] = {
	// 2: extents
	{ "view past its buffer", "bufferViews/[17]", [](Document & doc) { doc.bufferViews[17].byteLength = doc.buffers[0].byteLength + 1; } },
	{ "view offset past its buffer", "bufferViews/[17]", [](Document & doc) { doc.bufferViews[17].byteOffset = doc.buffers[0].byteLength; } },
	{ "view extent wraps 32 bits", "bufferViews/[17]", [](Document & doc) { doc.bufferViews[17].byteOffset = UINT32_MAX - 3; doc.bufferViews[17].byteLength = 48; } },
	{ "first view past its buffer", "bufferViews/[0]", [](Document & doc) { doc.bufferViews[0].byteLength = doc.buffers[0].byteLength + 1; } },
	{ "first accessor one past its view", "accessors/[0]", [](Document & doc) { doc.accessors[kPosition].byteOffset = 1; } },
	{ "accessor one past its view", "accessors/[13]", [](Document & doc) { doc.accessors[kTurns].byteOffset = 1; } },
	{ "accessor count past its view", "accessors/[5]", [](Document & doc) { doc.accessors[kTimes].count = 3; } },
	{ "accessor offset wraps 32 bits", "accessors/[13]", [](Document & doc) { doc.accessors[kTurns].byteOffset = UINT32_MAX - 15; } },
	{ "accessor count times stride wraps 64 bits' low half", "accessors/[13]", [](Document & doc) { doc.accessors[kTurns].count = 0x10000001u; ViewOf(doc, kTurns).byteStride = 16; } },
	{ "empty accessor past its view", "accessors/[13]", [](Document & doc) { doc.accessors[kTurns].count = 0; doc.accessors[kTurns].byteOffset = 97; } },
	{ "stride puts the last element past the view", "accessors/[13]", [](Document & doc) { ViewOf(doc, kTurns).byteStride = 20; } },
	{ "stride smaller than the element", "accessors/[13]", [](Document & doc) { ViewOf(doc, kTurns).byteStride = 8; } },
	// RED IF TextureReference stops refusing a negative texCoord: the decode and the cook both read
	// it as a UV set index, and the decode's AssignUvSlots would leave a textured role unplaced.
	{ "negative texCoord", "materials/[0]/pbrMetallicRoughness/baseColorTexture/texCoord",
		[](Document & doc) { doc.materials[0].pbrMetallicRoughness.baseColorTexture.texCoord = -1; } },
	// RED IF Views() stops holding byteStride to 252: GetAttribute's 16-bit stride would then read
	// other elements than the uint32 stride GltfModel binds and Accessors() checked.
	{ "stride past glTF's 252", "bufferViews/[17]/byteStride", [](Document & doc) { doc.bufferViews[17].byteStride = 65548; } },
	// RED IF Names() stops refusing a NUL: the cook's name pool would write a name its own loader refuses.
	{ "node name holds a NUL", "nodes/[1]/name", [](Document & doc) { doc.nodes[1].name = std::string("a\0b", 3); } },
	{ "mesh name holds a NUL", "meshes/[1]/name", [](Document & doc) { doc.meshes[1].name = std::string("a\0b", 3); } },
	{ "skin name holds a NUL", "skins/[1]/name", [](Document & doc) { doc.skins[1].name = std::string("a\0b", 3); } },
	{ "unknown component type", "accessors/[13]/componentType", [](Document & doc) { doc.accessors[kTurns].componentType = CT(5127); } },
	{ "no component type", "accessors/[13]/componentType", [](Document & doc) { doc.accessors[kTurns].componentType = CT::None; } },
	{ "signed int component", "accessors/[13]/componentType", [](Document & doc) { doc.accessors[kTurns].componentType = CT::Int; } },
	{ "no element type", "accessors/[13]/type", [](Document & doc) { doc.accessors[kTurns].type = AT::None; } },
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
	{ "image in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[size_t(doc.images[1].bufferView)].buffer = 1; }, true },
	{ "sparse indices in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[doc.accessors[kMorph].sparse.indices.bufferView].buffer = 1; }, true },
	{ "sparse values in a buffer nothing filled", "buffers/[1]", [](Document & doc) { doc.buffers.emplace_back().byteLength = 1 << 20; doc.bufferViews[doc.accessors[kMorph].sparse.values.bufferView].buffer = 1; }, true },

	// 4: forest
	{ "node is its own child", "nodes/[0]", [](Document & doc) { doc.nodes[0].children = { 0 }; } },
	{ "two parents", "nodes/[1]/children/[0]", [](Document & doc) { doc.nodes[0].children.push_back(2); } },
	{ "one parent names a child twice", "nodes/[0]/children/[2]", [](Document & doc) { doc.nodes[0].children.push_back(3); } },
	{ "cycle", "nodes/[0]", [](Document & doc) { doc.nodes[2].children = { 0 }; } },
	{ "cycle away from the first node", "nodes/[3]", [](Document & doc) { doc.nodes[0].children = { 1 }; doc.nodes[3].children = { 4 }; doc.nodes[4].children = { 3 }; } },

	// 5: counts
	{ "attribute of another count", "meshes/[1]/primitives/[1]/attributes/NORMAL", [](Document & doc) { doc.accessors[kNormal].count = 3; } },
	{ "custom attribute of another count", "meshes/[1]/primitives/[1]/attributes/_CUSTOM", [](Document & doc) { Dangle(doc, "_CUSTOM", AT::Scalar, 5); } },
	{ "morph target of another count", "meshes/[1]/primitives/[1]/targets/[1]/POSITION", [](Document & doc) { doc.accessors[kMorph].count = 5; } },
	{ "first morph target of another count", "meshes/[1]/primitives/[1]/targets/[0]/POSITION", [](Document & doc) { Prim(doc).targets[0]["POSITION"] = Zeros(doc, AT::Vec3, 5); } },
	{ "primitives of a mesh differ in morph targets", "meshes/[1]/primitives/[1]/targets", [](Document & doc) { doc.meshes[1].primitives[1].targets.clear(); } },
	{ "mesh weights without a target each", "meshes/[1]/weights", [](Document & doc) { doc.meshes[1].weights = { 0 }; } },
	{ "node weights without a target each", "nodes/[1]/weights", [](Document & doc) { doc.nodes[1].weights = { 0 }; } },
	{ "fewer inverse bind matrices than joints", "skins/[1]/inverseBindMatrices", [](Document & doc) { doc.accessors[kMatrices].count = 1; } },
	{ "fewer inverse bind matrices than one skin's joints", "skins/[1]/inverseBindMatrices", [](Document & doc) { doc.skins[1].joints = { 1, 2, 3 }; } },
	{ "fewer inverse bind matrices than the first skin's joints", "skins/[0]/inverseBindMatrices", [](Document & doc) { doc.skins[0].joints = { 1, 2, 3 }; } },
	{ "first skin without joints", "skins/[0]/joints", [](Document & doc) { doc.skins[0].joints.clear(); } },
	{ "skin without joints", "skins/[1]/joints", [](Document & doc) { doc.skins[1].joints.clear(); } },
	{ "fewer values than keys", "animations/[1]/channels/[0]", [](Document & doc) { doc.accessors[kMoves].count = 1; } },
	{ "cubic output without tangents", "animations/[1]/channels/[0]", [](Document & doc) { doc.animations[1].samplers[0].interpolation = Cubic; } },
	{ "cubic weights without tangents", "animations/[1]/channels/[1]", [](Document & doc) { doc.animations[1].samplers[1].interpolation = Cubic; } },
	{ "cubic rotations without tangents", "animations/[1]/channels/[2]", [](Document & doc) { doc.accessors[kTurns].count = 2; } },
	{ "cubic scales without tangents", "animations/[1]/channels/[0]", [](Document & doc) { doc.animations[1].channels[0].target.path = Path::Scale; doc.animations[1].samplers[0].interpolation = Cubic; } },
	{ "weights without one per target", "animations/[1]/channels/[1]", [](Document & doc) { for(auto & p : doc.meshes[1].primitives) { p.targets.push_back(p.targets[1]); } doc.meshes[1].weights = doc.nodes[1].weights = { 0, 0, 0 }; } },
	{ "weights of a mesh with no targets", "animations/[1]/channels/[1]", [](Document & doc) { for(auto & p : doc.meshes[1].primitives) { p.targets.clear(); } doc.meshes[1].weights.clear(); doc.nodes[1].weights.clear(); } },
	{ "sampler without keys", "animations/[1]/samplers/[2]/input", [](Document & doc) { doc.accessors[kTimes].count = 0; } },

	// 6: types
	{ "indices are signed", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { doc.accessors[kIndices].componentType = CT::Short; } },
	{ "indices are float", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { Prim(doc).indices = kTimes; } },
	{ "indices are vectors", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { doc.accessors[kIndices].type = AT::Vec2; doc.accessors[kIndices].count = 3; } },
	{ "indices are spaced", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { ViewOf(doc, kIndices).byteStride = 4; doc.accessors[kIndices].count = 3; } },
	{ "inverse bind matrices are not MAT4", "skins/[1]/inverseBindMatrices", [](Document & doc) { doc.skins[1].inverseBindMatrices = kTurns; } },
	{ "inverse bind matrices are not FLOAT", "skins/[1]/inverseBindMatrices", [](Document & doc) { doc.accessors[kMatrices].componentType = CT::UnsignedInt; } },
	{ "animation input is not FLOAT", "animations/[1]/samplers/[0]/input", [](Document & doc) { doc.accessors[kTimes].componentType = CT::UnsignedInt; } },
	{ "animation input is not SCALAR", "animations/[1]/samplers/[0]/input", [](Document & doc) { doc.animations[1].samplers[0].input = kMoves; } },
	{ "output of a sampler no channel names is a matrix", "animations/[1]/samplers/[3]/output", [](Document & doc)
	{
		auto & sampler = doc.animations[1].samplers.emplace_back();
		sampler.input = kTimes;
		sampler.output = int32_t(Zeros(doc, AT::Mat2, 2));
	} },
	{ "translation is not VEC3", "animations/[1]/channels/[0]", [](Document & doc) { Retype(doc, 0, AT::Scalar); } },
	{ "scale is not VEC3", "animations/[1]/channels/[0]", [](Document & doc) { doc.animations[1].channels[0].target.path = Path::Scale; Retype(doc, 0, AT::Vec4); } },
	{ "rotation is not VEC4", "animations/[1]/channels/[2]", [](Document & doc) { Retype(doc, 2, AT::Vec3); } },
	{ "weights are not SCALAR", "animations/[1]/channels/[1]", [](Document & doc) { Retype(doc, 1, AT::Vec3); } },
	{ "POSITION is not VEC3", "meshes/[1]/primitives/[1]/attributes/POSITION", [](Document & doc) { Dangle(doc, "POSITION", AT::Vec2, 4); } },
	{ "POSITION has no min", "meshes/[1]/primitives/[1]/attributes/POSITION", [](Document & doc) { doc.accessors[kPosition].min.clear(); } },
	{ "POSITION has a short max", "meshes/[1]/primitives/[1]/attributes/POSITION", [](Document & doc) { doc.accessors[kPosition].max.pop_back(); } },
	{ "NORMAL is not VEC3", "meshes/[1]/primitives/[1]/attributes/NORMAL", [](Document & doc) { Dangle(doc, "NORMAL", AT::Vec4, 4); } },
	{ "TANGENT is not VEC4", "meshes/[1]/primitives/[1]/attributes/TANGENT", [](Document & doc) { Dangle(doc, "TANGENT", AT::Vec3, 4); } },
	{ "TEXCOORD is not VEC2", "meshes/[1]/primitives/[1]/attributes/TEXCOORD_0", [](Document & doc) { Dangle(doc, "TEXCOORD_0", AT::Vec3, 4); } },
	{ "COLOR is neither VEC3 nor VEC4", "meshes/[1]/primitives/[1]/attributes/COLOR_0", [](Document & doc) { Dangle(doc, "COLOR_0", AT::Vec2, 4); } },
	{ "JOINTS is not VEC4", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc) { doc.accessors[kJoints].type = AT::Vec2; } },
	{ "JOINTS is signed", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc) { doc.accessors[kJoints].componentType = CT::Byte; } },
	{ "JOINTS is FLOAT", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc) { Prim(doc).attributes["JOINTS_0"] = kWeights; } },
	{ "second JOINTS is not VEC4", "meshes/[1]/primitives/[1]/attributes/JOINTS_1", [](Document & doc) { doc.accessors[kJoints1].type = AT::Vec2; } },
	{ "second JOINTS is signed", "meshes/[1]/primitives/[1]/attributes/JOINTS_1", [](Document & doc) { doc.accessors[kJoints1].componentType = CT::Short; } },
	{ "second WEIGHTS is not VEC4", "meshes/[1]/primitives/[1]/attributes/WEIGHTS_1", [](Document & doc) { Dangle(doc, "WEIGHTS_1", AT::Vec3, 4); } },
	{ "WEIGHTS is not VEC4", "meshes/[1]/primitives/[1]/attributes/WEIGHTS_0", [](Document & doc) { Dangle(doc, "WEIGHTS_0", AT::Vec3, 4); } },
	{ "morph JOINTS is signed", "meshes/[1]/primitives/[1]/targets/[1]/JOINTS_0", [](Document & doc) { Prim(doc).targets[1]["JOINTS_0"] = kJoints; doc.accessors[kJoints].componentType = CT::Byte; } },
	{ "morph TANGENT is not VEC3", "meshes/[1]/primitives/[1]/targets/[1]/TANGENT", [](Document & doc) { Prim(doc).targets[1]["TANGENT"] = kTangent; } },

	// 7: content
	{ "index past the vertices", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { Write<uint16_t>(doc, kIndices, 5, 0, 4); }, true },
	{ "index past the first primitive's vertices", "meshes/[0]/primitives/[0]/indices", [](Document & doc) { Write<uint16_t>(doc, kIndices, 5, 0, 4); }, true },
	{ "index with no vertices", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { Prim(doc).attributes.clear(); for(auto & target : Prim(doc).targets) { target.clear(); } }, true },
	{ "joint past the skin", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc) { Write<uint8_t>(doc, kJoints, 3, 3, 2); }, true },
	{ "first primitive's joint past the skin", "meshes/[0]/primitives/[0]/attributes/JOINTS_0", [](Document & doc) { Write<uint8_t>(doc, kJoints, 3, 3, 2); }, true },
	{ "interleaved joint past the skin", "meshes/[1]/primitives/[1]/attributes/JOINTS_1", [](Document & doc) { Write<uint16_t>(doc, kJoints1, 3, 3, 256); }, true },
	{ "substituted joint past the skin", "meshes/[1]/primitives/[1]/attributes/JOINTS_1", [](Document & doc) { Substitute(doc, kJoints1, 3, 2); }, true },
	{ "joint past the smaller of two skins", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc)
	{
		doc.skins.emplace_back().joints = { 2 };
		doc.nodes[4].mesh = 1;
		doc.nodes[4].skin = 2;
	}, true },
	{ "joint past the smaller skin, the first of two", "meshes/[1]/primitives/[1]/attributes/JOINTS_0", [](Document & doc)
	{
		doc.skins.emplace_back().joints = { 1, 2, 3 };
		doc.nodes[4].mesh = 1;
		doc.nodes[4].skin = 2;
		Write<uint8_t>(doc, kJoints, 3, 3, 2);
	}, true },
	{ "sparse index past the accessor", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 1, 4); }, true },
	{ "sparse indices out of order", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 0, 3); WriteSparseIndex(doc, 1, 1); }, true },
	{ "sparse index twice", "accessors/[8]/sparse/indices", [](Document & doc) { WriteSparseIndex(doc, 0, 3); }, true },
	// Index data is the deliberate exception to glTF 2.0's accessor rule (owner, 2026-11-29).
	{ "sparse index accessor", "meshes/[1]/primitives/[1]/indices", [](Document & doc) { MakeSparse(doc, doc.accessors[kIndices], { 0 }); } },
	{ "index accessor with no bufferView", "meshes/[1]/primitives/[1]/indices", [](Document & doc)
	{
		Accessor indices = doc.accessors[kIndices];
		indices.bufferView = -1;
		indices.byteOffset = 0;
		doc.accessors.push_back(indices);
		Prim(doc).indices = int32_t(doc.accessors.size()) - 1;
	} },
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
		{ "channel without a node", [](Document & doc) { doc.animations[1].channels[1].target.node = -1; } },
		{ "cubic output", [](Document & doc)
		{
			auto & samplers = doc.animations[1].samplers;
			samplers[0].interpolation = samplers[1].interpolation = Cubic;
			samplers[0].output = int32_t(Add(doc, CT::Float, AT::Vec3, std::vector<float>(18)));
			samplers[1].output = int32_t(Add(doc, CT::Float, AT::Scalar, std::vector<float>(12)));
		} },
		{ "buffer nothing filled and nothing reads", [](Document & doc) { doc.buffers.emplace_back().byteLength = 64; } },
		{ "joints past a skin no node pairs with the mesh", [](Document & doc) { doc.skins.emplace_back().joints = { 2 }; } },
		{ "joints of a mesh no node skins", [](Document & doc) { doc.nodes[0].skin = doc.nodes[1].skin = -1; Write<uint8_t>(doc, kJoints, 0, 0, 200); } },
		{ "unindexed primitive", [](Document & doc) { Prim(doc).indices = -1; } },
		{ "primitive of no attributes", [](Document & doc)
		{
			Prim(doc).attributes.clear();
			Prim(doc).targets = std::vector<fx::gltf::Attributes>(2);
			Prim(doc).indices = -1;
		} },
		{ "more inverse bind matrices than joints", [](Document & doc)
		{
			fx::gltf::Skin & skin = doc.skins.emplace_back();
			skin.joints = { 2 };
			skin.inverseBindMatrices = kMatrices;
		} },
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
	int32_t good{size - 1};
};

fx::gltf::raw_extras & MaterialScope(Document & doc) { return doc.materials[1].extensionsAndExtras; }
fx::gltf::raw_extras & TextureScope(Document & doc) { return doc.textures[1].extensionsAndExtras; }
fx::gltf::raw_extras & MeshScope(Document & doc) { return doc.meshes[1].extensionsAndExtras; }
fx::gltf::raw_extras & PrimitiveScope(Document & doc) { return doc.meshes[1].primitives[1].extensionsAndExtras; }
fx::gltf::raw_extras & NodeScope(Document & doc) { return doc.nodes[4].extensionsAndExtras; }
fx::gltf::raw_extras & SceneScope(Document & doc) { return doc.scenes[1].extensionsAndExtras; }
fx::gltf::raw_extras & AnimationScope(Document & doc) { return doc.animations[1].extensionsAndExtras; }
fx::gltf::raw_extras & DocumentScope(Document & doc) { return doc.extensionsAndExtras; }

// Good() has two textures, images, materials, meshes and skins of two joints, and five nodes. The document's
// own extensions, unless a row replaces them, name two variants and one light of either kind.
#define TEXTURE_ROW(extension, key) \
	{ "materials/[1]/extensions/" extension "/" key "/index", true, "{\"" extension "\":{\"" key "\":{\"index\":%d}}}", MaterialScope, 2 }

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
	{ "materials/[1]/extensions/KRE_materials_lobes/sheen/colorTexture/index", true,
		R"({"KRE_materials_lobes":{"sheen":{"colorTexture":{"index":%d}}}})", MaterialScope, 2 },
	{ "materials/[1]/extensions/KRE_materials_lobes/sheen/roughnessTexture/index", true,
		R"({"KRE_materials_lobes":{"sheen":{"roughnessTexture":{"index":%d}}}})", MaterialScope, 2 },
	{ "textures/[1]/extensions/KRE_texture_dds/source", true, R"({"KRE_texture_dds":{"source":%d}})", TextureScope, 2 },
	{ "textures/[1]/extensions/KRE_texture_dds/source", true, R"({"MSFT_texture_dds":{"source":%d}})", TextureScope, 2 },
	{ "meshes/[1]/extensions/MSFT_lod/ids/[1]", false, R"({"MSFT_lod":{"ids":[0,%d]}})", MeshScope, 2 },
	{ "meshes/[1]/extras/Lifaundi_JointsUsed/[0]/skin", true, R"({"Lifaundi_JointsUsed":[{"skin":%d,"joints":[0]}]})", MeshScope, 2, true },
	{ "meshes/[1]/extras/Lifaundi_JointsUsed/[0]/joints/[1]", false, R"({"Lifaundi_JointsUsed":[{"skin":0,"joints":[0,%d]}]})", MeshScope, 2, true },
	{ "meshes/[1]/primitives/[1]/extensions/KHR_materials_variants/mappings/[0]/material", true,
		R"({"KHR_materials_variants":{"mappings":[{"material":%d,"variants":[0]}]}})", PrimitiveScope, 2 },
	{ "meshes/[1]/primitives/[1]/extensions/KHR_materials_variants/mappings/[0]/variants/[1]", false,
		R"({"KHR_materials_variants":{"mappings":[{"material":0,"variants":[0,%d]}]}})", PrimitiveScope, 2 },
	{ "nodes/[4]/extensions/KHR_lights_punctual/light", true, R"({"KHR_lights_punctual":{"light":%d}})", NodeScope, 1 },
	{ "nodes/[4]/extensions/MSFT_lod/ids/[0]", false, R"({"MSFT_lod":{"ids":[%d]}})", NodeScope, 5 },
	{ "nodes/[4]/extensions/EXT_mesh_gpu_instancing/attributes/SCALE", false, R"({"EXT_mesh_gpu_instancing":{"attributes":{"SCALE":%d}}})", NodeScope, 16 },
	{ "scenes/[1]/extensions/EXT_lights_image_based/light", true, R"({"EXT_lights_image_based":{"light":%d}})", SceneScope, 1 },
	{ "extensions/EXT_lights_image_based/lights/[0]/specularImages/[1]/[5]", false,
		R"({"EXT_lights_image_based":{"lights":[{"specularImages":[[0,1,0,1,0,1],[0,1,0,1,0,%d]]}]}})", DocumentScope, 2 },
	{ "animations/[1]/extensions/KRE_root_motion/residual/input", false, R"({"KRE_root_motion":{"residual":{"input":%d,"output":6}}})", AnimationScope, 16, false, kTimes },
	{ "animations/[1]/extensions/KRE_root_motion/residual/output", false, R"({"KRE_root_motion":{"residual":{"input":5,"output":%d}}})", AnimationScope, 16, false, kMoves },
	{ "animations/[1]/extensions/KRE_root_motion/residual/target_node", true, R"({"KRE_root_motion":{"residual":{"target_node":%d}}})", AnimationScope, 5 },
	{ "animations/[1]/extensions/KRE_root_motion/attach_node", true, R"({"KRE_root_motion":{"attach_node":%d}})", AnimationScope, 5 },
};
#undef TEXTURE_ROW

TEST(GltfValidate, EveryIndexUnpackDecodesIsInRangeOrItsSentinel)
{
	for (extension_row const& row : kExtensionRows)
	{
		SCOPED_TRACE(row.json);
		for (int32_t const value : { row.good, -1, row.size, -2, INT32_MAX, INT32_MIN })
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
			bool const good = value == row.good || (value == -1 && row.optional);
			EXPECT_EQ(ee.Unpack(doc, record), good) << value << "\n" << FormatLoadRecord(record);
			EXPECT_EQ(Reports(record, row.path), !good) << value << "\n" << FormatLoadRecord(record);
		}
	}
}

// An extension's texture reference is held to the core reference's rule: its texCoord names a UV set.
// RED IF MaterialTextures stops passing the reference to TextureReference.
TEST(GltfValidate, AnExtensionTexturesNegativeTexCoordIsRefused)
{
	Document doc = Good();
	MaterialScope(doc).extensions = SchemaRaw::Raw("%s", R"({"KHR_materials_specular":{"specularColorTexture":{"index":1,"texCoord":-1}}})");
	load_record record;
	fx::ExtensionsAndExtras ee;
	EXPECT_FALSE(ee.Unpack(doc, record));
	EXPECT_TRUE(Reports(record, "materials/[1]/extensions/KHR_materials_specular/specularColorTexture/texCoord")) << FormatLoadRecord(record);
}

// EXT_lights_image_based: each mip level of a specular map is a cube, so it names six images.
TEST(GltfValidate, AnImageBasedLightsMipLevelHasSixFaces)
{
	for (int const faces : { 0, 1, 5, 6, 7 })
	{
		SCOPED_TRACE(faces);
		std::string level;
		for (int f = 0; f < faces; ++f)
		{
			level += (f ? ",1" : "1");
		}
		Document doc = Good();
		doc.extensionsAndExtras.extensions = SchemaRaw::Raw(
			R"({"EXT_lights_image_based":{"lights":[{"specularImages":[[0,0,0,0,0,0],[%s]]}]}})", level.c_str());
		load_record record;
		fx::ExtensionsAndExtras ee;
		EXPECT_EQ(ee.Unpack(doc, record), faces == 6) << FormatLoadRecord(record);
		EXPECT_EQ(record.validation.size(), faces == 6 ? 0u : 1u) << FormatLoadRecord(record);
		EXPECT_EQ(Reports(record, "extensions/EXT_lights_image_based/lights/[0]/specularImages/[1]"), faces != 6)
			<< FormatLoadRecord(record);
	}
}

TEST(GltfValidate, ARootMotionResidualIsTimesAndAsManyKeys)
{
	std::string const at = "animations/[1]/extensions/KRE_root_motion/residual/";
	struct { uint32_t input, output; char const* refused; } const rows[] = {
		{ kTimes, kMoves, nullptr },
		{ kTimes, kRotations, nullptr },
		{ kMoves, kMoves, "input" },
		{ kShorts, kMoves, "input" },
		{ kWhole, kMoves, "input" },
		{ kTimes, kTimes, "output" },
		{ kTimes, kMatrices, "output" },
		{ kTimes, kShorts, "output" },
		{ kTimes, kNormal, "output" },
	};
	for (auto const& row : rows)
	{
		SCOPED_TRACE(std::to_string(row.input) + " " + std::to_string(row.output));
		Document doc = Good();
		Add(doc, CT::Float, AT::Vec4, std::vector<float>(8));
		Add(doc, CT::Short, AT::Vec3, std::vector<int16_t>(6));
		Add(doc, CT::UnsignedInt, AT::Scalar, std::vector<uint32_t>(2));
		doc.animations[1].extensionsAndExtras.extensions =
			SchemaRaw::Raw(R"({"KRE_root_motion":{"residual":{"input":%u,"output":%u}}})", row.input, row.output);
		load_record record;
		fx::ExtensionsAndExtras ee;
		EXPECT_EQ(ee.Unpack(doc, record), row.refused == nullptr) << FormatLoadRecord(record);
		EXPECT_EQ(record.validation.size(), row.refused ? 1u : 0u) << FormatLoadRecord(record);
		EXPECT_TRUE(!row.refused || Reports(record, at + row.refused)) << FormatLoadRecord(record);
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
		std::istringstream good(Glb(Chunk(detail::GLBChunkJSON, TriangleText("")) + Chunk(detail::GLBChunkBIN, TriangleBytes(2))));
		auto triangle = LoadFromBinary(good, fx::gltf::document_root::Directory(dir.string()), record);
		ASSERT_TRUE(triangle) << FormatLoadRecord(record);
		triangle->buffers[0].data[40] = uint8_t(last);
		std::ostringstream cbor;
		ASSERT_FALSE(fx::gltf::Save(*triangle, cbor, fx::gltf::document_root::Directory(""), true, true));
		// A .glb whose buffer is beside it, not in it.
		auto const beside = Write("beside.glb", Glb(Chunk(detail::GLBChunkJSON, TriangleText(kExternal))));
		std::function<std::optional<Document>(load_record &)> const loaders[] = {
			[&](load_record & r) { return Load(text, r); },
			[&](load_record & r) { return Load(glb, r); },
			[&](load_record & r) { return Load(beside, r); },
			[&](load_record & r) { return LoadFromText(text, r); },
			[&](load_record & r) { std::istringstream in(TriangleText(kExternal)); return LoadFromText(in, fx::gltf::document_root::Directory(dir.string()), r); },
			[&](load_record & r) { return LoadFromBinary(glb, r); },
			[&](load_record & r) { return LoadFromBinary(beside, r); },
			[&](load_record & r) { std::istringstream in(cbor.str()); return LoadFromBinary(in, fx::gltf::document_root::Directory(dir.string()), r); },
			[&](load_record & r) { std::istringstream in(packed); return LoadFromBinary(in, fx::gltf::document_root::Directory(dir.string()), r); },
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

namespace
{

// A 28-byte buffer: floats 1, 2, 3, 4 (view 0), two uint16 sparse indices (view 1), float sparse values
// 20, 40 (view 2), and accessor 0, a SCALAR float of 4 over view 0 with that substitution. `buffer` is
// the base64 of the buffer, which holds the indices.
std::string SparseText(char const* buffer, char const* indicesAt = "", char const* valuesAt = "")
{
	return std::string(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":28,"uri":"data:application/octet-stream;base64,)") + buffer + R"("}],
		"bufferViews":[{"buffer":0,"byteLength":16},{"buffer":0,"byteOffset":16,"byteLength":4},{"buffer":0,"byteOffset":20,"byteLength":8}],
		"accessors":[{"bufferView":0,"componentType":5126,"count":4,"type":"SCALAR",
			"sparse":{"count":2,"indices":{"bufferView":1,"componentType":5123)" + indicesAt + R"(},"values":{"bufferView":2)" + valuesAt + R"(}}}]})";
}

constexpr char kIndices13[] = "AACAPwAAAEAAAEBAAACAQAEAAwAAAKBBAAAgQg==";   // 1, 3
constexpr char kIndices14[] = "AACAPwAAAEAAAEBAAACAQAEABAAAAKBBAAAgQg==";   // 1, 4
constexpr char kIndices31[] = "AACAPwAAAEAAAEBAAACAQAMAAQAAAKBBAAAgQg==";   // 3, 1
constexpr char kIndices11[] = "AACAPwAAAEAAAEBAAACAQAEAAQAAAKBBAAAgQg==";   // 1, 1

}

// Through the text loader, so the schema's reading of a sparse accessor is part of what is pinned: past
// Validate, GetAttribute applies the substitution with asserts only, so every index it would write
// through is held here. RED IF: a document with one of these breaks loads.
TEST(GltfValidate, LoadingASparseAccessorHoldsItsIndicesAndViews)
{
	struct row { char const* what; std::string text; char const* path; };
	row const rows[] = {
		{ "sparse index past the accessor's count", SparseText(kIndices14), "accessors/[0]/sparse/indices" },
		{ "sparse indices out of order", SparseText(kIndices31), "accessors/[0]/sparse/indices" },
		{ "sparse index twice", SparseText(kIndices11), "accessors/[0]/sparse/indices" },
		{ "sparse indices past their view", SparseText(kIndices13, R"(,"byteOffset":2)"), "accessors/[0]/sparse/indices" },
		{ "sparse values past their view", SparseText(kIndices13, "", R"(,"byteOffset":4)"), "accessors/[0]/sparse/values" },
	};
	for (row const& r : rows)
	{
		load_record record;
		std::istringstream in(r.text);
		EXPECT_FALSE(fx::gltf::LoadFromText(in, std::nullopt, record)) << r.what;
		EXPECT_TRUE(Reports(record, r.path)) << r.what << ": " << FormatLoadRecord(record);
	}

	load_record record;
	std::istringstream in(SparseText(kIndices13));
	EXPECT_TRUE(fx::gltf::LoadFromText(in, std::nullopt, record)) << FormatLoadRecord(record);
}

// glTF 2.0 3.6.2.3: an accessor with no bufferView is zeros, so it loads.
TEST(GltfValidate, LoadingAnAccessorWithNoBufferViewPasses)
{
	load_record record;
	std::istringstream in(R"({"asset":{"version":"2.0"},
		"accessors":[{"componentType":5126,"count":3,"type":"VEC3","min":[0,0,0],"max":[0,0,0]}],
		"meshes":[{"primitives":[{"attributes":{"POSITION":0}}]}]})");
	EXPECT_TRUE(fx::gltf::LoadFromText(in, std::nullopt, record)) << FormatLoadRecord(record);
}

// Only the first buffer may have no uri, and an embedded buffer holds exactly byteLength bytes:
// Save asserts the first of every document it is handed, so the loader refuses what breaks it.
namespace
{
std::optional<fx::gltf::Document> LoadText(std::string const& json, load_record & record)
{
	std::istringstream in(json);
	return fx::gltf::LoadFromText(in, std::nullopt, record);
}
}

TEST(GltfLoadBuffers, OnlyTheFirstBufferMayHaveNoUri)
{
	load_record record;
	auto doc = LoadText(R"({"asset":{"version":"2.0"},"buffers":[)"
		R"({"byteLength":3,"uri":"data:application/octet-stream;base64,AAAA"},{"byteLength":4}]})", record);
	EXPECT_FALSE(doc.has_value());
	EXPECT_NE(FormatLoadRecord(record).find("only the first buffer"), std::string::npos) << FormatLoadRecord(record);
}

TEST(GltfLoadBuffers, AnEmbeddedBufferHoldsExactlyItsByteLength)
{
	// "AAAA" decodes to 3 bytes; byteLength 2 is within the decoder's padding allowance.
	load_record record;
	auto doc = LoadText(R"({"asset":{"version":"2.0"},"buffers":[)"
		R"({"byteLength":2,"uri":"data:application/octet-stream;base64,AAAA"}]})", record);
	ASSERT_TRUE(doc.has_value()) << FormatLoadRecord(record);
	ASSERT_EQ(doc->buffers.size(), 1u);
	EXPECT_EQ(doc->buffers[0].data.size(), 2u);
}
