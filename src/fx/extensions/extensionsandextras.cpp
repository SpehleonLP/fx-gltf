#include "extensionsandextras.h"
#include "fx/gltf_tables.h"
#include "Schema/schema_json.h"
#include "Support/load_record.h"
#include <yyjson/src/yyjson.h>
#include <algorithm>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

static const char * g_FamiliarExtensions[] =
{
	// in-house / already handled (was g_ExtensionsSupported)
	"KRE_animRoot", "KRE_root_motion", "KRE_rintintin",
	"KRE_texture_dds", "KRE_materials_lobes", "MSFT_texture_dds", "MSFT_packing_normalRoughnessMetallic",
	"MSFT_packing_occlusionRoughnessMetallic", "AGI_articulations",
	"KHR_materials_pbrSpecularGlossiness", "KHR_materials_unlit", "KHR_materials_sheen",
	"KHR_mesh_quantization", "KHR_texture_transform",
	// used to use but we now don't use cause it never came up and took up a spot in the g buffer for nothing.
	"KHR_materials_clearcoat",
	// yes-list, we can parse but they do nothing, to-add
	"KHR_materials_emissive_strength", "KHR_materials_ior", "KHR_node_visibility",
	"KHR_materials_specular", "EXT_mesh_gpu_instancing", "KHR_lights_punctual",
	"KHR_materials_variants", "MSFT_lod", "EXT_lights_image_based", "KHR_animation_pointer",
	// round-trip only (no engine semantics yet)
	"KHR_materials_anisotropy", "KHR_materials_iridescence", "KHR_materials_transmission",
	"KHR_materials_volume", "KHR_materials_dispersion", "KHR_materials_diffuse_transmission",
	""
};

bool fx::IsFamiliarExtension(std::string_view name)
{
	for(const char** p = g_FamiliarExtensions; **p != '\0'; ++p)
		if(name == *p) return true;
	return false;
}

using Schema::Kind;
using Schema::Set;
using Schema::UnknownKeys;
using fx::gltf::IsEmpty;
using fx::gltf::kDefault;

