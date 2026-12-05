#include "khr_materials.h"
#include "fx/gltf_tables.h"

bool KHR::materials::pbrSpecularGlossiness::operator==(const pbrSpecularGlossiness & b) const
{
	return diffuseFactor             == b.diffuseFactor
		&& diffuseTexture            == b.diffuseTexture
		&& specularFactor            == b.specularFactor
		&& glossinessFactor          == b.glossinessFactor
		&& specularGlossinessTexture == b.specularGlossinessTexture;
}

bool KHR::materials::clearcoat::operator==(const clearcoat & b) const
{
	return clearcoatFactor             == b.clearcoatFactor
		&& clearcoatRoughnessFactor    == b.clearcoatRoughnessFactor
		&& clearcoatTexture            == b.clearcoatTexture
		&& clearcoatRoughnessTexture   == b.clearcoatRoughnessTexture
		&& clearcoatNormalTexture	   == b.clearcoatNormalTexture
		&& clearcoatNormalTexture.scale == b.clearcoatNormalTexture.scale;
}

bool KHR::materials::sheen::operator==(const sheen & b) const
{
	return sheenColorFactor         == b.sheenColorFactor
		&& sheenRoughnessFactor     == b.sheenRoughnessFactor
		&& sheenColorTexture        == b.sheenColorTexture
		&& sheenRoughnessTexture	== b.sheenRoughnessTexture;
}

bool KHR::materials::specular::operator==(const specular & b) const
{
	return factor          == b.factor
		&& colorFactor      == b.colorFactor
		&& texture          == b.texture
		&& colorTexture     == b.colorTexture;
}

bool KHR::Texture::Transform::operator==(const Transform & b) const
{
	return offset       == b.offset
		&& rotation     == b.rotation
		&& scale        == b.scale
		&& texCoord		== b.texCoord;
}

bool KHR::materials::anisotropy::operator==(const anisotropy & b) const
{
	return anisotropyStrength == b.anisotropyStrength
		&& anisotropyRotation == b.anisotropyRotation
		&& anisotropyTexture  == b.anisotropyTexture;
}

bool KHR::materials::iridescence::operator==(const iridescence & b) const
{
	return iridescenceFactor           == b.iridescenceFactor
		&& iridescenceIor              == b.iridescenceIor
		&& iridescenceThicknessMinimum == b.iridescenceThicknessMinimum
		&& iridescenceThicknessMaximum == b.iridescenceThicknessMaximum
		&& iridescenceTexture          == b.iridescenceTexture
		&& iridescenceThicknessTexture == b.iridescenceThicknessTexture;
}

bool KHR::materials::transmission::operator==(const transmission & b) const
{
	return transmissionFactor  == b.transmissionFactor
		&& transmissionTexture == b.transmissionTexture;
}

bool KHR::materials::volume::operator==(const volume & b) const
{
	return thicknessFactor     == b.thicknessFactor
		&& thicknessTexture    == b.thicknessTexture
		&& attenuationDistance == b.attenuationDistance
		&& attenuationColor    == b.attenuationColor;
}

bool KHR::materials::diffuse_transmission::operator==(const diffuse_transmission & b) const
{
	return diffuseTransmissionFactor       == b.diffuseTransmissionFactor
		&& diffuseTransmissionTexture      == b.diffuseTransmissionTexture
		&& diffuseTransmissionColorFactor  == b.diffuseTransmissionColorFactor
		&& diffuseTransmissionColorTexture == b.diffuseTransmissionColorTexture;
}

