// What the core glTF structs read and write, pinned through the document tables and Save alone so the
// tests do not know which JSON library is underneath. A write is judged by its parsed value: key order
// and the spelling of a float are not. The loaders also hold a document to the rules of
// fx/gltf_validate.h, which these one-member documents do not satisfy, so the tables are read directly.
#include "fx/gltf.h"
#include "fx/gltf_tables.h"
#include "Json/json_document.h"
#include "Support/load_record.h"
#include "generated/tree_paths.h"

#include <yyjson/src/yyjson.h>
#include <gtest/gtest.h>

#include <cfloat>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

namespace
{

std::string Slurp(std::string const& path)
{
	std::ifstream file(path, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(file), {});
}

std::string FixtureText()
{
	return Slurp(std::string(REPO_ROOT) + "/tests/data/gltf/core_structs.gltf");
}

struct parsed : std::optional<fx::gltf::Document>
{
	std::string why;
};

parsed Parse(std::string const& text)
{
	load_record record;
	parsed out;
	out.emplace();
	if(!fx::gltf::detail::ReadStructure(text, false, &*out, fx::gltf::kDocumentSet, record)
	|| !fx::gltf::detail::LoadBuffers(out->buffers, {std::nullopt, {}}, record))
	{
		out.reset();
	}
	out.why = FormatLoadRecord(record);
	return out;
}

// One-member documents, so a test states only the struct it is about.
parsed ParseWith(std::string const& members)
{
	return Parse(R"({"asset":{"version":"2.0"},)" + members + "}");
}

std::string Written(fx::gltf::Document const& doc)
{
	std::ostringstream out;
	auto const err = fx::gltf::Save(doc, out, fx::gltf::document_root::Directory(""), false);
	EXPECT_FALSE(err.has_value()) << (err ? err->what : "");
	return out.str();
}

// Order-blind equality; a number is compared as the float the structs hold.
bool Same(yyjson_val* a, yyjson_val* b, std::string const& at, std::string& why)
{
	why = at;
	if(yyjson_is_num(a) && yyjson_is_num(b))
	{
		return float(yyjson_get_num(a)) == float(yyjson_get_num(b));
	}
	if(yyjson_get_type(a) != yyjson_get_type(b))
	{
		return false;
	}
	if(yyjson_is_obj(a))
	{
		if(yyjson_obj_size(a) != yyjson_obj_size(b))
		{
			why = at + " (key count)";
			return false;
		}
		size_t i = 0;
		size_t n = 0;
		yyjson_val* key = nullptr;
		yyjson_val* value = nullptr;
		yyjson_obj_foreach(a, i, n, key, value)
		{
			yyjson_val* const peer = yyjson_obj_getn(b, yyjson_get_str(key), yyjson_get_len(key));
			std::string const under = at + "/" + yyjson_get_str(key);
			if(!peer)
			{
				why = under + " (missing)";
				return false;
			}
			if(!Same(value, peer, under, why))
			{
				return false;
			}
		}
		return true;
	}
	if(yyjson_is_arr(a))
	{
		if(yyjson_arr_size(a) != yyjson_arr_size(b))
		{
			return false;
		}
		for(size_t i = 0; i < yyjson_arr_size(a); ++i)
		{
			if(!Same(yyjson_arr_get(a, i), yyjson_arr_get(b, i), at + "/" + std::to_string(i), why))
			{
				return false;
			}
		}
		return true;
	}
	return yyjson_equals(a, b);
}

::testing::AssertionResult SameJson(std::string const& a, std::string const& b)
{
	load_record record;
	auto const x = LF::Json::Document::Parse(a, record);
	auto const y = LF::Json::Document::Parse(b, record);
	if(!x || !y)
	{
		return ::testing::AssertionFailure() << "unparsable: " << FormatLoadRecord(record);
	}
	std::string why;
	if(Same(x.root(), y.root(), "", why))
	{
		return ::testing::AssertionSuccess();
	}
	return ::testing::AssertionFailure() << "differ at " << why << "\n" << a << "\n" << b;
}

// The whole of what a document with these members writes, the asset aside.
void ExpectWrites(std::string const& members, std::string const& expected)
{
	auto const doc = ParseWith(members);
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_TRUE(SameJson(R"({"asset":{"version":"2.0"},)" + expected + "}", Written(*doc)));
}

std::string Cbor(fx::gltf::Document const& doc)
{
	std::ostringstream out;
	auto const err = fx::gltf::Save(doc, out, fx::gltf::document_root::Directory(""), true, true);
	EXPECT_FALSE(err.has_value()) << (err ? err->what : "");
	return out.str();
}

parsed Binary(std::string const& bytes)
{
	load_record record;
	parsed out;
	out.emplace();
	fx::gltf::detail::GLBHeader header;
	std::memcpy(&header, bytes.data(), sizeof(header));
	if(!fx::gltf::detail::ReadStructure(std::string_view(bytes).substr(sizeof(header), header.jsonHeader.chunkLength),
		header.magic == fx::gltf::detail::GLBHeaderMagicCBOR, &*out, fx::gltf::kDocumentSet, record))
	{
		out.reset();
	}
	out.why = FormatLoadRecord(record);
	return out;
}

}