namespace Extensions
{

const Set kEmptySet{ {}, &kDefault<::Empty>, "", UnknownKeys::Ignore };

static const Schema::Field k_animationFields[] = {
	{ .key = "KRE_root_motion", .kind = Kind::Nested, .at = Schema::Rows<Animation>::Member<&Animation::rootMotion>(),
	  .child = &KRE::kRootMotionSet },
};
const Set kAnimationSet{ k_animationFields, &kDefault<Animation>, "animation", UnknownKeys::Ignore };

// KHR_lights_punctual
static const Schema::Field k_spotFields[] = {
	{ .key = "innerConeAngle", .kind = Kind::Float, .at = Schema::Rows<PunctualLight>::Member<&PunctualLight::spotInner>(), .write_default = true },
	{ .key = "outerConeAngle", .kind = Kind::Float, .at = Schema::Rows<PunctualLight>::Member<&PunctualLight::spotOuter>(), .write_default = true },
};
static const Set k_spotSet{ k_spotFields, &kDefault<PunctualLight>, "spot", UnknownKeys::Ignore,
	[](void const* in)
	{
		return !static_cast<PunctualLight const*>(in)->isSpot;
	},
	[](void* out, std::string&)
	{
		static_cast<PunctualLight*>(out)->isSpot = true;
		return true;
	} };

static const Schema::Field k_punctualLightFields[] = {
	FX_ROW(PunctualLight, type, String, .write_default = true),
	FX_ROW(PunctualLight, intensity, Float, .write_default = true),
	FX_FLOATS(PunctualLight, color, 3),
	FX_ROW(PunctualLight, range, Float),
	FX_ROW(PunctualLight, name, String),
	FX_GROUP("spot", k_spotSet, .null_as_empty = true),
};
static const Set k_punctualLightSet{ k_punctualLightFields, &kDefault<PunctualLight>, "light", UnknownKeys::Ignore };

// EXT_lights_image_based. A bad face is skipped and a mip that is no list stays an empty one, so every
// mip keeps its index; irradianceCoefficients keeps the triples it has.
static const Schema::Field k_faces{ .key = "", .kind = Kind::Sequence, .at = Schema::Self(), .elem = &fx::gltf::kInt32Value,
	.container = Schema::MakeContainer<std::vector<int32_t>>(), .items = Schema::ItemPolicy::SkipWithWarning };
static const Schema::Field k_triple{ .key = "", .kind = Kind::Array, .at = Schema::Self(), .count = 3, .elem = &fx::gltf::kFloatValue };
static const Schema::Field k_iblLightFields[] = {
	FX_ROW(IblLight, name, String),
	FX_FLOATS(IblLight, rotation, 4),
	FX_ROW(IblLight, intensity, Float),
	FX_ROW(IblLight, irradianceCoefficients, Array, .write_default = true, .count = 9, .elem = &k_triple,
		.items = Schema::ItemPolicy::SkipWithWarning),
	FX_ROW(IblLight, specularImages, Sequence, .write_default = true, .elem = &k_faces,
		.container = Schema::MakeContainer<std::vector<std::vector<int32_t>>>(), .items = Schema::ItemPolicy::SkipWithWarning),
	FX_ROW(IblLight, specularImageSize, Int32, .write_default = true),
};
static const Set k_iblLightSet{ k_iblLightFields, &kDefault<IblLight>, "light", UnknownKeys::Ignore };

// A nested object holding one member: KHR_lights_punctual.lights, MSFT_lod.ids. `row` is that member's.
#define ONE_ROW(scope, name, ...) \
	static const Schema::Field k_##name##Fields[] = { __VA_ARGS__ }; \
	static const Set k_##name##Set{ k_##name##Fields, &kDefault<scope>, #name, UnknownKeys::Ignore };
#define ONE_AT(scope, name, m, k) .key = name, .kind = Kind::k, .at = Schema::Rows<scope>::Member<&scope::m>()

static const Schema::Field k_nameValue{ .key = "name", .kind = Kind::String, .at = Schema::Self() };
static const std::string k_noName;
static const Set k_variantNameSet{ std::span(&k_nameValue, 1), &k_noName, "variant", UnknownKeys::Ignore };

ONE_ROW(Document, documentLights, { ONE_AT(Document, "lights", punctualLights, Sequence), .null_as_empty = true, .child = &k_punctualLightSet,
	.container = Schema::MakeContainer<std::vector<PunctualLight>>() })
ONE_ROW(Document, documentVariants, { ONE_AT(Document, "variants", variantNames, Sequence), .null_as_empty = true, .child = &k_variantNameSet,
	.container = Schema::MakeContainer<std::vector<std::string>>() })
ONE_ROW(Document, documentIblLights, { ONE_AT(Document, "lights", iblLights, Sequence), .null_as_empty = true, .child = &k_iblLightSet,
	.container = Schema::MakeContainer<std::vector<IblLight>>() })
static const Schema::Field k_documentFields[] = {
	FX_STRUCT(Document, AGI_articulations, AGI::kArticulationsSet),
	FX_GROUP("KHR_lights_punctual", k_documentLightsSet),
	FX_GROUP("KHR_materials_variants", k_documentVariantsSet),
	FX_GROUP("EXT_lights_image_based", k_documentIblLightsSet),
};
const Set kDocumentSet{ k_documentFields, &kDefault<Document>, "document", UnknownKeys::Ignore };

// A mapping's material is written only when it names one: -1 is no valid index.
using VariantMapping = Primitive::VariantMapping;
static const Schema::Field k_variantMappingFields[] = {
	FX_ROW(VariantMapping, material, Int32),
	FX_VALUES(VariantMapping, variants, fx::gltf::kInt32Value, .write_default = true),
};
static const Set k_variantMappingSet{ k_variantMappingFields, &kDefault<VariantMapping>, "mapping", UnknownKeys::Ignore };
ONE_ROW(Primitive, variantMappings, { ONE_AT(Primitive, "mappings", variantMappings, Sequence), .null_as_empty = true, .child = &k_variantMappingSet,
	.container = Schema::MakeContainer<std::vector<VariantMapping>>() })
static const Schema::Field k_primitiveFields[] = {
	FX_GROUP("KHR_materials_variants", k_variantMappingsSet),
};
const Set kPrimitiveSet{ k_primitiveFields, &kDefault<Primitive>, "primitive", UnknownKeys::Ignore };

ONE_ROW(Node, nodeVisibility, { ONE_AT(Node, "visible", visible, Bool) })
ONE_ROW(Node, nodeLight, { ONE_AT(Node, "light", lightIndex, Int32) })
ONE_ROW(Node, nodeLod, { ONE_AT(Node, "ids", msftLodIds, Sequence), .elem = &fx::gltf::kInt32Value,
	.container = Schema::MakeContainer<std::vector<int32_t>>() })
ONE_ROW(Node, gpuInstancing, { .key = "attributes", .kind = Kind::Map,
	.at = Schema::Rows<Node>::Member<&Node::gpuInstancing, &Node::GpuInstancing::attributes>(), .elem = &fx::gltf::kInt32Value,
	.container = Schema::MakeMapContainer<std::map<std::string, int32_t>>() })
static const Schema::Field k_nodeFields[] = {
	FX_STRUCT(Node, AGI_articulations, AGI::kNodeArticulationSet),
	{ ONE_AT(Node, "KRE_rintintin", rintintin, Nested), .child = &KRE::kRinTinTinSet },
	FX_GROUP("KHR_node_visibility", k_nodeVisibilitySet),
	FX_GROUP("EXT_mesh_gpu_instancing", k_gpuInstancingSet),
	FX_GROUP("KHR_lights_punctual", k_nodeLightSet),
	FX_GROUP("MSFT_lod", k_nodeLodSet),
};
const Set kNodeSet{ k_nodeFields, &kDefault<Node>, "node", UnknownKeys::Ignore };

ONE_ROW(Scene, sceneLight, { ONE_AT(Scene, "light", iblLightIndex, Int32) })
static const Schema::Field k_sceneFields[] = {
	FX_GROUP("EXT_lights_image_based", k_sceneLightSet),
};
const Set kSceneSet{ k_sceneFields, &kDefault<Scene>, "scene", UnknownKeys::Ignore };

ONE_ROW(Mesh, meshLod, { ONE_AT(Mesh, "ids", msftLodIds, Sequence), .elem = &fx::gltf::kInt32Value,
	.container = Schema::MakeContainer<std::vector<int32_t>>() })
static const Schema::Field k_meshFields[] = {
	FX_GROUP("MSFT_lod", k_meshLodSet),
};
const Set kMeshSet{ k_meshFields, &kDefault<Mesh>, "mesh", UnknownKeys::Ignore };

// Third-party assets (and our own downgraded output) carry MSFT_texture_dds. It is the strict subset
// of KRE_texture_dds: a source and nothing else, which is exactly a Raw, maskless record. The richer
// record wins when a texture carries both, whichever comes first.
static const Schema::Field k_msftTextureDdsFields[] = {
	{ .key = "source", .kind = Kind::Int32,
	  .at = { Schema::Rows<Texture>::Member<&Texture::msftSource>().mut,
	          Schema::Rows<Texture>::Member<&Texture::dds, &KRE::texture_dds::source>().con },
	  .required = true },
};
static const Set k_msftTextureDdsSet{ k_msftTextureDdsFields, &kDefault<Texture>, "MSFT_texture_dds", UnknownKeys::Ignore,
	[](void const* in)
	{
		return !static_cast<Texture const*>(in)->dds.IsPlainDds();
	} };
static const Schema::Field k_textureFields[] = {
	{ ONE_AT(Texture, "KRE_texture_dds", dds, Nested), .child = &KRE::kTextureDdsSet },
	FX_GROUP("MSFT_texture_dds", k_msftTextureDdsSet),
};
const Set kTextureSet{ k_textureFields, &kDefault<Texture>, "texture", UnknownKeys::Ignore, nullptr,
	[](void* out, std::string& why)
	{
		auto & texture = *static_cast<Texture*>(out);
		int32_t const msft = std::exchange(texture.msftSource, -1);
		if(msft == -1)
		{
			return true;
		}
		if(texture.dds.empty())
		{
			texture.dds = KRE::texture_dds{ .source = msft };
		}
		else
		{
			why = "both KRE_texture_dds and MSFT_texture_dds; the MSFT one is ignored";
		}
		return true;
	} };

ONE_ROW(Material, emissiveStrength, { ONE_AT(Material, "emissiveStrength", emissiveStrength, Float) })
ONE_ROW(Material, ior, { ONE_AT(Material, "ior", ior, Float) })
ONE_ROW(Material, dispersion, { ONE_AT(Material, "dispersion", dispersion, Float) })
// The key is what says the extension is there, so a null one is.
#define KHR_ROW(name, m, set) { ONE_AT(Material, name, m, Nested), .null_as_empty = true, .child = &set }
static const Schema::Field k_materialFields[] = {
	KHR_ROW("KHR_materials_pbrSpecularGlossiness", pbrSpecularGlossiness, KHR::materials::pbrSpecularGlossinessSet),
	KHR_ROW("KHR_materials_unlit", unlit, KHR::materials::unlitSet),
	KHR_ROW("KHR_materials_clearcoat", clearcoat, KHR::materials::clearcoatSet),
	KHR_ROW("KHR_materials_sheen", sheen, KHR::materials::sheenSet),
	KHR_ROW("KHR_materials_specular", specular, KHR::materials::specularSet),
	KHR_ROW("KHR_materials_anisotropy", anisotropy, KHR::materials::anisotropySet),
	KHR_ROW("KHR_materials_iridescence", iridescence, KHR::materials::iridescenceSet),
	KHR_ROW("KHR_materials_transmission", transmission, KHR::materials::transmissionSet),
	KHR_ROW("KHR_materials_volume", volume, KHR::materials::volumeSet),
	KHR_ROW("KHR_materials_diffuse_transmission", diffuseTransmission, KHR::materials::diffuse_transmissionSet),
	KHR_ROW("KRE_materials_lobes", lobes, KRE::materials::lobesSet),
	FX_GROUP("KHR_materials_emissive_strength", k_emissiveStrengthSet),
	FX_GROUP("KHR_materials_ior", k_iorSet),
	FX_GROUP("KHR_materials_dispersion", k_dispersionSet),
};
#undef KHR_ROW
const Set kMaterialSet{ k_materialFields, &kDefault<Material>, "material", UnknownKeys::Ignore };

using Transform = KHR::Texture::Transform;
#define TRANSFORM_ROW(m, k) \
	{ .key = #m, .kind = Kind::k, .at = Schema::Rows<Material::Texture>::Member<&Material::Texture::textureTransform, &Transform::m>()
static const Schema::Field k_transformFields[] = {
	TRANSFORM_ROW(offset, Array), .count = 2, .elem = &fx::gltf::kFloatValue },
	TRANSFORM_ROW(rotation, Float) },
	TRANSFORM_ROW(scale, Array), .count = 2, .elem = &fx::gltf::kFloatValue },
	TRANSFORM_ROW(texCoord, Int32) },
};
#undef TRANSFORM_ROW
static const Set k_transformSet{ k_transformFields, &kDefault<Material::Texture>, "KHR_texture_transform", UnknownKeys::Ignore, nullptr,
	[](void* out, std::string&)
	{
		static_cast<Material::Texture*>(out)->hasTextureTransform = true;
		return true;
	} };