namespace KHR
{
namespace materials
{

using Schema::UnknownKeys;
using fx::gltf::IsEmpty;
using fx::gltf::MarkPresent;
using fx::gltf::kDefault;
using fx::gltf::kMaterialTextureSet;
using fx::gltf::kMaterialNormalTextureSet;

// Every one of these extensions is there when its object is, whatever the object holds: an
// all-default one is written as {}, never left out.
#define KHR_SET(T) \
	const Schema::Set T##Set{ k_##T##Fields, &kDefault<T>, "KHR_materials_" #T, UnknownKeys::Ignore, IsEmpty<T>, MarkPresent<T> }

const Schema::Set unlitSet{ {}, &kDefault<unlit>, "KHR_materials_unlit", UnknownKeys::Ignore, IsEmpty<unlit>, MarkPresent<unlit> };

static const Schema::Field k_pbrSpecularGlossinessFields[] = {
	FX_FLOATS(pbrSpecularGlossiness, diffuseFactor, 4),
	FX_STRUCT(pbrSpecularGlossiness, diffuseTexture, kMaterialTextureSet),
	FX_FLOATS(pbrSpecularGlossiness, specularFactor, 3, .write_default = true),
	FX_ROW(pbrSpecularGlossiness, glossinessFactor, Float),
	FX_STRUCT(pbrSpecularGlossiness, specularGlossinessTexture, kMaterialTextureSet),
};
KHR_SET(pbrSpecularGlossiness);

static const Schema::Field k_clearcoatFields[] = {
	FX_ROW(clearcoat, clearcoatFactor, Float),
	FX_ROW(clearcoat, clearcoatRoughnessFactor, Float),
	FX_STRUCT(clearcoat, clearcoatTexture, kMaterialTextureSet),
	FX_STRUCT(clearcoat, clearcoatRoughnessTexture, kMaterialTextureSet),
	FX_STRUCT(clearcoat, clearcoatNormalTexture, kMaterialNormalTextureSet),
};
KHR_SET(clearcoat);

static const Schema::Field k_sheenFields[] = {
	FX_FLOATS(sheen, sheenColorFactor, 3),
	FX_ROW(sheen, sheenRoughnessFactor, Float),
	FX_STRUCT(sheen, sheenColorTexture, kMaterialTextureSet),
	FX_STRUCT(sheen, sheenRoughnessTexture, kMaterialTextureSet),
};
KHR_SET(sheen);

// The members are not named for their keys.
#define SPECULAR_ROW(name, m, k) { .key = name, .kind = Schema::Kind::k, .at = Schema::Rows<specular>::Member<&specular::m>()
static const Schema::Field k_specularFields[] = {
	SPECULAR_ROW("specularFactor", factor, Float) },
	SPECULAR_ROW("specularColorFactor", colorFactor, Array), .count = 3, .elem = &fx::gltf::kFloatValue },
	SPECULAR_ROW("specularTexture", texture, Nested), .child = &kMaterialTextureSet },
	SPECULAR_ROW("specularColorTexture", colorTexture, Nested), .child = &kMaterialTextureSet },
};
#undef SPECULAR_ROW
KHR_SET(specular);

static const Schema::Field k_anisotropyFields[] = {
	FX_ROW(anisotropy, anisotropyStrength, Float),
	FX_ROW(anisotropy, anisotropyRotation, Float),
	FX_STRUCT(anisotropy, anisotropyTexture, kMaterialTextureSet),
};
KHR_SET(anisotropy);

static const Schema::Field k_iridescenceFields[] = {
	FX_ROW(iridescence, iridescenceFactor, Float),
	FX_ROW(iridescence, iridescenceIor, Float),
	FX_ROW(iridescence, iridescenceThicknessMinimum, Float),
	FX_ROW(iridescence, iridescenceThicknessMaximum, Float),
	FX_STRUCT(iridescence, iridescenceTexture, kMaterialTextureSet),
	FX_STRUCT(iridescence, iridescenceThicknessTexture, kMaterialTextureSet),
};
KHR_SET(iridescence);

static const Schema::Field k_transmissionFields[] = {
	FX_ROW(transmission, transmissionFactor, Float),
	FX_STRUCT(transmission, transmissionTexture, kMaterialTextureSet),
};
KHR_SET(transmission);

// An infinite attenuationDistance is the default, so it is left out rather than unwritable.
static const Schema::Field k_volumeFields[] = {
	FX_ROW(volume, thicknessFactor, Float),
	FX_STRUCT(volume, thicknessTexture, kMaterialTextureSet),
	FX_ROW(volume, attenuationDistance, Float),
	FX_FLOATS(volume, attenuationColor, 3),
};
KHR_SET(volume);

static const Schema::Field k_diffuse_transmissionFields[] = {
	FX_ROW(diffuse_transmission, diffuseTransmissionFactor, Float),
	FX_STRUCT(diffuse_transmission, diffuseTransmissionTexture, kMaterialTextureSet),
	FX_FLOATS(diffuse_transmission, diffuseTransmissionColorFactor, 3),
	FX_STRUCT(diffuse_transmission, diffuseTransmissionColorTexture, kMaterialTextureSet),
};
KHR_SET(diffuse_transmission);
#undef KHR_SET

}
}