TEST(FxGltfCore, EveryMemberReads)
{
	auto const loaded = Parse(FixtureText());
	ASSERT_TRUE(loaded.has_value()) << loaded.why;
	fx::gltf::Document const& d = *loaded;

	EXPECT_EQ(d.asset.copyright, "c");
	EXPECT_EQ(d.asset.minVersion, "2.0");
	EXPECT_EQ(d.scene, 0);
	EXPECT_EQ(d.scenes[0].nodes, (std::vector<uint32_t>{0}));
	EXPECT_EQ(d.nodes[0].children, (std::vector<int32_t>{1}));
	EXPECT_EQ(d.nodes[0].rotation[1], 0.5f);
	EXPECT_EQ(d.nodes[1].matrix[13], 5.f);
	EXPECT_EQ(d.nodes[2].mesh, -1);
	EXPECT_EQ(d.meshes[0].weights, (std::vector<float>{0.25f, 0.75f}));
	EXPECT_EQ(d.meshes[0].primitives[0].attributes.at("JOINTS_0"), 1u);
	EXPECT_EQ(d.meshes[0].primitives[0].mode, fx::gltf::Primitive::Mode::Lines);
	EXPECT_EQ(d.meshes[0].primitives[0].targets[1].at("NORMAL"), 0u);
	EXPECT_EQ(d.accessors[0].type, fx::gltf::Accessor::Type::Vec3);
	EXPECT_EQ(d.accessors[0].min[2], 0.1f);
	EXPECT_TRUE(d.accessors[0].normalized);
	EXPECT_EQ(d.accessors[1].sparse.indices.componentType, fx::gltf::Accessor::ComponentType::UnsignedInt);
	EXPECT_EQ(d.accessors[1].sparse.values.byteOffset, 8u);
	// An enum stored as a number keeps a number glTF does not name.
	EXPECT_EQ(int(d.accessors[2].componentType), 9999);
	EXPECT_EQ(int(d.bufferViews[1].target), 7);
	EXPECT_EQ(d.animations[0].channels[0].target.path, fx::gltf::Animation::Channel::Target::Path::Weights);
	EXPECT_EQ(d.animations[0].channels[1].target.node, -1);
	EXPECT_EQ(d.animations[0].samplers[0].interpolation, fx::gltf::Animation::Sampler::Type::CubicSpline);
	EXPECT_EQ(d.buffers[0].data.size(), 3u);
	EXPECT_EQ(d.cameras[0].perspective.zfar, 100.f);
	EXPECT_TRUE(std::isnan(d.cameras[1].perspective.zfar));
	EXPECT_EQ(d.cameras[2].orthographic.ymag, 2.f);
	EXPECT_EQ(d.cameras[2].type, fx::gltf::Camera::Type::Orthographic);
	EXPECT_EQ(d.images[0].uri, "My Tex.png");
	EXPECT_EQ(d.samplers[0].wrapT, fx::gltf::Sampler::WrappingMode::MirroredRepeat);
	EXPECT_TRUE(d.samplers[1].empty());
	EXPECT_EQ(d.materials[0].alphaMode, fx::gltf::Material::AlphaMode::Mask);
	EXPECT_EQ(d.materials[0].normalTexture.texCoord, 1);
	EXPECT_EQ(d.materials[0].occlusionTexture.strength, 0.5f);
	EXPECT_EQ(d.materials[0].pbrMetallicRoughness.roughnessFactor, 0.125f);
	EXPECT_EQ(d.materials[0].emissiveFactor[2], 1.f);
	EXPECT_EQ(d.skins[0].joints, (std::vector<uint32_t>{0, 1}));
	EXPECT_EQ(d.extensionsUsed, (std::vector<std::string>{"KHR_x"}));
}

