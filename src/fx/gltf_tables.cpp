#include "gltf_tables.h"

namespace fx::gltf
{

using Schema::Kind;
using Schema::Set;
using Schema::UnknownKeys;

const Schema::Field kFloatValue{ .key = "", .kind = Kind::Float, .at = Schema::Self() };
const Schema::Field kInt32Value{ .key = "", .kind = Kind::Int32, .at = Schema::Self() };
const Schema::Field kUInt32Value{ .key = "", .kind = Kind::UInt32, .at = Schema::Self() };
const Schema::Field kStringValue{ .key = "", .kind = Kind::String, .at = Schema::Self() };
const Schema::Field kRawValue{ .key = "", .kind = Kind::Raw, .at = Schema::Self() };

const Schema::TextCodec kUri{
	[](std::string_view text, void* out)
	{
		auto decoded = detail::DecodeUriReference(text);
		if (decoded)
		{
			*static_cast<std::string*>(out) = std::move(*decoded);
		}
		return decoded.has_value();
	},
	[](void const* in, std::string& out)
	{
		out = *static_cast<std::string const*>(in);
	},
	"percent-encoded uri"
};

namespace
{

const char* const k_accessorTypeNames[] = { "SCALAR", "VEC2", "VEC3", "VEC4", "MAT2", "MAT3", "MAT4" };
const int32_t k_accessorTypeValues[] = { 1, 2, 3, 4, 5, 6, 7 };
const Schema::EnumWords k_accessorTypes{ k_accessorTypeNames, k_accessorTypeValues, 7 };

const char* const k_pathNames[] = { "translation", "rotation", "scale", "weights" };
const Schema::EnumWords k_paths{ k_pathNames, nullptr, 4 };

const char* const k_interpolationNames[] = { "LINEAR", "STEP", "CUBICSPLINE" };
const Schema::EnumWords k_interpolations{ k_interpolationNames, nullptr, 3 };

const char* const k_alphaModeNames[] = { "OPAQUE", "MASK", "BLEND" };
const Schema::EnumWords k_alphaModes{ k_alphaModeNames, nullptr, 3 };

// Camera::Type::None has no word, so a camera without a type cannot be written.
const char* const k_cameraTypeNames[] = { "orthographic", "perspective" };
const int32_t k_cameraTypeValues[] = { int32_t(Camera::Type::Orthographic), int32_t(Camera::Type::Perspective) };
const Schema::EnumWords k_cameraTypes{ k_cameraTypeNames, k_cameraTypeValues, 2 };

using Sparse = Accessor::Sparse;
const Schema::Field k_sparseIndicesFields[] = {
	FX_ROW(Sparse::Indices, bufferView, UInt32, .required = true),
	FX_ROW(Sparse::Indices, componentType, UInt16, .required = true),
	FX_ROW(Sparse::Indices, byteOffset, UInt32),
	FX_EXTENSIONS_AND_EXTRAS(Sparse::Indices),
};
const Set k_sparseIndicesSet{ k_sparseIndicesFields, &kDefault<Sparse::Indices>, "accessor.sparse.indices", UnknownKeys::Ignore };

const Schema::Field k_sparseValuesFields[] = {
	FX_ROW(Sparse::Values, bufferView, UInt32, .required = true),
	FX_ROW(Sparse::Values, byteOffset, UInt32),
	FX_EXTENSIONS_AND_EXTRAS(Sparse::Values),
};
const Set k_sparseValuesSet{ k_sparseValuesFields, &kDefault<Sparse::Values>, "accessor.sparse.values", UnknownKeys::Ignore };

const Schema::Field k_sparseFields[] = {
	FX_ROW(Sparse, count, Int32, .required = true),
	FX_STRUCT(Sparse, indices, k_sparseIndicesSet, .required = true),
	FX_STRUCT(Sparse, values, k_sparseValuesSet, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Sparse),
};
const Set k_sparseSet{ k_sparseFields, &kDefault<Sparse>, "accessor.sparse", UnknownKeys::Ignore, IsEmpty<Sparse> };

const Schema::Field k_accessorFields[] = {
	FX_ROW(Accessor, bufferView, Int32),
	FX_ROW(Accessor, byteOffset, UInt32),
	FX_ROW(Accessor, componentType, UInt16, .required = true),
	FX_ROW(Accessor, count, UInt32, .required = true),
	FX_VALUES(Accessor, max, kFloatValue),
	FX_VALUES(Accessor, min, kFloatValue),
	FX_ROW(Accessor, name, String),
	FX_ROW(Accessor, normalized, Bool),
	FX_STRUCT(Accessor, sparse, k_sparseSet),
	FX_ROW(Accessor, type, Enum, .required = true, .enums = &k_accessorTypes, .enum_size = 1),
	FX_EXTENSIONS_AND_EXTRAS(Accessor),
};

using Channel = Animation::Channel;
const Schema::Field k_targetFields[] = {
	FX_ROW(Channel::Target, node, Int32),
	FX_ROW(Channel::Target, path, Enum, .required = true, .enums = &k_paths),
	FX_EXTENSIONS_AND_EXTRAS(Channel::Target),
};
const Set k_targetSet{ k_targetFields, &kDefault<Channel::Target>, "animation.channel.target", UnknownKeys::Ignore };

const Schema::Field k_channelFields[] = {
	FX_ROW(Channel, sampler, Int32, .required = true),
	FX_STRUCT(Channel, target, k_targetSet, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Channel),
};
const Set k_channelSet{ k_channelFields, &kDefault<Channel>, "animation.channel", UnknownKeys::Ignore };

const Schema::Field k_animationSamplerFields[] = {
	FX_ROW(Animation::Sampler, input, Int32, .required = true),
	FX_ROW(Animation::Sampler, interpolation, Enum, .enums = &k_interpolations),
	FX_ROW(Animation::Sampler, output, Int32, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Animation::Sampler),
};
const Set k_animationSamplerSet{ k_animationSamplerFields, &kDefault<Animation::Sampler>, "animation.sampler", UnknownKeys::Ignore };

const Schema::Field k_animationFields[] = {
	FX_LIST(Animation, channels, k_channelSet, .required = true),
	FX_ROW(Animation, name, String),
	FX_LIST(Animation, samplers, k_animationSamplerSet, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Animation),
};
const Set k_animationSet{ k_animationFields, &kDefault<Animation>, "animation", UnknownKeys::Ignore };

const Schema::Field k_assetFields[] = {
	FX_ROW(Asset, copyright, String),
	FX_ROW(Asset, generator, String),
	FX_ROW(Asset, minVersion, String),
	FX_ROW(Asset, version, String, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Asset),
};

const Schema::Field k_bufferFields[] = {
	FX_ROW(Buffer, byteLength, UInt32, .required = true),
	FX_ROW(Buffer, name, String),
	FX_ROW(Buffer, uri, Text, .text = &kUri),
	FX_EXTENSIONS_AND_EXTRAS(Buffer),
};

const Schema::Field k_bufferViewFields[] = {
	FX_ROW(BufferView, buffer, Int32, .required = true),
	FX_ROW(BufferView, byteLength, UInt32, .required = true),
	FX_ROW(BufferView, byteOffset, UInt32),
	FX_ROW(BufferView, byteStride, UInt32),
	FX_ROW(BufferView, name, String),
	FX_ROW(BufferView, target, UInt16),
	FX_EXTENSIONS_AND_EXTRAS(BufferView),
};

// A camera's lens is a block named by its type: both rows address the Camera, so each can ask which
// lens it is. Only the chosen one is written, and the chosen one must be in the file.
template <Camera::Type Type>
bool IsOtherLens(void const* in)
{
	return static_cast<Camera const*>(in)->type != Type;
}

#define CAMERA_ROW(lens, T, m, ...) \
	{ .key = #m, .kind = Kind::Float, .at = Schema::Rows<Camera>::Member<&Camera::lens, &T::m>() __VA_OPT__(,) __VA_ARGS__ }
#define CAMERA_HOOK(lens, T, m) \
	{ .key = #m, .kind = Kind::Raw, \
	  .at = Schema::Rows<Camera>::Member<&Camera::lens, &T::extensionsAndExtras, &raw_extras::m>() }
const Schema::Field k_orthographicFields[] = {
	CAMERA_ROW(orthographic, Camera::Orthographic, xmag, .required = true),
	CAMERA_ROW(orthographic, Camera::Orthographic, ymag, .required = true),
	CAMERA_ROW(orthographic, Camera::Orthographic, zfar, .required = true),
	CAMERA_ROW(orthographic, Camera::Orthographic, znear, .required = true),
	CAMERA_HOOK(orthographic, Camera::Orthographic, extensions),
	CAMERA_HOOK(orthographic, Camera::Orthographic, extras),
};
const Set k_orthographicSet{ k_orthographicFields, &kDefault<Camera>, "camera.orthographic", UnknownKeys::Ignore,
	IsOtherLens<Camera::Type::Orthographic>,
	[](void* out, std::string&)
	{
		static_cast<Camera*>(out)->orthographic.present = true;
		return true;
	} };

const Schema::Field k_perspectiveFields[] = {
	CAMERA_ROW(perspective, Camera::Perspective, aspectRatio),
	CAMERA_ROW(perspective, Camera::Perspective, yfov, .required = true),
	CAMERA_ROW(perspective, Camera::Perspective, zfar),
	CAMERA_ROW(perspective, Camera::Perspective, znear, .required = true),
	CAMERA_HOOK(perspective, Camera::Perspective, extensions),
	CAMERA_HOOK(perspective, Camera::Perspective, extras),
};
const Set k_perspectiveSet{ k_perspectiveFields, &kDefault<Camera>, "camera.perspective", UnknownKeys::Ignore,
	IsOtherLens<Camera::Type::Perspective>,
	[](void* out, std::string&)
	{
		static_cast<Camera*>(out)->perspective.present = true;
		return true;
	} };
#undef CAMERA_ROW
#undef CAMERA_HOOK

const Schema::Field k_cameraFields[] = {
	FX_ROW(Camera, name, String),
	FX_ROW(Camera, type, Enum, .required = true, .enums = &k_cameraTypes),
	FX_GROUP("perspective", k_perspectiveSet),
	FX_GROUP("orthographic", k_orthographicSet),
	FX_EXTENSIONS_AND_EXTRAS(Camera),
};
const Set k_cameraSet{ k_cameraFields, &kDefault<Camera>, "camera", UnknownKeys::Ignore, nullptr,
	[](void* out, std::string& why)
	{
		auto const& camera = *static_cast<Camera const*>(out);
		bool const perspective = camera.type == Camera::Type::Perspective;
		why = perspective ? "a perspective camera has no 'perspective'" : "an orthographic camera has no 'orthographic'";
		return perspective ? camera.perspective.present : camera.orthographic.present;
	} };

const Schema::Field k_imageFields[] = {
	FX_ROW(Image, bufferView, Int32),
	FX_ROW(Image, mimeType, String),
	FX_ROW(Image, name, String),
	FX_ROW(Image, uri, Text, .text = &kUri),
	FX_EXTENSIONS_AND_EXTRAS(Image),
};

const Schema::Field k_materialTextureFields[] = {
	FX_ROW(Material::Texture, index, Int32, .required = true),
	FX_ROW(Material::Texture, texCoord, Int32),
	FX_EXTENSIONS_AND_EXTRAS(Material::Texture),
};

const Schema::Field k_normalTextureFields[] = {
	FX_ROW(Material::NormalTexture, index, Int32, .required = true),
	FX_ROW(Material::NormalTexture, texCoord, Int32),
	FX_ROW(Material::NormalTexture, scale, Float),
	FX_EXTENSIONS_AND_EXTRAS(Material::NormalTexture),
};

const Schema::Field k_occlusionTextureFields[] = {
	FX_ROW(Material::OcclusionTexture, index, Int32, .required = true),
	FX_ROW(Material::OcclusionTexture, texCoord, Int32),
	FX_ROW(Material::OcclusionTexture, strength, Float),
	FX_EXTENSIONS_AND_EXTRAS(Material::OcclusionTexture),
};
const Set k_occlusionTextureSet{ k_occlusionTextureFields, &kDefault<Material::OcclusionTexture>, "material.occlusionTexture",
	UnknownKeys::Ignore, IsEmpty<Material::OcclusionTexture> };

using Pbr = Material::PBRMetallicRoughness;
const Schema::Field k_pbrFields[] = {
	FX_FLOATS(Pbr, baseColorFactor, 4),
	FX_STRUCT(Pbr, baseColorTexture, kMaterialTextureSet),
	FX_ROW(Pbr, metallicFactor, Float),
	FX_STRUCT(Pbr, metallicRoughnessTexture, kMaterialTextureSet),
	FX_ROW(Pbr, roughnessFactor, Float),
	FX_EXTENSIONS_AND_EXTRAS(Pbr),
};
const Set k_pbrSet{ k_pbrFields, &kDefault<Pbr>, "material.pbrMetallicRoughness", UnknownKeys::Ignore, IsEmpty<Pbr> };

const Schema::Field k_materialFields[] = {
	FX_ROW(Material, alphaCutoff, Float),
	FX_ROW(Material, alphaMode, Enum, .enums = &k_alphaModes, .enum_size = 1),
	FX_ROW(Material, doubleSided, Bool),
	FX_STRUCT(Material, emissiveTexture, kMaterialTextureSet),
	FX_FLOATS(Material, emissiveFactor, 3),
	FX_ROW(Material, name, String),
	FX_STRUCT(Material, normalTexture, kMaterialNormalTextureSet),
	FX_STRUCT(Material, occlusionTexture, k_occlusionTextureSet),
	FX_STRUCT(Material, pbrMetallicRoughness, k_pbrSet),
	FX_EXTENSIONS_AND_EXTRAS(Material),
};

const Schema::Field k_attributes{ .key = "", .kind = Kind::Map, .at = Schema::Self(), .elem = &kUInt32Value,
	.container = Schema::MakeMapContainer<Attributes>() };

const Schema::Field k_primitiveFields[] = {
	FX_ROW(Primitive, attributes, Map, .required = true, .elem = &kUInt32Value, .container = Schema::MakeMapContainer<Attributes>()),
	FX_ROW(Primitive, indices, Int32),
	FX_ROW(Primitive, material, Int32),
	FX_ROW(Primitive, mode, UInt8),
	FX_VALUES(Primitive, targets, k_attributes),
	FX_EXTENSIONS_AND_EXTRAS(Primitive),
};
const Set k_primitiveSet{ k_primitiveFields, &kDefault<Primitive>, "mesh.primitive", UnknownKeys::Ignore };

const Schema::Field k_meshFields[] = {
	FX_ROW(Mesh, name, String),
	FX_LIST(Mesh, primitives, k_primitiveSet, .required = true),
	FX_VALUES(Mesh, weights, kFloatValue),
	FX_EXTENSIONS_AND_EXTRAS(Mesh),
};
const Set k_meshSet{ k_meshFields, &kDefault<Mesh>, "mesh", UnknownKeys::Ignore };

const Schema::Field k_nodeFields[] = {
	FX_ROW(Node, camera, Int32),
	FX_VALUES(Node, children, kInt32Value),
	FX_FLOATS(Node, matrix, 16),
	FX_ROW(Node, mesh, Int32),
	FX_ROW(Node, name, String),
	FX_FLOATS(Node, rotation, 4),
	FX_FLOATS(Node, scale, 3),
	FX_ROW(Node, skin, Int32),
	FX_FLOATS(Node, translation, 3),
	FX_VALUES(Node, weights, kFloatValue),
	FX_EXTENSIONS_AND_EXTRAS(Node),
};
const Set k_nodeSet{ k_nodeFields, &kDefault<Node>, "node", UnknownKeys::Ignore };

const Schema::Field k_samplerFields[] = {
	FX_ROW(Sampler, name, String),
	FX_ROW(Sampler, magFilter, UInt16),
	FX_ROW(Sampler, minFilter, UInt16),
	FX_ROW(Sampler, wrapS, UInt16),
	FX_ROW(Sampler, wrapT, UInt16),
	FX_EXTENSIONS_AND_EXTRAS(Sampler),
};

const Schema::Field k_sceneFields[] = {
	FX_ROW(Scene, name, String),
	FX_VALUES(Scene, nodes, kUInt32Value),
	FX_EXTENSIONS_AND_EXTRAS(Scene),
};
const Set k_sceneSet{ k_sceneFields, &kDefault<Scene>, "scene", UnknownKeys::Ignore };

const Schema::Field k_skinFields[] = {
	FX_ROW(Skin, inverseBindMatrices, Int32),
	FX_ROW(Skin, name, String),
	FX_ROW(Skin, skeleton, Int32),
	FX_VALUES(Skin, joints, kUInt32Value, .required = true),
	FX_EXTENSIONS_AND_EXTRAS(Skin),
};
const Set k_skinSet{ k_skinFields, &kDefault<Skin>, "skin", UnknownKeys::Ignore };

const Schema::Field k_textureFields[] = {
	FX_ROW(Texture, name, String),
	FX_ROW(Texture, sampler, Int32),
	FX_ROW(Texture, source, Int32),
#ifdef CHEETAH
	FX_ROW(Texture, texCoords, Int32),
#endif
	FX_EXTENSIONS_AND_EXTRAS(Texture),
};

const Schema::Field k_documentFields[] = {
	FX_LIST(Document, accessors, kAccessorSet),
	FX_LIST(Document, animations, k_animationSet),
	FX_STRUCT(Document, asset, kAssetSet, .required = true),
	FX_LIST(Document, buffers, kBufferSet),
	FX_LIST(Document, bufferViews, kBufferViewSet),
	FX_LIST(Document, cameras, k_cameraSet),
	FX_LIST(Document, images, kImageSet),
	FX_LIST(Document, materials, kMaterialSet),
	FX_LIST(Document, meshes, k_meshSet),
	FX_LIST(Document, nodes, k_nodeSet),
	FX_LIST(Document, samplers, kSamplerSet),
	FX_ROW(Document, scene, Int32),
	FX_LIST(Document, scenes, k_sceneSet),
	FX_LIST(Document, skins, k_skinSet),
	FX_LIST(Document, textures, kTextureSet),
	FX_VALUES(Document, extensionsUsed, kStringValue),
	FX_VALUES(Document, extensionsRequired, kStringValue),
	FX_EXTENSIONS_AND_EXTRAS(Document),
};

} // namespace

const Set kAccessorSet{ k_accessorFields, &kDefault<Accessor>, "accessor", UnknownKeys::Ignore };
const Set kAssetSet{ k_assetFields, &kDefault<Asset>, "asset", UnknownKeys::Ignore };
const Set kBufferSet{ k_bufferFields, &kDefault<Buffer>, "buffer", UnknownKeys::Ignore };
const Set kBufferViewSet{ k_bufferViewFields, &kDefault<BufferView>, "bufferView", UnknownKeys::Ignore };
const Set kImageSet{ k_imageFields, &kDefault<Image>, "image", UnknownKeys::Ignore };
const Set kSamplerSet{ k_samplerFields, &kDefault<Sampler>, "sampler", UnknownKeys::Ignore };
const Set kMaterialSet{ k_materialFields, &kDefault<Material>, "material", UnknownKeys::Ignore };
const Set kTextureSet{ k_textureFields, &kDefault<Texture>, "texture", UnknownKeys::Ignore };
const Set kMaterialTextureSet{ k_materialTextureFields, &kDefault<Material::Texture>, "texture reference",
	UnknownKeys::Ignore, IsEmpty<Material::Texture> };
const Set kMaterialNormalTextureSet{ k_normalTextureFields, &kDefault<Material::NormalTexture>, "normal texture reference",
	UnknownKeys::Ignore, IsEmpty<Material::NormalTexture> };
const Set kDocumentSet{ k_documentFields, &kDefault<Document>, "glTF document", UnknownKeys::Ignore };

} // namespace fx::gltf
