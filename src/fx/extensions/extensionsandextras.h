#ifndef EXTENSIONSANDEXTRAS_H
#define EXTENSIONSANDEXTRAS_H
#include "agi_articulation.h"
#include "kre_dds.h"
#include "khr_materials.h"
#include "kre_materials_lobes.h"
#include "kre_rintintin.h"
#include "kre_root_motion.h"
#include <fx/gltf.h>
#include <array>
#include <map>
#include <optional>
#include <span>
#include <vector>

struct Empty
{
	bool empty() const { return true; }
	bool operator==(Empty const&) const { return true; }
};

struct load_record;

namespace Extensions
{
typedef ::Empty Accessor;

struct Animation
{
	KRE::RootMotion rootMotion;
	bool empty() const { return rootMotion.empty(); }
	bool operator==(Animation const& it) const { return rootMotion == it.rootMotion; }
};

typedef ::Empty Buffer;
typedef ::Empty BufferView;
typedef ::Empty Camera;

// Empty because storage and swizzle now live per-TEXTURE in KRE_texture_dds --
// the scope the loader reads -- not per-image or per-sampler.
typedef ::Empty Image;
typedef ::Empty Sampler;

struct Material
{
	//	The extensions of one texture reference (a material's textureInfo), which the
	//	document-level Unpack does not reach: read from the reference's own JSON.
	//	READ-ONLY: nothing writes it back. Presence is kept apart from the value because an
	//	authored identity transform is not the same bytes as none: the matrix built from it
	//	carries -0.f where the identity default carries 0.f, and cooks compare bytes.
	struct Texture
	{
		KHR::Texture::Transform textureTransform;
		bool                    hasTextureTransform{false};
	};

	KHR::materials::pbrSpecularGlossiness pbrSpecularGlossiness;
	KHR::materials::clearcoat			  clearcoat;
	KHR::materials::sheen				  sheen;
	KHR::materials::specular			  specular;

	KHR::materials::unlit unlit;

	// round-trip only (no engine semantics yet)
	KHR::materials::anisotropy           anisotropy;
	KHR::materials::iridescence          iridescence;
	KHR::materials::transmission         transmission;
	KHR::materials::volume               volume;
	KHR::materials::diffuse_transmission diffuseTransmission;
	KRE::materials::lobes                lobes;

	float emissiveStrength{1.f};
	float ior{1.5f};
	float dispersion{0.f};	// KHR_materials_dispersion, round-trip only

	bool empty() const { return pbrSpecularGlossiness.empty() && unlit.empty() && clearcoat.empty() && sheen.empty() && specular.empty()
		&& anisotropy.empty() && iridescence.empty() && transmission.empty() && volume.empty() && diffuseTransmission.empty() && lobes.empty()
		&& emissiveStrength == 1.f && ior == 1.5f && dispersion == 0.f; }
	bool operator==(Material const& it) const { return pbrSpecularGlossiness == it.pbrSpecularGlossiness && unlit == it.unlit && clearcoat == it.clearcoat && sheen == it.sheen && specular == it.specular
		&& anisotropy == it.anisotropy && iridescence == it.iridescence && transmission == it.transmission && volume == it.volume && diffuseTransmission == it.diffuseTransmission && lobes == it.lobes
		&& emissiveStrength == it.emissiveStrength && ior == it.ior && dispersion == it.dispersion; }
};

struct Mesh
{
	// MSFT_lod — `ids` = alternate (lower-LOD) mesh indices into doc.meshes.
	std::vector<int32_t> msftLodIds;

	bool empty() const { return msftLodIds.empty(); }
	bool operator==(Mesh const& it) const { return msftLodIds == it.msftLodIds; }
};

// KHR_materials_variants — per-primitive `mappings`. Note: the ee "Primitive"
// scope is FLATTENED (mesh-major/primitive-minor) at Pack/Unpack time because
// primitives are nested under meshes and have no doc-level array of their own.
struct Primitive
{
	// One entry of the primitive's `mappings` array.
	struct VariantMapping
	{
		int32_t              material{-1};	// index into the GC-compacted materials array
		std::vector<int32_t> variants;		// indices into Document::variantNames (never compacted)

		bool operator==(VariantMapping const& it) const {
			return material == it.material && variants == it.variants; }
	};

	std::vector<VariantMapping> variantMappings;

	bool empty() const { return variantMappings.empty(); }
	bool operator==(Primitive const& it) const { return variantMappings == it.variantMappings; }
};

struct Node
{
	AGI::NodeArticulation	AGI_articulations;
	AGI::NodeArticulation	ANIM_articulations;
	KRE::RinTinTin			rintintin;
	bool					visible{true};
	int32_t					lightIndex{-1};	// KHR_lights_punctual: index into Document::punctualLights
	std::vector<int32_t>	msftLodIds;		// MSFT_lod: alternate (lower-LOD) node indices into Document::nodes

	struct GpuInstancing
	{
		std::map<std::string,int32_t> attributes;
		bool empty() const { return attributes.empty(); }
		bool operator==(GpuInstancing const& it) const { return attributes == it.attributes; }
	} gpuInstancing;