static const Schema::Field k_materialTextureFields[] = {
	FX_GROUP("KHR_texture_transform", k_transformSet, .null_as_empty = true),
};
const Set kMaterialTextureSet{ k_materialTextureFields, &kDefault<Material::Texture>, "texture reference", UnknownKeys::Ignore };

}

namespace Extras
{

std::optional<bool> Material::Flag(Schema::raw_value const& authored)
{
	if(yyjson_mut_is_bool(authored.root()))
	{
		return yyjson_mut_get_bool(authored.root());
	}
	auto const number = Number(authored);
	return number ? std::optional<bool>(*number != 0.0) : std::nullopt;
}

std::optional<double> Material::Number(Schema::raw_value const& authored)
{
	return yyjson_mut_is_num(authored.root()) ? std::optional<double>(yyjson_mut_get_num(authored.root())) : std::nullopt;
}

#define AUTHORED(m) { .key = #m, .kind = Kind::Raw, .at = fx::gltf::ReadOnly<Material, &Material::m>() }
static const Schema::Field k_materialFields[] = {
	FX_ROW(Material, RENDER_ORDER, Float),
	AUTHORED(KRE_has_coat),
	AUTHORED(KRE_albedo_over_coat),
	AUTHORED(LF_THIN_SHELL),
	AUTHORED(LF_SHELL_THICKNESS),
};
#undef AUTHORED
// What is left out on write is 0, not the -1 a material without the property reads as.
static const Material k_orderZero{ .RENDER_ORDER = 0 };
const Set kMaterialSet{ k_materialFields, &k_orderZero, "material extras", UnknownKeys::Ignore };

using JointsUsed = Mesh::JointsUsed;
static const Schema::Field k_jointsUsedFields[] = {
	FX_ROW(JointsUsed, skin, Int32, .required = true),
	FX_VALUES(JointsUsed, joints, fx::gltf::kInt32Value, .required = true),
};
static const Set k_jointsUsedSet{ k_jointsUsedFields, &kDefault<JointsUsed>, "Lifaundi_JointsUsed", UnknownKeys::Ignore };

#define SCREEN_COVERAGE(T) \
	{ .key = "MSFT_screencoverage", .kind = Kind::Sequence, .at = Schema::Rows<T>::Member<&T::msftScreencoverage>(), \
	  .elem = &fx::gltf::kFloatValue, .container = Schema::MakeContainer<std::vector<float>>() }
static const Schema::Field k_meshFields[] = {
	FX_LIST(Mesh, Lifaundi_JointsUsed, k_jointsUsedSet),
	FX_VALUES(Mesh, targetNames, fx::gltf::kStringValue),
	SCREEN_COVERAGE(Mesh),
};
const Set kMeshSet{ k_meshFields, &kDefault<Mesh>, "mesh extras", UnknownKeys::Ignore };

// `capability` is read in any casing, and not at all when it is no string; the canonical spelling is
// written back.
static const Schema::Field k_nodeFields[] = {
	FX_ROW(Node, Lifaundi_PartId, Int32),
	FX_ROW(Node, Lifaundi_Parent, Int32),
	SCREEN_COVERAGE(Node),
	{ .key = "capability", .kind = Kind::Raw, .at = fx::gltf::ReadOnly<Node, &Node::authoredCapability>(), .fold_key = true },
	FX_ROW(Node, capability, String),
};
#undef SCREEN_COVERAGE
const Set kNodeSet{ k_nodeFields, &kDefault<Node>, "node extras", UnknownKeys::Ignore, nullptr,
	[](void* out, std::string&)
	{
		auto & node = *static_cast<Node*>(out);
		Schema::raw_value const authored = std::exchange(node.authoredCapability, {});
		if(yyjson_mut_is_str(authored.root()))
		{
			node.capability.assign(yyjson_mut_get_str(authored.root()), yyjson_mut_get_len(authored.root()));
		}
		return true;
	} };

}

