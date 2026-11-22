#include "kre_rintintin.h"
#include "fx/gltf_tables.h"

namespace KRE
{

using Schema::UnknownKeys;
using fx::gltf::kDefault;

static const Schema::Field k_eigenFields[] = {
	FX_FLOATS(RinTinTin::Eigen, rotation, 4, .required = true),
	FX_FLOATS(RinTinTin::Eigen, lambda, 3, .required = true),
};
static const Schema::Set k_eigenSet{ k_eigenFields, &kDefault<RinTinTin::Eigen>, "eigenDecomposition", UnknownKeys::Ignore };

static const Schema::Field k_transformFields[] = {
	FX_FLOATS(Transform, rotation, 4),
	FX_FLOATS(Transform, translation, 3),
	FX_FLOATS(Transform, scaling, 3),
};
static const Schema::Set k_transformSet{ k_transformFields, &kDefault<Transform>, "orientedBoundedBox", UnknownKeys::Ignore };

static const Schema::Field k_metricsFields[] = {
	FX_ROW(RinTinTin::Metrics, volume, Float, .required = true),
	FX_FLOATS(RinTinTin::Metrics, centroid, 3, .required = true),
	FX_FLOATS(RinTinTin::Metrics, secondMoment, 6, .required = true),
	FX_ROW(RinTinTin::Metrics, surfaceArea, Float),
	FX_FLOATS(RinTinTin::Metrics, min, 3),
	FX_FLOATS(RinTinTin::Metrics, max, 3),
};
static const Schema::Set k_metricsSet{ k_metricsFields, &kDefault<RinTinTin::Metrics>, "metrics", UnknownKeys::Ignore };

static const Schema::Field k_rinTinTinFields[] = {
	FX_LIST(RinTinTin, metrics, k_metricsSet),
	FX_LIST(RinTinTin, eigenDecompositions, k_eigenSet),
	FX_LIST(RinTinTin, orientedBoundedBoxes, k_transformSet),
};
const Schema::Set kRinTinTinSet{ k_rinTinTinFields, &kDefault<RinTinTin>, "KRE_rintintin", UnknownKeys::Ignore };

}