	bool empty() const { return AGI_articulations.empty() && rintintin.empty() && visible && gpuInstancing.empty() && lightIndex == -1 && msftLodIds.empty(); }
	bool operator==(Node const& it) const { return AGI_articulations == it.AGI_articulations && visible == it.visible && gpuInstancing == it.gpuInstancing && lightIndex == it.lightIndex && msftLodIds == it.msftLodIds; }

};

// EXT_lights_image_based — per-scene `light` index into Document::iblLights.
// (Promoted from ::Empty for task 9.)
struct Scene
{
	int32_t iblLightIndex{-1};

	bool empty() const { return iblLightIndex == -1; }
	bool operator==(Scene const& it) const { return iblLightIndex == it.iblLightIndex; }
};

typedef ::Empty Skin;

struct Texture
{
	KRE::texture_dds dds;
	int32_t          msftSource{-1};	// what MSFT_texture_dds names, held only while a read decides between the two

	bool empty() const { return dds.empty(); }
	bool operator==(Texture const& it) const { return dds == it.dds; }
};

// KHR_lights_punctual — one entry of the doc-level `lights` array.
struct PunctualLight
{
	std::string				type;					// "directional"|"point"|"spot"
	std::array<float, 3>	color{1, 1, 1};
	float					intensity{1.f};
	float					range{0.f};				// 0 = infinite -> omit on write
	std::string				name;
	float					spotInner{0.f};
	float					spotOuter{0.7853982f};	// pi/4
	bool					isSpot{false};

	bool operator==(PunctualLight const& it) const
	{
		return type == it.type && color == it.color && intensity == it.intensity && range == it.range
			&& name == it.name && spotInner == it.spotInner && spotOuter == it.spotOuter && isSpot == it.isSpot;
	}
};

// EXT_lights_image_based — one entry of the doc-level `lights` array. Never
// GC-compacted (the array length is invariant). Only specularImages[*][*],
// which index into Document::images, are mark/remapped by the GC.
struct IblLight
{
	std::string							name;
	std::array<float, 4>				rotation{0, 0, 0, 1};	// quaternion, identity default
	float								intensity{1.f};
	std::array<std::array<float, 3>, 9>	irradianceCoefficients{};	// 9 SH RGB triples
	std::vector<std::vector<int32_t>>	specularImages;			// per-mip x 6 faces -> image indices
	int32_t								specularImageSize{0};

	bool operator==(IblLight const& it) const
	{
		return name == it.name && rotation == it.rotation && intensity == it.intensity
			&& irradianceCoefficients == it.irradianceCoefficients
			&& specularImages == it.specularImages && specularImageSize == it.specularImageSize;
	}
};

struct Document
{
	AGI::Articulations AGI_articulations;
	AGI::Articulations ANIM_articulations;

	std::vector<PunctualLight> punctualLights;	// KHR_lights_punctual — doc-level array, never GC-compacted
	std::vector<std::string>   variantNames;	// KHR_materials_variants — doc-level `variants` names, never GC-compacted
	std::vector<IblLight>      iblLights;		// EXT_lights_image_based — doc-level array, never GC-compacted

	bool empty() const { return AGI_articulations.empty() && punctualLights.empty() && variantNames.empty() && iblLights.empty(); };
	bool operator==(Document const& it) const {
		return AGI_articulations == it.AGI_articulations && punctualLights == it.punctualLights
			&& variantNames == it.variantNames && iblLights == it.iblLights; }
};

// What each scope reads out of a document's `extensions` and writes into it.
extern const Schema::Set kEmptySet;
extern const Schema::Set kAnimationSet;
extern const Schema::Set kDocumentSet;
extern const Schema::Set kMeshSet;
extern const Schema::Set kPrimitiveSet;
extern const Schema::Set kNodeSet;
extern const Schema::Set kSceneSet;
extern const Schema::Set kTextureSet;
extern const Schema::Set kMaterialSet;
extern const Schema::Set kMaterialTextureSet;

};

namespace Extras
{
typedef ::Empty Accessor;
typedef ::Empty Animation;
typedef ::Empty Buffer;
typedef ::Empty BufferView;
typedef ::Empty Camera;
typedef ::Empty Image;

struct Material
{
	typedef ::Empty Texture;

	float RENDER_ORDER{-1};

	//	READ-ONLY Blender custom properties: never written, so Pack's merge leaves the
	//	authored keys in place, and empty()/operator== ignore them. Blender 3.2 exports a
	//	bool custom property as the JSON int 0/1 and newer authoring may emit a real bool,
	//	so a flag takes either; anything else is not set, because the property is an author's
	//	checkbox and a typed read failure would refuse the whole material over it.
	Schema::raw_value KRE_has_coat;
	Schema::raw_value KRE_albedo_over_coat;
	//	The rintintin bake's thin-shell markers. An explicit LF_THIN_SHELL out-ranks the
	//	name and alpha heuristics in both directions, so its presence is kept apart from its value.
	Schema::raw_value LF_THIN_SHELL;
	Schema::raw_value LF_SHELL_THICKNESS;