namespace KRE
{

using Curve = RootMotion::HermiteVec3;
static const Schema::Field k_curveFields[] = {
	FX_FLOATS(Curve, v0, 3),
	FX_FLOATS(Curve, t0_in, 3),
	FX_FLOATS(Curve, t0_out, 3),
	FX_FLOATS(Curve, v1, 3),
	FX_FLOATS(Curve, t1_in, 3),
	FX_FLOATS(Curve, t1_out, 3),
};
static const Set k_curveSet{ k_curveFields, &kDefault<Curve>, "curve", UnknownKeys::Ignore };

#define MOTION_ROW(name, m, k) .key = name, .kind = Kind::k, .at = Schema::Rows<RootMotion>::Member<&RootMotion::m>()
static const Schema::Field k_rotationFields[] = {
	{ MOTION_ROW("axis", rotation_axis, Array), .count = 3, .elem = &fx::gltf::kFloatValue },
	{ MOTION_ROW("swing", rotation_swing, Bool) },
	{ MOTION_ROW("twist", rotation_twist, Bool) },
};
static const Set k_rotationSet{ k_rotationFields, &kDefault<RootMotion>, "rotation", UnknownKeys::Ignore };

static const Schema::Field k_residualFields[] = {
	{ MOTION_ROW("input", residual_input, Int32) },
	{ MOTION_ROW("output", residual_output, Int32) },
	{ MOTION_ROW("target_node", residual_target_node, Int32) },
};
static const Set k_residualSet{ k_residualFields, &kDefault<RootMotion>, "residual", UnknownKeys::Ignore };

static const Schema::Field k_rootMotionFields[] = {
	FX_ROW(RootMotion, attach_node, Int32),
	FX_ROW(RootMotion, translation_mask, UInt8),
	FX_ROW(RootMotion, scaling_mask, UInt8),
	FX_GROUP("rotation", k_rotationSet),
	{ MOTION_ROW("translation_curve", translation, Nested), .child = &k_curveSet },
	{ MOTION_ROW("scaling_curve", scaling, Nested), .child = &k_curveSet },
	{ MOTION_ROW("swing_curve", swing, Nested), .child = &k_curveSet },
	{ MOTION_ROW("twist_curve", twist, Nested), .child = &k_curveSet },
	FX_GROUP("residual", k_residualSet),
};
#undef MOTION_ROW
const Set kRootMotionSet{ k_rootMotionFields, &kDefault<RootMotion>, "KRE_root_motion", UnknownKeys::Ignore };

}