TEST(FxGltfCore, EveryMemberIsWrittenBack)
{
	std::string expected = FixtureText();
	// The two differences are the decoded uri and the empty struct a material omits.
	expected.replace(expected.find("My%20Tex.png"), 12, "My Tex.png");
	std::string const empty = R"({"pbrMetallicRoughness": {}}, {})";
	expected.replace(expected.find(empty), empty.size(), "{}, {}");

	auto const loaded = Parse(FixtureText());
	ASSERT_TRUE(loaded.has_value()) << loaded.why;
	EXPECT_TRUE(SameJson(expected, Written(*loaded)));
}

TEST(FxGltfCore, CborAndJsonChunksCarryTheSameDocument)
{
	auto const loaded = Parse(FixtureText());
	ASSERT_TRUE(loaded.has_value());
	std::ostringstream text;
	ASSERT_FALSE(fx::gltf::Save(*loaded, text, fx::gltf::document_root::Directory(""), true, false).has_value());

	// Every chunk starts on a four-byte boundary whatever the structural length was.
	for(std::string const& bytes : {Cbor(*loaded), text.str()})
	{
		uint32_t chunk = 0;
		std::memcpy(&chunk, bytes.data() + 12, 4);
		EXPECT_EQ(chunk % 4, 0u);
		auto const back = Binary(bytes);
		ASSERT_TRUE(back.has_value()) << back.why;
		EXPECT_TRUE(SameJson(Written(*loaded), Written(*back)));
	}
}

TEST(FxGltfCore, CborTakesNulPadding)
{
	for(size_t n = 1; n <= 4; ++n)
	{
		auto doc = ParseWith(R"("nodes":[{"name":")" + std::string(n, 'x') + R"("}])");
		ASSERT_TRUE(doc.has_value());
		auto const back = Binary(Cbor(*doc));
		ASSERT_TRUE(back.has_value()) << back.why;
		EXPECT_EQ(back->nodes[0].name.size(), n);
	}
}

// glTF says a JSON chunk is padded with spaces; files padded with NULs load too.
TEST(FxGltfCore, AJsonChunkMayBePaddedWithNuls)
{
	std::string chunk = R"({"asset":{"version":"2.0"},"nodes":[{"name":"a"}]})";
	chunk.append(8 - chunk.size() % 4, '\0');
	fx::gltf::detail::GLBHeader header{fx::gltf::detail::GLBHeaderMagic, 2, 0,
		{uint32_t(chunk.size()), fx::gltf::detail::GLBChunkJSON}};
	header.length = uint32_t(sizeof(header) + chunk.size());
	auto const doc = Binary(std::string(reinterpret_cast<char const*>(&header), sizeof(header)) + chunk);
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_EQ(doc->nodes[0].name, "a");
}

TEST(FxGltfCore, RequiredMembersAreRequired)
{
	EXPECT_FALSE(Parse("{}").has_value());
	EXPECT_FALSE(Parse(R"({"asset":{}})").has_value());
	for(char const* members : {
		R"("accessors":[{"count":1,"type":"VEC2"}])", R"("accessors":[{"componentType":5126,"type":"VEC2"}])",
		R"("accessors":[{"componentType":5126,"count":1}])",
		R"("accessors":[{"componentType":5126,"count":1,"type":"VEC2","sparse":{"count":1}}])",
		R"("animations":[{"channels":[]}])", R"("animations":[{"samplers":[]}])",
		R"("animations":[{"channels":[{"sampler":0}],"samplers":[]}])",
		R"("animations":[{"channels":[{"sampler":0,"target":{}}],"samplers":[]}])",
		R"("animations":[{"channels":[],"samplers":[{"input":0}]}])",
		R"("bufferViews":[{"buffer":0}])", R"("bufferViews":[{"byteLength":0}])", R"("buffers":[{}])",
		R"("cameras":[{}])", R"("cameras":[{"type":"perspective"}])", R"("cameras":[{"type":"orthographic"}])",
		R"("cameras":[{"type":"perspective","perspective":{"yfov":1}}])",
		R"("meshes":[{}])", R"("meshes":[{"primitives":[{}]}])", R"("skins":[{}])",
		R"("materials":[{"normalTexture":{}}])"})
	{
		EXPECT_FALSE(ParseWith(members).has_value()) << members;
	}
}

TEST(FxGltfCore, WrongValuesAreRefused)
{
	for(char const* members : {
		R"("accessors":[{"componentType":5126,"count":1,"type":"VEC9"}])",
		R"("animations":[{"channels":[{"sampler":0,"target":{"path":"spin"}}],"samplers":[]}])",
		R"("animations":[{"channels":[],"samplers":[{"input":0,"output":0,"interpolation":"EASE"}]}])",
		R"("cameras":[{"type":"fisheye"}])", R"("materials":[{"alphaMode":"GLASS"}])",
		R"("nodes":[{"name":5}])", R"("nodes":[{"mesh":"x"}])", R"("nodes":[{"translation":[1,2]}])",
		R"("images":[{"uri":"a%zz.png"}])", R"("nodes":5)"})
	{
		EXPECT_FALSE(ParseWith(members).has_value()) << members;
	}
	EXPECT_FALSE(Parse("{").has_value());
	EXPECT_FALSE(Parse("[]").has_value());
}