	static std::optional<bool>   Flag(Schema::raw_value const& authored);
	static std::optional<double> Number(Schema::raw_value const& authored);

	bool empty() const { return RENDER_ORDER < 0; }
	bool operator==(Material const& it) const { return RENDER_ORDER == it.RENDER_ORDER; }
};

typedef ::Empty Primitive;

struct Mesh 
{
	struct JointsUsed
	{
		int skin;
		std::vector<int> joints;
		bool empty() const { return skin < 0; }
		bool operator==(JointsUsed const& it) const { return skin == it.skin && joints == it.joints; }
	};
	
	std::vector<JointsUsed> Lifaundi_JointsUsed;
	std::vector<std::string> targetNames;
	std::vector<float>       msftScreencoverage;	// MSFT_lod: per-LOD screen-coverage thresholds

	bool empty() const { return Lifaundi_JointsUsed.empty() && msftScreencoverage.empty(); }
	bool operator==(Mesh const& it) const { return Lifaundi_JointsUsed == it.Lifaundi_JointsUsed && msftScreencoverage == it.msftScreencoverage; }
};

struct Node 
{
	int Lifaundi_PartId{-1};
	int Lifaundi_Parent{-1};
	std::string capability;
	Schema::raw_value authoredCapability;	// as read; the reader moves it into `capability`
	std::vector<float> msftScreencoverage;	// MSFT_lod: per-LOD screen-coverage thresholds

	bool empty() const { return Lifaundi_PartId == -1 && Lifaundi_Parent == -1 && capability.empty() && msftScreencoverage.empty(); }
	bool operator==(Node const& it) const { return Lifaundi_PartId == it.Lifaundi_PartId && Lifaundi_Parent == it.Lifaundi_Parent && capability == it.capability && msftScreencoverage == it.msftScreencoverage; }
};

typedef ::Empty Sampler;
typedef ::Empty Scene;
typedef ::Empty Skin;
typedef ::Empty Texture;

typedef ::Empty Document;

extern const Schema::Set kMaterialSet;
extern const Schema::Set kMeshSet;
extern const Schema::Set kNodeSet;
};

namespace fx
{

// Reads one scope out of the holder a document keeps it in. A holder that is empty or is not an
// object leaves `out` alone. False when something in it is wrong, every problem in `record.reading`
// under `path`.
[[nodiscard]] bool ReadHeld(Schema::raw_value const& held, void* out, Schema::Set const& set, load_record& record,
	std::span<const std::string> path = {});

bool IsFamiliarExtension(std::string_view name);

// Every texture index a sprite-shaped document's materials name and every image index its textures'
// extensions name, extension slots included: what Validate and Unpack check of those tables beyond
// ValidateBase, for a document that is no gltf::Document. Every break is an Error in
// `record.validation`; false when there was one.
[[nodiscard]] bool ValidateTextureIndices(fx::gltf::DocumentBase const& doc, std::span<fx::gltf::Material const> materials, load_record& record);

struct ExtensionsAndExtras
{
	template<typename S, typename T>
	struct Pair
	{
		S extensions{};
		T extras{};

		bool operator==(Pair<S, T> const& it) const
		{
			return extensions == it.extensions && extras == it.extras;
		}
	};

#define EE_t(x) typedef Pair<Extensions::x, Extras::x> x;
#define EE_v(x) EE_t(x) std::vector<Pair<Extensions::x, Extras::x>>

	// Both read or write every scope and report every problem in `record`; false when there was one.
	// An index Unpack decodes names something in `doc` (an optional one may be -1), or it is a problem;
	// so is an extension the document requires and nothing here knows. Unpack sizes every array
	// (and `primitives`) to the document's, so entry i is the document's i-th, default when it holds none.
	[[nodiscard]] bool Pack(fx::gltf::Document & doc, load_record& record) const;
	[[nodiscard]] bool Unpack(gltf::Document const& doc, load_record& record);

	EE_v(Accessor)   accessors;
	EE_v(Animation)  animations;
	EE_v(Buffer)     buffers;
	EE_v(BufferView) bufferViews;
	EE_v(Camera)     cameras;
	EE_v(Image)      images;
	EE_v(Material)   materials;
	EE_v(Mesh)       meshes;
	EE_v(Node)       nodes;
	EE_v(Sampler)    samplers;
	EE_v(Scene)      scenes;
	EE_v(Skin)       skins;
	EE_v(Texture)    textures;

	// FLATTENED primitive scope (KHR_materials_variants). Primitives are nested
	// under meshes, so this vector is filled/consumed by a dedicated mesh-major/
	// primitive-minor loop in Pack/Unpack (NOT the generic per-array machinery).
	EE_t(Primitive)
	std::vector<Pair<Extensions::Primitive, Extras::Primitive>> primitives;

	EE_t(Document)
	Document document;

#undef EE_t
#undef EE_v
};


}





#endif // EXTENSIONSANDEXTRAS_H