namespace
{

// The table of each scope's struct.
template <typename T>
Set const& TableOf();
template <> Set const& TableOf<::Empty>() { return Extensions::kEmptySet; }
template <> Set const& TableOf<Extensions::Animation>() { return Extensions::kAnimationSet; }
template <> Set const& TableOf<Extensions::Material>() { return Extensions::kMaterialSet; }
template <> Set const& TableOf<Extensions::Mesh>() { return Extensions::kMeshSet; }
template <> Set const& TableOf<Extensions::Primitive>() { return Extensions::kPrimitiveSet; }
template <> Set const& TableOf<Extensions::Node>() { return Extensions::kNodeSet; }
template <> Set const& TableOf<Extensions::Scene>() { return Extensions::kSceneSet; }
template <> Set const& TableOf<Extensions::Texture>() { return Extensions::kTextureSet; }
template <> Set const& TableOf<Extensions::Document>() { return Extensions::kDocumentSet; }
template <> Set const& TableOf<Extras::Material>() { return Extras::kMaterialSet; }
template <> Set const& TableOf<Extras::Mesh>() { return Extras::kMeshSet; }
template <> Set const& TableOf<Extras::Node>() { return Extras::kNodeSet; }

// Pack MERGES into whatever the document already carries instead of assigning over it. The typed
// struct only knows its own fields; a modeler's Blender custom property, or an extension this file
// has no struct for, has no field to survive in. Ownership is decided per key: a key the struct READS
// (probe: re-read the held object, write it again, see what comes back) is the struct's, and is
// erased before the fresh value lands -- so a field reset to its default after Unpack really does
// disappear. Every other key is somebody else's and passes through untouched.
template <typename T>
bool Merge(Schema::raw_value & held, T const& value, load_record & record, std::vector<std::string> const& path)
{
	bool const isObject = yyjson_mut_is_obj(held.root());
	if(!isObject && value.empty())
	{
		return true;
	}
	if constexpr(std::is_same_v<T, ::Empty>)
	{
		// No key is the struct's, so nothing merges; an object that says nothing still goes, as below.
		if(yyjson_mut_obj_size(held.root()) == 0)
		{
			held = Schema::raw_value();
		}
		return true;
	}
	Schema::raw_value fresh;
	if(!Schema::WriteTree(&value, TableOf<T>(), fresh, record, path))
	{
		return false;
	}
	if(!isObject)
	{
		held = std::move(fresh);
		return true;
	}

	// An object the struct cannot read is provably nobody's: nothing is erased, and the fresh keys
	// simply overwrite.
	T probe{};
	Schema::raw_value owned;
	load_record unused;
	if(fx::ReadHeld(held, &probe, TableOf<T>(), unused) && Schema::WriteTree(&probe, TableOf<T>(), owned, unused))
	{
		yyjson_mut_obj_iter keys = yyjson_mut_obj_iter_with(owned.root());
		while(yyjson_mut_val* const key = yyjson_mut_obj_iter_next(&keys))
		{
			yyjson_mut_obj_remove_keyn(held.root(), yyjson_mut_get_str(key), yyjson_mut_get_len(key));
		}
	}
	yyjson_mut_obj_iter keys = yyjson_mut_obj_iter_with(fresh.root());
	while(yyjson_mut_val* const key = yyjson_mut_obj_iter_next(&keys))
	{
		if(!yyjson_mut_obj_put(held.root(), yyjson_mut_val_mut_copy(held.doc(), key),
			yyjson_mut_val_mut_copy(held.doc(), yyjson_mut_obj_iter_get_val(key))))
		{
			PushEntry(record.validation, load_severity::Error, path, 0, 0, "out of memory");
			return false;
		}
	}
	if(yyjson_mut_obj_size(held.root()) == 0)
	{
		held = Schema::raw_value();
	}
	return true;
}

template <typename P>
bool PackPair(fx::gltf::raw_extras & held, P const& pair, load_record & record, std::vector<std::string> path)
{
	path.emplace_back("extensions");
	bool const extensions = Merge(held.extensions, pair.extensions, record, path);
	path.back() = "extras";
	return Merge(held.extras, pair.extras, record, path) && extensions;
}

template <typename P>
bool UnpackPair(fx::gltf::raw_extras const& held, P & pair, load_record & record, std::vector<std::string> path)
{
	path.emplace_back("extensions");
	bool const extensions = fx::ReadHeld(held.extensions, &pair.extensions, TableOf<decltype(pair.extensions)>(), record, path);
	path.back() = "extras";
	return fx::ReadHeld(held.extras, &pair.extras, TableOf<decltype(pair.extras)>(), record, path) && extensions;
}

template <typename S, typename T>
bool PackAll(char const* name, std::vector<S> & doc, std::vector<T> const& ee, load_record & record)
{
	bool ok = true;
	for(size_t i = 0; i < std::min(doc.size(), ee.size()); ++i)
	{
		ok &= PackPair(doc[i].extensionsAndExtras, ee[i], record, { name, IndexSegment(i) });
	}
	return ok;
}

template <typename S, typename T>
bool UnpackAll(char const* name, std::vector<S> const& doc, std::vector<T> & ee, load_record & record)
{
	bool ok = true;
	for(size_t i = 0; i < doc.size(); ++i)
	{
		if(doc[i].extensionsAndExtras.empty())
		{
			continue;
		}
		if(ee.empty())
		{
			ee.resize(doc.size());
		}
		ok &= UnpackPair(doc[i].extensionsAndExtras, ee[i], record, { name, IndexSegment(i) });
	}
	return ok;
}

// The document arrays that carry a typed scope.
template <typename Doc, typename EE, typename F>
bool EachArray(Doc & doc, EE & ee, F const& each)
{
	bool ok = true;
#define EACH(x) ok &= each(#x, doc.x, ee.x)
	EACH(accessors);
	EACH(animations);
	EACH(buffers);
	EACH(bufferViews);
	EACH(cameras);
	EACH(images);
	EACH(materials);
	EACH(meshes);
	EACH(nodes);
	EACH(samplers);
	EACH(scenes);
	EACH(skins);
	EACH(textures);
#undef EACH
	return ok;
}

}