// Call 1: a fixed array is its whole length, in either direction.
TEST(FxGltfCore, AFixedArrayIsReadAtItsExactLength)
{
	for(char const* members : {R"("nodes":[{"translation":[1,2,3,4]}])", R"("materials":[{"emissiveFactor":[1,2]}])",
		R"("nodes":[{"matrix":[1]}])", R"("nodes":[{"rotation":[0,0,0,1,0]}])"})
	{
		EXPECT_FALSE(ParseWith(members).has_value()) << members;
	}
}

// Files this library saved spell an element at its defaults `null`. What the element must hold is still owed.
TEST(FxGltfCore, ANullElementIsAnEmptyOne)
{
	ExpectWrites(R"("nodes":[null,{"name":"n"}],"materials":[null],"scenes":[null],"textures":[null],"images":[null],"samplers":[null])",
		R"("nodes":[{},{"name":"n"}],"materials":[{}],"scenes":[{}],"textures":[{}],"images":[{}],"samplers":[{}])");
	for(char const* members : {R"("accessors":[null])", R"("buffers":[null])", R"("bufferViews":[null])", R"("meshes":[null])",
		R"("skins":[null])", R"("cameras":[null])", R"("meshes":[{"primitives":[null]}])", R"("nodes":[5])", R"("nodes":["n"])"})
	{
		EXPECT_FALSE(ParseWith(members).has_value()) << members;
	}
}

TEST(FxGltfCore, ANullValueIsNotARequiredOne)
{
	EXPECT_FALSE(Parse(R"({"asset":null})").has_value());
	for(char const* members : {R"("cameras":[{"type":"perspective","perspective":null}])",
		R"("cameras":[{"type":"orthographic","orthographic":null}])", R"("buffers":[{"byteLength":null}])",
		R"("meshes":[{"primitives":null}])", R"("accessors":[{"componentType":5126,"count":1,"type":null}])",
		R"("materials":[{"normalTexture":{"index":null}}])"})
	{
		EXPECT_FALSE(ParseWith(members).has_value()) << members;
	}
}

TEST(FxGltfCore, TheLargestFloatRoundTripsAndALargerNumberIsRefused)
{
	auto const doc = ParseWith(R"("accessors":[{"componentType":5126,"count":1,"type":"VEC2","max":[3.4028235e+38],"min":[-3.4028235e+38]}])");
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_EQ(doc->accessors[0].max, std::vector<float>{FLT_MAX});
	auto const again = Parse(Written(*doc));
	ASSERT_TRUE(again.has_value()) << again.why;
	EXPECT_EQ(again->accessors[0].min, std::vector<float>{-FLT_MAX});
	EXPECT_FALSE(ParseWith(R"("nodes":[{"translation":[1e39,0,0]}])").has_value());
}

// Call 12: JSON has no spelling for them, and nlohmann's null read back as an error.
TEST(FxGltfCore, ANonFiniteFloatIsNotSavedAndANegativeZeroIs)
{
	fx::gltf::Document doc;
	doc.asset.version = "2.0";
	doc.nodes.emplace_back().translation = {-0.f, 1, 0};
	EXPECT_NE(Written(doc).find("-0.0"), std::string::npos);
	for(float const bad : {INFINITY, NAN})
	{
		doc.nodes[0].translation[1] = bad;
		std::ostringstream out;
		auto const err = fx::gltf::Save(doc, out, fx::gltf::document_root::Directory(""), false);
		ASSERT_TRUE(err.has_value());
		EXPECT_NE(err->what.find("translation"), std::string::npos) << err->what;
	}
}

TEST(FxGltfCore, OnlyTheChosenCameraIsRead)
{
	auto const doc = ParseWith(
		R"("cameras":[{"type":"perspective","perspective":{"yfov":1,"znear":2},"orthographic":{"xmag":9,"ymag":9,"zfar":9,"znear":9}}])");
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_TRUE(SameJson(R"({"asset":{"version":"2.0"},"cameras":[{"type":"perspective","perspective":{"yfov":1,"znear":2}}]})",
		Written(*doc)));
}

