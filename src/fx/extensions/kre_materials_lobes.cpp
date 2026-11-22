#include "kre_materials_lobes.h"
#include "fx/gltf_tables.h"
#include <loguru/loguru.hpp>

namespace KRE { namespace materials {

//	The legacy texture slots stay out: they are read-only and never written back,
//	so two lobes that write the same JSON are equal.
bool sheen_lobe::operator==(sheen_lobe const& b) const
{
	return colorFactor == b.colorFactor && roughnessFactor == b.roughnessFactor;
}

using Schema::Kind;
using fx::gltf::IsEmpty;
using fx::gltf::kDefault;
using fx::gltf::kMaterialTextureSet;

//	The wire format of this extension changed with no version key to hang a check on, so a
//	`.lf_glb` cooked before the change reads to black, which the loader takes as "no sheen". Both
//	tables warn about the keys they do not know, so the read says what it is dropping: "tint" and
//	"level" here, "subsurface" below (the loader reads KHR_materials_diffuse_transmission and _volume
//	natively now). Recooking the asset is the cure; KreAssetMigration gates it.
static const Schema::Field k_sheenFields[] = {
	FX_FLOATS(sheen_lobe, colorFactor, 3),
	FX_ROW(sheen_lobe, roughnessFactor, Float),
	{ .key = "colorTexture", .kind = Kind::Nested,
	  .at = fx::gltf::ReadOnly<sheen_lobe, &sheen_lobe::legacyColorTexture>(), .child = &kMaterialTextureSet },
	{ .key = "roughnessTexture", .kind = Kind::Nested,
	  .at = fx::gltf::ReadOnly<sheen_lobe, &sheen_lobe::legacyRoughnessTexture>(), .child = &kMaterialTextureSet },
};
static const Schema::Set k_sheenSet{ k_sheenFields, &kDefault<sheen_lobe>, "KRE_materials_lobes.sheen",
	Schema::UnknownKeys::Warn, IsEmpty<sheen_lobe>,
	[](void* out, std::string& why)
	{
		auto const& lobe = *static_cast<sheen_lobe const*>(out);
		if(!lobe.legacyColorTexture.empty() || !lobe.legacyRoughnessTexture.empty())
		{
			LOG_F(WARNING, "KRE_materials_lobes: cooked asset carries a retired sheen texture; this loader reads sheen as "
			               "colorFactor/roughnessFactor only. Recook the .lf_glb (Engine --cook <source> --force)");
		}
		return fx::gltf::MarkPresent<sheen_lobe>(out, why);
	} };

static const Schema::Field k_lobesFields[] = {
	FX_STRUCT(lobes, sheen, k_sheenSet),
};
const Schema::Set lobesSet{ k_lobesFields, &kDefault<lobes>, "KRE_materials_lobes", Schema::UnknownKeys::Warn,
	IsEmpty<lobes> };

}}