bool fx::ReadHeld(Schema::raw_value const& held, void* out, Set const& set, load_record& record, std::span<const std::string> path)
{
	return !yyjson_mut_is_obj(held.root()) || Schema::ReadTree(held, out, set, record, path);
}

bool fx::ExtensionsAndExtras::Pack(fx::gltf::Document & doc, load_record& record) const
{
	bool ok = EachArray(doc, *this, [&](char const* name, auto & array, auto const& typed)
	{
		return PackAll(name, array, typed, record);
	});

	Document stored = document;
	AGI::StoreStageLimits(stored.extensions.AGI_articulations);
	ok &= PackPair(doc.extensionsAndExtras, stored, record, {});

	// FLATTENED primitive scope (KHR_materials_variants). Primitives are nested
	// (doc.meshes[m].primitives[p]) with no doc-level array, so we walk them with
	// a running counter. INVARIANT: the flattened index is defined by MESH-MAJOR/
	// PRIMITIVE-MINOR traversal; Unpack (below) walks the SAME order so index N
	// refers to the same primitive on both sides (the same positional contract the
	// generic per-array Pack/Unpack above already rely on). Never reorder either.
	size_t counter = 0;
	for(auto & m : doc.meshes)
	{
		for(auto & p : m.primitives)
		{
			if(counter < primitives.size())
			{
				ok &= PackPair(p.extensionsAndExtras, primitives[counter], record, { "primitives", IndexSegment(counter) });
			}
			++counter;
		}
	}
	return ok;
}