TEST(FxGltfCore, DefaultsAreOmitted)
{
	ExpectWrites(R"("nodes":[{"camera":-1,"mesh":-1,"skin":-1,"scale":[1,1,1],"rotation":[0,0,0,1],"translation":[0,0,0],"children":[],"name":""}])",
		R"("nodes":[{}])");
	ExpectWrites(R"("materials":[{"alphaMode":"OPAQUE","alphaCutoff":0.5,"doubleSided":false,"emissiveFactor":[0,0,0],"emissiveTexture":{"index":-1,"texCoord":3},"pbrMetallicRoughness":{"metallicFactor":1,"extras":{"lost":1}}}])",
		R"("materials":[{}])");
	ExpectWrites(R"("accessors":[{"componentType":5126,"count":0,"type":"VEC2","bufferView":-1,"byteOffset":0,"normalized":false,"max":[],"sparse":{"count":0,"indices":{"bufferView":0,"componentType":5125},"values":{"bufferView":0}}}],"samplers":[{"wrapS":10497}],"scenes":[],"extensionsUsed":[])",
		R"("accessors":[{"componentType":5126,"count":0,"type":"VEC2"}],"samplers":[{}])");
	ExpectWrites(R"("images":[{"bufferView":0}],"textures":[{"sampler":-1,"source":0}],"bufferViews":[{"buffer":0,"byteLength":0,"target":0}])",
		R"("images":[{"bufferView":0}],"textures":[{"source":0}],"bufferViews":[{"buffer":0,"byteLength":0}])");
}

TEST(FxGltfCore, UnknownKeysAreIgnoredAndTheLastDuplicateWins)
{
	auto const doc = ParseWith(R"("bogus":{"a":1},"nodes":[{"bogus":[1],"name":"a","name":"b","mesh":1,"mesh":2,"extras":{"a":1},"extras":{"b":2}}])");
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_EQ(doc->nodes[0].name, "b");
	EXPECT_EQ(doc->nodes[0].mesh, 2);
	EXPECT_TRUE(SameJson(R"({"asset":{"version":"2.0"},"nodes":[{"name":"b","mesh":2,"extras":{"b":2}}]})", Written(*doc)));
}

TEST(FxGltfCore, ExtrasOfAnyShapePassThrough)
{
	ExpectWrites(R"("nodes":[{"extras":5},{"extras":"s"},{"extras":[1,{"a":[]}]},{"extras":{}},{"extensions":{}}])",
		R"("nodes":[{"extras":5},{"extras":"s"},{"extras":[1,{"a":[]}]},{"extras":{}},{"extensions":{}}])");
}

TEST(FxGltfCore, ADocumentThatCannotBeNamedIsNotSaved)
{
	auto refuses = [](fx::gltf::Document const& doc)
	{
		std::ostringstream out;
		return fx::gltf::Save(doc, out, fx::gltf::document_root::Directory(""), false).has_value();
	};
	fx::gltf::Document accessor;
	accessor.accessors.emplace_back().componentType = fx::gltf::Accessor::ComponentType::Float;
	EXPECT_TRUE(refuses(accessor)) << "no type";
	accessor.accessors[0].type = fx::gltf::Accessor::Type::Vec2;
	EXPECT_FALSE(refuses(accessor));
	accessor.accessors[0].componentType = fx::gltf::Accessor::ComponentType::None;
	EXPECT_TRUE(refuses(accessor)) << "no component type";

	fx::gltf::Document camera;
	camera.cameras.emplace_back();
	EXPECT_TRUE(refuses(camera));

	fx::gltf::Document target;
	target.animations.emplace_back().channels.emplace_back().target.path = fx::gltf::Animation::Channel::Target::Path::Undefined;
	EXPECT_TRUE(refuses(target));
}

TEST(FxGltfCore, ANormalTexturesScaleRoundTrips)
{
	auto const doc = ParseWith(R"("materials":[{"normalTexture":{"index":0,"scale":0.5}}])");
	ASSERT_TRUE(doc.has_value()) << doc.why;
	EXPECT_EQ(doc->materials[0].normalTexture.scale, 0.5f);
	EXPECT_TRUE(SameJson(R"({"asset":{"version":"2.0"},"materials":[{"normalTexture":{"index":0,"scale":0.5}}]})", Written(*doc)));
}

TEST(FxGltfCore, NodeWeightsRoundTrip)
{
	auto const doc = ParseWith(R"("nodes":[{"weights":[0.5,1]}])");
	ASSERT_TRUE(doc.has_value());
	EXPECT_EQ(doc->nodes[0].weights, (std::vector<float>{0.5f, 1.f}));
	EXPECT_TRUE(SameJson(R"({"asset":{"version":"2.0"},"nodes":[{"weights":[0.5,1]}]})", Written(*doc)));
}