bool fx::ExtensionsAndExtras::Unpack(fx::gltf::Document const& doc, load_record& record)
{
	for(auto const& key : doc.extensionsRequired)
	{
		if(fx::IsFamiliarExtension(key)) continue;

		char buffer[256];
		snprintf(buffer, sizeof(buffer), "unknown gltf extension: '%s' required", key.c_str());
		throw std::runtime_error(buffer);
	}

	bool ok = EachArray(doc, *this, [&](char const* name, auto const& array, auto & typed)
	{
		return UnpackAll(name, array, typed, record);
	});
	ok &= UnpackPair(doc.extensionsAndExtras, document, record, {});

	// FLATTENED primitive scope (KHR_materials_variants) — see the matching Pack
	// loop for the indexing invariant. Count all primitives (mesh-major/primitive-
	// minor); only allocate the flattened vector if some primitive blob is non-
	// empty (mirrors UnpackAll's lazy resize). Pack rebuilds the IDENTICAL
	// traversal, so flattened index N always denotes the same primitive.
	size_t total = 0;
	bool   any   = false;
	for(auto const& m : doc.meshes)
	{
		for(auto const& p : m.primitives)
		{
			++total;
			any |= !p.extensionsAndExtras.empty();
		}
	}
	if(any)
	{
		primitives.resize(total);
		size_t counter = 0;
		for(auto const& m : doc.meshes)
		{
			for(auto const& p : m.primitives)
			{
				ok &= UnpackPair(p.extensionsAndExtras, primitives[counter], record, { "primitives", IndexSegment(counter) });
				++counter;
			}
		}
	}
	return ok;
}
