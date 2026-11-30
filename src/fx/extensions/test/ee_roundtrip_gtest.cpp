#include <gtest/gtest.h>
#include "fx/test/ee_gtest.h"
#include "Schema/schema_raw_gtest.h"
#include <fx/gltf.h>
#include <fx/extensions/extensionsandextras.h>
#include <limits>
#include <string>

#include <sstream>

static std::string FixturePath(const char* name)
{
    return std::string(GLTF_EXTENSION_FIXTURES_ROOT) + "/" + name;
}

// Shared helpers — used by EVERY later test.
static fx::gltf::Document LoadFixture(const char* name)
{
    load_record record;
    auto doc = fx::gltf::LoadFromText(FixturePath(name), record);
    EXPECT_TRUE(doc.has_value()) << FormatLoadRecord(record);
    return doc ? std::move(*doc) : fx::gltf::Document();
}

// True serialize round-trip through text, entirely in memory (ostream Save +
// istream LoadFromText, both exist in the fork). rootPath "" = no external files.
static fx::gltf::Document SaveReloadText(fx::gltf::Document const& doc)
{
    std::ostringstream out;
    auto err = fx::gltf::Save(doc, out, fx::gltf::document_root::Directory(""), /*useBinaryFormat*/ false);
    EXPECT_FALSE(err.has_value()) << "Save failed";
    std::istringstream in(out.str());
    load_record record;
    auto reloaded = fx::gltf::LoadFromText(in, std::nullopt, record);
    EXPECT_TRUE(reloaded.has_value()) << FormatLoadRecord(record);
    return reloaded ? std::move(*reloaded) : fx::gltf::Document();
}

TEST(EeRoundTrip, MinimalFixtureLoads)
{
    fx::gltf::Document doc = LoadFixture("minimal.gltf");
    ASSERT_EQ(doc.nodes.size(), 1u);
    EXPECT_EQ(doc.nodes[0].name, "root");

    fx::ExtensionsAndExtras ee;
    fx::Unpack(ee, doc);
    fx::Pack(ee, doc);
    fx::gltf::Document rt = SaveReloadText(doc);   // exercise the real serialize path
    EXPECT_EQ(rt.nodes.size(), 1u);
}

TEST(EeRoundTrip, MaterialScalarsAndVisibility)
{
    fx::gltf::Document doc = LoadFixture("mat_scalars.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);
    ASSERT_EQ(ee.materials.size(), 1u);
    EXPECT_FLOAT_EQ(ee.materials[0].extensions.emissiveStrength, 4.0f);
    EXPECT_FLOAT_EQ(ee.materials[0].extensions.ior, 1.4f);
    ASSERT_EQ(ee.nodes.size(), 1u);
    EXPECT_FALSE(ee.nodes[0].extensions.visible);
    // repack → the blob keeps the values
    fx::Pack(ee, doc);
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.materials[0].extensionsAndExtras.extensions, "/KHR_materials_emissive_strength/emissiveStrength")), 4.0f);
    EXPECT_EQ(SchemaRaw::Text(doc.nodes[0].extensionsAndExtras.extensions, "/KHR_node_visibility/visible"), "false");
}

TEST(EeRoundTrip, MaterialSpecularTextures)
{
    fx::gltf::Document doc = LoadFixture("specular.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);
    ASSERT_EQ(ee.materials.size(), 1u);

    auto& sp = ee.materials[0].extensions.specular;
    EXPECT_FALSE(sp.empty());
    EXPECT_FLOAT_EQ(sp.factor, 0.5f);
    EXPECT_FLOAT_EQ(sp.colorFactor[0], 0.1f);
    EXPECT_FLOAT_EQ(sp.colorFactor[1], 0.2f);
    EXPECT_FLOAT_EQ(sp.colorFactor[2], 0.3f);
    EXPECT_EQ(sp.texture.index, 0);
    EXPECT_EQ(sp.colorTexture.index, 1);

    // repack → the blob keeps the values
    fx::Pack(ee, doc);
    ASSERT_TRUE(SchemaRaw::At(doc.materials[0].extensionsAndExtras.extensions, "/KHR_materials_specular"));
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.materials[0].extensionsAndExtras.extensions, "/KHR_materials_specular/specularFactor")), 0.5f);
    EXPECT_EQ(SchemaRaw::Number(doc.materials[0].extensionsAndExtras.extensions, "/KHR_materials_specular/specularTexture/index"), 0);
    EXPECT_EQ(SchemaRaw::Number(doc.materials[0].extensionsAndExtras.extensions, "/KHR_materials_specular/specularColorTexture/index"), 1);
}

TEST(EeRoundTrip, NodeGpuInstancingAccessor)
{
    fx::gltf::Document doc = LoadFixture("instancing.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);
    ASSERT_EQ(ee.nodes.size(), 1u);
    EXPECT_EQ(ee.nodes[0].extensions.gpuInstancing.attributes["TRANSLATION"], 0);

    // repack → the blob keeps the values
    fx::Pack(ee, doc);
    ASSERT_TRUE(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extensions, "/EXT_mesh_gpu_instancing"));
    EXPECT_EQ(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extensions, "/EXT_mesh_gpu_instancing/attributes/TRANSLATION"), 0);
}

TEST(EeRoundTrip, DocLevelLightsAndNodeLightIndex)
{
    fx::gltf::Document doc = LoadFixture("lights_punctual.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);

    ASSERT_EQ(ee.document.extensions.punctualLights.size(), 2u);

    auto const& point = ee.document.extensions.punctualLights[0];
    EXPECT_EQ(point.type, "point");
    EXPECT_FALSE(point.isSpot);
    EXPECT_FLOAT_EQ(point.color[0], 1.0f);
    EXPECT_FLOAT_EQ(point.color[1], 0.5f);
    EXPECT_FLOAT_EQ(point.color[2], 0.25f);
    EXPECT_FLOAT_EQ(point.intensity, 10.0f);
    EXPECT_EQ(point.name, "PointLight");

    auto const& spot = ee.document.extensions.punctualLights[1];
    EXPECT_EQ(spot.type, "spot");
    EXPECT_TRUE(spot.isSpot);
    EXPECT_FLOAT_EQ(spot.intensity, 5.0f);
    EXPECT_FLOAT_EQ(spot.spotInner, 0.1f);
    EXPECT_FLOAT_EQ(spot.spotOuter, 0.5f);

    ASSERT_EQ(ee.nodes.size(), 2u);
    EXPECT_EQ(ee.nodes[0].extensions.lightIndex, 0);
    EXPECT_EQ(ee.nodes[1].extensions.lightIndex, 1);

    // repack → the blob keeps the values
    fx::Pack(ee, doc);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/KHR_lights_punctual/lights")), 2u);
    EXPECT_STREQ(yyjson_mut_get_str(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/KHR_lights_punctual/lights/0/type")), "point");
    EXPECT_EQ(float(SchemaRaw::Number(doc.extensionsAndExtras.extensions, "/KHR_lights_punctual/lights/1/spot/innerConeAngle")), 0.1f);

    EXPECT_EQ(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extensions, "/KHR_lights_punctual/light"), 0);
    EXPECT_EQ(SchemaRaw::Number(doc.nodes[1].extensionsAndExtras.extensions, "/KHR_lights_punctual/light"), 1);
}

TEST(EeRoundTrip, MaterialsVariants)
{
    fx::gltf::Document doc = LoadFixture("variants.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);

    // Doc-level variant names (index-stable, never GC-compacted).
    ASSERT_EQ(ee.document.extensions.variantNames.size(), 2u);
    EXPECT_EQ(ee.document.extensions.variantNames[0], "wet");
    EXPECT_EQ(ee.document.extensions.variantNames[1], "dry");

    // The one mesh primitive flattens to index 0 (mesh-major/primitive-minor).
    ASSERT_EQ(ee.primitives.size(), 1u);
    auto& vm = ee.primitives[0].extensions.variantMappings;
    ASSERT_EQ(vm.size(), 2u);
    EXPECT_EQ(vm[0].material, 0);
    ASSERT_EQ(vm[0].variants.size(), 1u);
    EXPECT_EQ(vm[0].variants[0], 0);
    EXPECT_EQ(vm[1].material, 1);
    ASSERT_EQ(vm[1].variants.size(), 1u);
    EXPECT_EQ(vm[1].variants[0], 1);

    // repack → the blobs keep the values
    fx::Pack(ee, doc);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/KHR_materials_variants/variants")), 2u);
    EXPECT_STREQ(yyjson_mut_get_str(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/KHR_materials_variants/variants/0/name")), "wet");
    EXPECT_STREQ(yyjson_mut_get_str(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/KHR_materials_variants/variants/1/name")), "dry");

    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.meshes[0].primitives[0].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings")), 2u);
    EXPECT_EQ(SchemaRaw::Number(doc.meshes[0].primitives[0].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings/1/material"), 1);
    EXPECT_EQ(SchemaRaw::Number(doc.meshes[0].primitives[0].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings/1/variants/0"), 1);

    // Re-Unpack the just-Packed doc to prove the flatten invariant is a true
    // round-trip (Pack and Unpack traverse mesh-major/primitive-minor identically).
    fx::ExtensionsAndExtras ee2; fx::Unpack(ee2, doc);
    ASSERT_EQ(ee2.document.extensions.variantNames.size(), 2u);
    ASSERT_EQ(ee2.primitives.size(), 1u);
    ASSERT_EQ(ee2.primitives[0].extensions.variantMappings.size(), 2u);
    EXPECT_EQ(ee2.primitives[0].extensions.variantMappings[1].material, 1);
}

// variants_multiprim.gltf — retires the m2 coverage gap. The earlier
// MaterialsVariants test had a single mesh / single primitive, so the ee
// mesh-major/primitive-minor flatten counter only ever ran at index 0. Here two
// meshes span three primitives: mesh0 has [p0 (no variants), p1 (variants)] and
// mesh1 has [p0 (variants)]. So variant mappings land at FLATTEN INDICES 1 and 2
// (counter > 0), proving the flatten traversal — and its Pack/Unpack round-trip
// invariant — holds past the first primitive of the first mesh.
TEST(EeRoundTrip, MaterialsVariantsMultiPrimitiveFlatten)
{
    fx::gltf::Document doc = LoadFixture("variants_multiprim.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);

    // All three primitives flatten (mesh-major/primitive-minor): 0,1,2.
    ASSERT_EQ(ee.primitives.size(), 3u);
    // Flatten index 0 = mesh0.p0 — no variants.
    EXPECT_TRUE(ee.primitives[0].extensions.variantMappings.empty());
    // Flatten index 1 = mesh0.p1 — variants at counter > 0.
    ASSERT_EQ(ee.primitives[1].extensions.variantMappings.size(), 1u);
    EXPECT_EQ(ee.primitives[1].extensions.variantMappings[0].material, 1);
    ASSERT_EQ(ee.primitives[1].extensions.variantMappings[0].variants.size(), 1u);
    EXPECT_EQ(ee.primitives[1].extensions.variantMappings[0].variants[0], 0);
    // Flatten index 2 = mesh1.p0 — variants at counter > 0 (second mesh).
    ASSERT_EQ(ee.primitives[2].extensions.variantMappings.size(), 1u);
    EXPECT_EQ(ee.primitives[2].extensions.variantMappings[0].material, 2);
    EXPECT_EQ(ee.primitives[2].extensions.variantMappings[0].variants[0], 1);

    // Pack rebuilds the identical traversal — each mapping lands back on the same
    // primitive (index N denotes the same primitive on both sides).
    fx::Pack(ee, doc);
    EXPECT_TRUE(doc.meshes[0].primitives[0].extensionsAndExtras.extensions.empty())
        << "no-variant primitive gained a variants blob — flatten misaligned";
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.meshes[0].primitives[1].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings")), 1u);
    EXPECT_EQ(SchemaRaw::Number(doc.meshes[0].primitives[1].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings/0/material"), 1);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.meshes[1].primitives[0].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings")), 1u);
    EXPECT_EQ(SchemaRaw::Number(doc.meshes[1].primitives[0].extensionsAndExtras.extensions, "/KHR_materials_variants/mappings/0/material"), 2);

    // Re-Unpack proves the round-trip is stable at counter > 0.
    fx::ExtensionsAndExtras ee2; fx::Unpack(ee2, doc);
    ASSERT_EQ(ee2.primitives.size(), 3u);
    EXPECT_TRUE(ee2.primitives[0].extensions.variantMappings.empty());
    ASSERT_EQ(ee2.primitives[1].extensions.variantMappings.size(), 1u);
    EXPECT_EQ(ee2.primitives[1].extensions.variantMappings[0].material, 1);
    ASSERT_EQ(ee2.primitives[2].extensions.variantMappings.size(), 1u);
    EXPECT_EQ(ee2.primitives[2].extensions.variantMappings[0].material, 2);
}

// msft_lod.gltf: node 0 ("lod0") carries MSFT_lod.ids=[1] (extension scope) and
// extras.MSFT_screencoverage=[0.5,0.01]; node 1 ("lod1") is the standalone lower
// LOD. Round-trips the typed ee fields and asserts the re-packed JSON blob.
TEST(EeRoundTrip, NodeMsftLodIdsAndScreencoverage)
{
    fx::gltf::Document doc = LoadFixture("msft_lod.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);
    ASSERT_EQ(ee.nodes.size(), 2u);

    ASSERT_EQ(ee.nodes[0].extensions.msftLodIds.size(), 1u);
    EXPECT_EQ(ee.nodes[0].extensions.msftLodIds[0], 1);

    ASSERT_EQ(ee.nodes[0].extras.msftScreencoverage.size(), 2u);
    EXPECT_FLOAT_EQ(ee.nodes[0].extras.msftScreencoverage[0], 0.5f);
    EXPECT_FLOAT_EQ(ee.nodes[0].extras.msftScreencoverage[1], 0.01f);

    // Repack → the blob keeps both the extension ids and the extras coverage.
    fx::Pack(ee, doc);
    ASSERT_TRUE(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extensions, "/MSFT_lod"));
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extensions, "/MSFT_lod/ids")), 1u);
    EXPECT_EQ(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extensions, "/MSFT_lod/ids/0"), 1);
    ASSERT_TRUE(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extras, "/MSFT_screencoverage"));
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extras, "/MSFT_screencoverage/0")), 0.5f);
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extras, "/MSFT_screencoverage/1")), 0.01f);

    // Re-Unpack the just-Packed doc — proves a true typed round-trip.
    fx::ExtensionsAndExtras ee2; fx::Unpack(ee2, doc);
    ASSERT_EQ(ee2.nodes.size(), 2u);
    ASSERT_EQ(ee2.nodes[0].extensions.msftLodIds.size(), 1u);
    EXPECT_EQ(ee2.nodes[0].extensions.msftLodIds[0], 1);
    ASSERT_EQ(ee2.nodes[0].extras.msftScreencoverage.size(), 2u);
    EXPECT_FLOAT_EQ(ee2.nodes[0].extras.msftScreencoverage[1], 0.01f);
}

// msft_lod_mesh.gltf: mesh 0 carries MSFT_lod.ids=[1] + extras coverage. This
// fixture is mesh-bearing/buffer-less, so it uses the ee Unpack->Pack->re-Unpack
// path (NOT SaveReloadText, which throws on such fixtures).
TEST(EeRoundTrip, MeshMsftLodIdsAndScreencoverage)
{
    fx::gltf::Document doc = LoadFixture("msft_lod_mesh.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);
    ASSERT_EQ(ee.meshes.size(), 2u);

    ASSERT_EQ(ee.meshes[0].extensions.msftLodIds.size(), 1u);
    EXPECT_EQ(ee.meshes[0].extensions.msftLodIds[0], 1);
    ASSERT_EQ(ee.meshes[0].extras.msftScreencoverage.size(), 2u);
    EXPECT_FLOAT_EQ(ee.meshes[0].extras.msftScreencoverage[0], 0.8f);
    EXPECT_FLOAT_EQ(ee.meshes[0].extras.msftScreencoverage[1], 0.02f);

    // Repack → blob keeps the values.
    fx::Pack(ee, doc);
    ASSERT_TRUE(SchemaRaw::At(doc.meshes[0].extensionsAndExtras.extensions, "/MSFT_lod"));
    EXPECT_EQ(SchemaRaw::Number(doc.meshes[0].extensionsAndExtras.extensions, "/MSFT_lod/ids/0"), 1);
    ASSERT_TRUE(SchemaRaw::At(doc.meshes[0].extensionsAndExtras.extras, "/MSFT_screencoverage"));
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.meshes[0].extensionsAndExtras.extras, "/MSFT_screencoverage/0")), 0.8f);

    // Re-Unpack the just-Packed doc — true typed round-trip.
    fx::ExtensionsAndExtras ee2; fx::Unpack(ee2, doc);
    ASSERT_EQ(ee2.meshes.size(), 2u);
    ASSERT_EQ(ee2.meshes[0].extensions.msftLodIds.size(), 1u);
    EXPECT_EQ(ee2.meshes[0].extensions.msftLodIds[0], 1);
    ASSERT_EQ(ee2.meshes[0].extras.msftScreencoverage.size(), 2u);
    EXPECT_FLOAT_EQ(ee2.meshes[0].extras.msftScreencoverage[0], 0.8f);
}

// ibl.gltf: doc-level EXT_lights_image_based.lights (1 entry: 2 mips x 6 faces
// of specularImages, 9 SH irradianceCoefficients, rotation/intensity/
// specularImageSize) + scene EXT_lights_image_based.light index. Exercises the
// promoted Extensions::Scene struct and the nested-array (de)serialization.
TEST(EeRoundTrip, DocLevelIblLightAndSceneIndex)
{
    fx::gltf::Document doc = LoadFixture("ibl.gltf");
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc);

    // Doc-level IBL light — never GC-compacted, one entry.
    ASSERT_EQ(ee.document.extensions.iblLights.size(), 1u);
    auto const& L = ee.document.extensions.iblLights[0];
    EXPECT_EQ(L.name, "env0");
    EXPECT_FLOAT_EQ(L.rotation[0], 0.0f);
    EXPECT_FLOAT_EQ(L.rotation[3], 1.0f);
    EXPECT_FLOAT_EQ(L.intensity, 2.0f);
    EXPECT_EQ(L.specularImageSize, 256);

    // 9 SH coefficient triples, exact values.
    for(int i = 0; i < 9; ++i)
    {
        EXPECT_FLOAT_EQ(L.irradianceCoefficients[i][0], (i + 1) * 0.10f);
        EXPECT_FLOAT_EQ(L.irradianceCoefficients[i][1], (i + 1) * 0.10f + 0.01f);
        EXPECT_FLOAT_EQ(L.irradianceCoefficients[i][2], (i + 1) * 0.10f + 0.02f);
    }

    // Nested specularImages: 2 mips x 6 faces.
    ASSERT_EQ(L.specularImages.size(), 2u);
    ASSERT_EQ(L.specularImages[0].size(), 6u);
    ASSERT_EQ(L.specularImages[1].size(), 6u);
    for(int f = 0; f < 6; ++f)
    {
        EXPECT_EQ(L.specularImages[0][f], f);
        EXPECT_EQ(L.specularImages[1][f], 6 + f);
    }

    // Scene index (promoted Extensions::Scene).
    ASSERT_EQ(ee.scenes.size(), 1u);
    EXPECT_EQ(ee.scenes[0].extensions.iblLightIndex, 0);

    // Repack → the blob keeps the nested values.
    fx::Pack(ee, doc);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights")), 1u);
    EXPECT_EQ(SchemaRaw::Number(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/specularImageSize"), 256);
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/intensity")), 2.0f);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/specularImages")), 2u);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/specularImages/1")), 6u);
    EXPECT_EQ(SchemaRaw::Number(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/specularImages/1/5"), 11);
    ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/irradianceCoefficients")), 9u);
    EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.extensionsAndExtras.extensions, "/EXT_lights_image_based/lights/0/irradianceCoefficients/8/2")), 0.92f);
    EXPECT_EQ(SchemaRaw::Number(doc.scenes[0].extensionsAndExtras.extensions, "/EXT_lights_image_based/light"), 0);

    // Re-Unpack the just-Packed doc — proves a true typed round-trip.
    fx::ExtensionsAndExtras ee2; fx::Unpack(ee2, doc);
    ASSERT_EQ(ee2.document.extensions.iblLights.size(), 1u);
    auto const& L2 = ee2.document.extensions.iblLights[0];
    ASSERT_EQ(L2.specularImages.size(), 2u);
    EXPECT_EQ(L2.specularImages[1][5], 11);
    EXPECT_EQ(L2.specularImageSize, 256);
    EXPECT_FLOAT_EQ(L2.irradianceCoefficients[4][1], 0.51f);
    ASSERT_EQ(ee2.scenes.size(), 1u);
    EXPECT_EQ(ee2.scenes[0].extensions.iblLightIndex, 0);
}

// anim_pointer.gltf: an animation channel whose target carries
// KHR_animation_pointer.pointer = "/materials/0/emissiveFactor" (task 10). The
// pointer lives on channel.target.extensions — outside the ee-macro reach — and
// the fork preserves target.extensionsAndExtras verbatim on Load/Save, so the
// string must survive a full round-trip with NO typed accessor and NO new
// (de)serialization code. Fixture is buffer-less but NOT mesh-bearing, so
// SaveReloadText is safe here.
TEST(EeRoundTrip, AnimationPointerTargetString)
{
    fx::gltf::Document doc = LoadFixture("anim_pointer.gltf");
    ASSERT_EQ(doc.animations.size(), 1u);
    ASSERT_EQ(doc.animations[0].channels.size(), 1u);

    auto ReadPointer = [](fx::gltf::Document const& d) -> std::string {
        return SchemaRaw::Text(d.animations[0].channels[0].target.extensionsAndExtras.extensions, "/KHR_animation_pointer/pointer");
    };

    // Load preserves the target-scope blob.
    EXPECT_EQ(ReadPointer(doc), "\"/materials/0/emissiveFactor\"");

    // ee Unpack->Pack leaves the bespoke target scope untouched (buffer-less safe).
    fx::ExtensionsAndExtras ee; fx::Unpack(ee, doc); fx::Pack(ee, doc);
    EXPECT_EQ(ReadPointer(doc), "\"/materials/0/emissiveFactor\"");

    // Full serialize round-trip through text also preserves it (fixture is not
    // mesh-bearing, so SaveReloadText saves and reloads it).
    fx::gltf::Document rt = SaveReloadText(doc);
    EXPECT_EQ(ReadPointer(rt), "\"/materials/0/emissiveFactor\"");
}

//	The names we register as familiar and the names we actually write were
//	allowed to drift apart once already (LF_compression vs LF_Compression), so
//	an unrecognized-extension warning fired on files we authored ourselves.
//	This walks the registered list and asserts every in-house name round-trips.
TEST(ExtensionNames, EveryInHouseNameIsWrittenAndRecognized)
{
	static char const* kInHouse[] = {
		"KRE_animRoot", "KRE_root_motion", "KRE_rintintin",
		"KRE_texture_dds",
	};

	for(auto const* name : kInHouse)
		EXPECT_TRUE(fx::IsFamiliarExtension(name)) << name;

	//	NOT in-house and NOT retired: a third-party standard we read and write on
	//	purpose. It was collateral damage of the rename -- our extension used to
	//	live in msft_texture_dds.cpp, so renaming the file moved the parsed key and
	//	this list filed the standard name with our own dead spellings. A texture
	//	using none of our additions is written under this name precisely so a stock
	//	viewer can open the asset.
	EXPECT_TRUE(fx::IsFamiliarExtension("MSFT_texture_dds"));

	//	The old spellings must be gone, not merely superseded: a tolerated read
	//	is exactly what this branch removed. The KRE_ spellings here were live
	//	names in this same codebase, so a re-added allow-list entry is the
	//	likeliest way they come back.
	static char const* kRetired[] = {
		"LF_animRoot", "LF_root_motion", "LF_RINTINTIN", "LF_colliders",
		"LF_compression", "LF_Compression", "LF_alternate",
		//	LZ4_texture_dds was OURS and stays retired; MSFT_texture_dds is not
		//	ours to retire and is asserted familiar above.
		"LF_swizzle", "LF_Swizzle", "LZ4_texture_dds",
		"KRE_texture_dds_lz4",
		"KRE_colliders", "KRE_compression", "KRE_alternate", "KRE_swizzle",
	};

	for(auto const* name : kRetired)
		EXPECT_FALSE(fx::IsFamiliarExtension(name)) << name;
}

//	The allow-list test above cannot catch a table's key drifting from the allow-list (that is exactly the bug class this
//	rename existed to fix — LF_compression vs LF_Compression). This test goes
//	through the real Pack()/Unpack() path instead: it sets each field via its
//	typed struct, inspects the ACTUAL emitted JSON key, and round-trips it
//	back through Unpack(), so a wrong or stale string literal in either
//	direction shows up here. KRE_animRoot has no typed field anywhere in
//	ExtensionsAndExtras, so there is nothing to round-trip for it; the
//	allow-list test above remains its only coverage.
TEST(EeRoundTrip, InHouseExtensionWireNamesRoundTrip)
{
	fx::gltf::Document doc;
	doc.animations.resize(1);
	doc.textures.resize(1);
	doc.images.resize(1);
	doc.nodes.resize(4);

	fx::ExtensionsAndExtras ee;
	ee.animations.resize(1);
	ee.textures.resize(1);
	ee.nodes.resize(4);

	// KRE_root_motion
	ee.animations[0].extensions.rootMotion.attach_node      = 3;
	ee.animations[0].extensions.rootMotion.translation_mask = 0b101;

	// KRE_texture_dds — non-identity swizzle, so default omission
	// doesn't skip it.
	ee.textures[0].extensions.dds.source  = 0;
	ee.textures[0].extensions.dds.swizzle = Rhi::swizzle{
		Rhi::SwizzleChannel::Green, Rhi::SwizzleChannel::Red,
		Rhi::SwizzleChannel::Blue, Rhi::SwizzleChannel::Alpha };

	// KRE_rintintin
	KRE::RinTinTin::Metrics metrics{};
	metrics.volume = 42.5f;
	ee.nodes[0].extensions.rintintin.metrics.push_back(metrics);

	fx::Pack(ee, doc);

	// --- Assert the REAL emitted JSON keys, not the allow-list. ---
	ASSERT_TRUE(SchemaRaw::At(doc.animations[0].extensionsAndExtras.extensions, "/KRE_root_motion")) << SchemaRaw::Text(doc.animations[0].extensionsAndExtras.extensions);
	EXPECT_EQ(SchemaRaw::Number(doc.animations[0].extensionsAndExtras.extensions, "/KRE_root_motion/attach_node"), 3);

	ASSERT_TRUE(SchemaRaw::At(doc.textures[0].extensionsAndExtras.extensions, "/KRE_texture_dds")) << SchemaRaw::Text(doc.textures[0].extensionsAndExtras.extensions);
	EXPECT_STREQ(yyjson_mut_get_str(SchemaRaw::At(doc.textures[0].extensionsAndExtras.extensions, "/KRE_texture_dds/swizzle")), "grba");

	ASSERT_TRUE(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extensions, "/KRE_rintintin")) << SchemaRaw::Text(doc.nodes[0].extensionsAndExtras.extensions);
	ASSERT_EQ(yyjson_mut_arr_size(SchemaRaw::At(doc.nodes[0].extensionsAndExtras.extensions, "/KRE_rintintin/metrics")), 1u);
	EXPECT_FLOAT_EQ(float(SchemaRaw::Number(doc.nodes[0].extensionsAndExtras.extensions, "/KRE_rintintin/metrics/0/volume")), 42.5f);

	// --- Unpack back into a fresh ee and check the values survive. ---
	fx::ExtensionsAndExtras ee2;
	fx::Unpack(ee2, doc);

	ASSERT_EQ(ee2.animations.size(), 1u);
	EXPECT_EQ(ee2.animations[0].extensions.rootMotion.attach_node, 3);
	EXPECT_EQ(ee2.animations[0].extensions.rootMotion.translation_mask, 0b101);

	ASSERT_EQ(ee2.textures.size(), 1u);
	ASSERT_TRUE(ee2.textures[0].extensions.dds.swizzle.has_value());
	EXPECT_EQ(ee2.textures[0].extensions.dds.swizzle->red, Rhi::SwizzleChannel::Green);
	EXPECT_EQ(ee2.textures[0].extensions.dds.swizzle->green, Rhi::SwizzleChannel::Red);
	EXPECT_EQ(ee2.textures[0].extensions.dds.swizzle->blue, Rhi::SwizzleChannel::Blue);
	EXPECT_EQ(ee2.textures[0].extensions.dds.swizzle->alpha, Rhi::SwizzleChannel::Alpha);

	ASSERT_EQ(ee2.nodes.size(), 4u);
	ASSERT_EQ(ee2.nodes[0].extensions.rintintin.metrics.size(), 1u);
	EXPECT_FLOAT_EQ(ee2.nodes[0].extensions.rintintin.metrics[0].volume, 42.5f);
}

//	An explicitly authored IDENTITY mask is not the same asset as one with no mask:
//	on a BC5 it says "do not apply the loader's two-channel remap", where absence
//	says "do". Default omission would drop it and silently turn the first
//	into the second, so presence has to survive the wire on its own.
TEST(EeRoundTrip, ExplicitIdentitySwizzleSurvivesTheWire)
{
	fx::gltf::Document doc;
	doc.images.resize(1);
	doc.textures.resize(2);

	fx::ExtensionsAndExtras ee;
	ee.textures.resize(2);

	//	texture 0 authored identity; texture 1 authored nothing at all.
	ee.textures[0].extensions.dds.source  = 0;
	ee.textures[0].extensions.dds.swizzle = Rhi::swizzle{};
	ee.textures[1].extensions.dds.source  = 0;

	fx::Pack(ee, doc);

	ASSERT_TRUE(SchemaRaw::At(doc.textures[0].extensionsAndExtras.extensions, "/KRE_texture_dds")) << SchemaRaw::Text(doc.textures[0].extensionsAndExtras.extensions);
	ASSERT_TRUE(SchemaRaw::At(doc.textures[0].extensionsAndExtras.extensions, "/KRE_texture_dds/swizzle"))
		<< "an authored identity must be WRITTEN, not defaulted away: " << SchemaRaw::Text(doc.textures[0].extensionsAndExtras.extensions);
	EXPECT_STREQ(yyjson_mut_get_str(SchemaRaw::At(doc.textures[0].extensionsAndExtras.extensions, "/KRE_texture_dds/swizzle")), "rgba");

	//	Texture 1 authored nothing, so it is a plain dds and is written under the
	//	STANDARD name -- which is a sharper statement of the same fact this leg has
	//	always made: MSFT_texture_dds has no swizzle field at all, so an absent mask
	//	cannot come back engaged. Asserting KRE_texture_dds here would now be
	//	asserting that we ask a viewer to require an extension for a texture that
	//	needs nothing from it.
	ASSERT_TRUE(SchemaRaw::At(doc.textures[1].extensionsAndExtras.extensions, "/MSFT_texture_dds")) << SchemaRaw::Text(doc.textures[1].extensionsAndExtras.extensions);
	EXPECT_FALSE(SchemaRaw::At(doc.textures[1].extensionsAndExtras.extensions, "/KRE_texture_dds"))
		<< "a maskless Raw texture must not drag our extension into the file";
	EXPECT_FALSE(SchemaRaw::At(doc.textures[1].extensionsAndExtras.extensions, "/MSFT_texture_dds/swizzle"))
		<< "an absent mask must stay absent, or every legacy asset gains one";

	//	Through the real serialize path, not just Pack/Unpack in memory.
	fx::gltf::Document rt = SaveReloadText(doc);
	fx::ExtensionsAndExtras ee2;
	fx::Unpack(ee2, rt);

	ASSERT_EQ(ee2.textures.size(), 2u);
	ASSERT_TRUE(ee2.textures[0].extensions.dds.swizzle.has_value())
		<< "the authored identity came back as 'no mask'";
	EXPECT_EQ(*ee2.textures[0].extensions.dds.swizzle, Rhi::swizzle{});
	EXPECT_FALSE(ee2.textures[1].extensions.dds.swizzle.has_value());
}

//	An authored identity and a mask that failed to parse must not look the same to
//	the loader: identity is engaged and SUPPRESSES the format-derived remap, so a
//	hand-broken "rgx1" on a BC5 that degraded to identity would upload (R,G,0,1)
//	and read metallic as 0 everywhere -- a third behaviour nobody authored. Absent
//	is the only safe reading of a mask we could not understand.
TEST(EeRoundTrip, MalformedSwizzleLeavesTheMaskUnengaged)
{
	fx::gltf::Document doc;
	doc.images.resize(1);
	doc.textures.resize(1);

	doc.textures[0].extensionsAndExtras.extensions =
		SchemaRaw::Raw(R"({"KRE_texture_dds": {"source": 0, "swizzle": "rgx1"}})");

	fx::ExtensionsAndExtras ee;
	fx::Unpack(ee, doc);

	ASSERT_EQ(ee.textures.size(), 1u);
	EXPECT_EQ(ee.textures[0].extensions.dds.source, 0);
	EXPECT_FALSE(ee.textures[0].extensions.dds.swizzle.has_value())
		<< "an unparseable mask came back ENGAGED, which suppresses the format remap";
}

//	A third-party asset carries the standard extension, and it is the strict
//	subset of ours: a source and nothing else, which is exactly a Raw, maskless
//	record. The KRE rename retired this reader as collateral -- our extension used
//	to live in msft_texture_dds.cpp, so renaming the file moved the parsed key too.
TEST(EeRoundTrip, StandardExtensionIsRead)
{
	fx::gltf::Document doc;
	doc.images.resize(1);
	doc.textures.resize(1);
	doc.textures[0].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({"MSFT_texture_dds": {"source": 0}})");

	fx::ExtensionsAndExtras ee;
	fx::Unpack(ee, doc);

	ASSERT_EQ(ee.textures.size(), 1u);
	EXPECT_EQ(ee.textures[0].extensions.dds.source, 0);
	EXPECT_EQ(ee.textures[0].extensions.dds.storage, KRE::DdsStorage::Raw);
	EXPECT_FALSE(ee.textures[0].extensions.dds.swizzle.has_value());
}

//	Out of spec (MSFT_texture_dds is used-not-required, since the core source is
//	the fallback) but real assets do it, and an unfamiliar REQUIRED extension is
//	a refusal -- a hard load failure for a file we can read.
TEST(EeRoundTrip, StandardExtensionInExtensionsRequiredIsAccepted)
{
	fx::gltf::Document doc;
	doc.images.resize(1);
	doc.textures.resize(1);
	doc.textures[0].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({"MSFT_texture_dds": {"source": 0}})");
	doc.extensionsRequired.push_back("MSFT_texture_dds");

	fx::ExtensionsAndExtras ee;
	load_record record;
	EXPECT_TRUE(ee.Unpack(doc, record)) << FormatLoadRecord(record);
	EXPECT_TRUE(record.validation.empty()) << FormatLoadRecord(record);
}

//	Both present is a hand-edited or double-cooked file. Ours is the strictly
//	richer record -- it can express everything the standard one can -- so it wins,
//	and the conflict is reported rather than resolved in silence.
TEST(EeRoundTrip, KreWinsWhenBothExtensionsArePresent)
{
	fx::gltf::Document doc;
	doc.images.resize(2);
	doc.textures.resize(1);

	doc.textures[0].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({
		"KRE_texture_dds": {"source": 1, "storage": "image/dds+lz4"},
		"MSFT_texture_dds": {"source": 0}})");

	fx::ExtensionsAndExtras ee;
	load_record record;
	ASSERT_TRUE(ee.Unpack(doc, record)) << FormatLoadRecord(record);
	ASSERT_EQ(record.reading.size(), 1u) << "the conflict is reported in the caller's record";
	EXPECT_EQ(record.reading[0].severity, load_severity::Warning);
	EXPECT_EQ(record.reading[0].path, (std::vector<std::string>{"textures", "[0]", "extensions"}));

	ASSERT_EQ(ee.textures.size(), 1u);
	EXPECT_EQ(ee.textures[0].extensions.dds.source, 1)
		<< "the MSFT record overwrote the richer one";
	EXPECT_EQ(ee.textures[0].extensions.dds.storage, KRE::DdsStorage::Lz4)
		<< "the subtype was lost, which is the whole point of keeping ours";
}

//	The mime half of the round trip, and the half no other test reaches. The
//	extension read path hardcodes Raw for MSFT_texture_dds, so it stays green even
//	if StorageFromMime forgets the spelling -- but the engine's own load path
//	(Spehleon/lib/gltf/RhiData/gltf_imagesource.h) classifies the payload from the
//	image's mimeType alone. Forget it there and our own emitted file stops being
//	recognised as a DDS at all.
TEST(ExtensionNames, TheStandardDdsMimeIsReadAsRawStorage)
{
	auto raw = KRE::StorageFromMime(KRE::kMsftDdsMime);
	ASSERT_TRUE(raw.has_value()) << KRE::kMsftDdsMime << " is not recognised as a dds mime";
	EXPECT_EQ(*raw, KRE::DdsStorage::Raw);

	//	Our own spellings must keep their subtypes -- a fix that mapped every dds
	//	mime to Raw would satisfy the assert above and silently lose the packing.
	for(auto s : { KRE::DdsStorage::Raw, KRE::DdsStorage::Lz4, KRE::DdsStorage::DeinterleavedLz4 })
	{
		auto back = KRE::StorageFromMime(KRE::MimeForStorage(s));
		ASSERT_TRUE(back.has_value()) << "storage " << (int)s;
		EXPECT_EQ(*back, s) << "storage " << (int)s;
	}
}

// The coat flags are read-only custom properties: the struct reads them (int or bool,
// anything else false) and Pack's merge must leave the authored keys where they were.
// Falsifier: make their rows written and Pack rewrites
// them as bools, or read them as strict bools and the Blender int form reads false.
TEST(EeRoundTrip, MaterialCoatFlagsAreReadAndPassThroughPack)
{
	fx::gltf::Document doc;
	doc.materials.resize(3);
	doc.materials[0].extensionsAndExtras.extras = SchemaRaw::Raw(R"({"KRE_has_coat": 1, "KRE_albedo_over_coat": 0})");
	doc.materials[1].extensionsAndExtras.extras = SchemaRaw::Raw(R"({"KRE_has_coat": true, "KRE_albedo_over_coat": true})");
	doc.materials[2].extensionsAndExtras.extras = SchemaRaw::Raw(R"({"KRE_has_coat": "yes"})");
	fx::ExtensionsAndExtras ee;
	fx::Unpack(ee, doc);
	ASSERT_EQ(ee.materials.size(), 3u);
	EXPECT_TRUE(Extras::Material::Flag(ee.materials[0].extras.KRE_has_coat).value_or(false));
	EXPECT_FALSE(Extras::Material::Flag(ee.materials[0].extras.KRE_albedo_over_coat).value_or(false));
	EXPECT_TRUE(Extras::Material::Flag(ee.materials[1].extras.KRE_has_coat).value_or(false));
	EXPECT_TRUE(Extras::Material::Flag(ee.materials[1].extras.KRE_albedo_over_coat).value_or(false));
	EXPECT_FALSE(Extras::Material::Flag(ee.materials[2].extras.KRE_has_coat).value_or(false)) << "a string is not a flag";

	fx::Pack(ee, doc);
	EXPECT_EQ(SchemaRaw::Text(doc.materials[0].extensionsAndExtras.extras, "/KRE_has_coat"), "1");
	EXPECT_EQ(SchemaRaw::Text(doc.materials[1].extensionsAndExtras.extras, "/KRE_albedo_over_coat"), "true");
	EXPECT_EQ(SchemaRaw::Text(doc.materials[2].extensionsAndExtras.extras, "/KRE_has_coat"), "\"yes\"");
}

// A texture reference's KHR_texture_transform: an authored identity is present, an
// absent one is not, because the matrix built from the former differs in signed zeros.
// Falsifier: set hasTextureTransform unconditionally.
TEST(EeRoundTrip, TextureReferenceTransformRecordsPresence)
{
	load_record record;
	Extensions::Material::Texture absent;
	EXPECT_TRUE(fx::ReadHeld(SchemaRaw::Raw("{}"), &absent, Extensions::kMaterialTextureSet, record));
	EXPECT_FALSE(absent.hasTextureTransform);

	Extensions::Material::Texture present;
	EXPECT_TRUE(fx::ReadHeld(SchemaRaw::Raw(R"({"KHR_texture_transform": {"offset": [0.5, 0.25], "texCoord": 1}})"),
		&present, Extensions::kMaterialTextureSet, record));
	EXPECT_TRUE(present.hasTextureTransform);
	EXPECT_FLOAT_EQ(present.textureTransform.offset[0], 0.5f);
	EXPECT_EQ(present.textureTransform.texCoord, 1);
}

// Call 4: a known extension that is no object, and what is wrong inside one, is refused and named.
TEST(EeRoundTrip, AWrongExtensionIsRefusedByName)
{
	load_record record;
	for(char const* json : {R"({"KHR_materials_ior": 5})", R"({"KHR_materials_unlit": []})", R"({"KHR_materials_sheen": "x"})"})
	{
		Extensions::Material out;
		EXPECT_FALSE(fx::ReadJson(json, out, Extensions::kMaterialSet, record)) << json;
		ASSERT_EQ(record.reading.size(), 1u);
		EXPECT_EQ(record.reading[0].path.size(), 1u) << "the extension is named";
	}
	for(char const* json : {R"({"KRE_texture_dds": {"source": 0, "storage": 5}})", R"({"KRE_texture_dds": {"source": "x"}})",
		R"({"KRE_texture_dds": {}})"})
	{
		Extensions::Texture out;
		EXPECT_FALSE(fx::ReadJson(json, out, Extensions::kTextureSet, record)) << json;
	}

	fx::gltf::Document doc;
	doc.nodes.resize(2);
	doc.nodes[1].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({"KHR_lights_punctual": 5})");
	fx::ExtensionsAndExtras ee;
	record = load_record();
	EXPECT_FALSE(ee.Unpack(doc, record));
	ASSERT_EQ(record.reading.size(), 1u);
	EXPECT_EQ(record.reading[0].path, (std::vector<std::string>{"nodes", "[1]", "extensions", "KHR_lights_punctual"}));
}

// Call 9, and the element spelled null by the writer that came before.
TEST(EeRoundTrip, AListOfStructsIsAListAndANullElementIsAnEmptyOne)
{
	load_record record;
	for(char const* json : {R"({"KHR_lights_punctual": {"lights": {}}})", R"({"KHR_materials_variants": {"variants": 5}})",
		R"({"EXT_lights_image_based": {"lights": "x"}})", R"({"KHR_lights_punctual": {"lights": [5]}})"})
	{
		Extensions::Document out;
		EXPECT_FALSE(fx::ReadJson(json, out, Extensions::kDocumentSet, record)) << json;
	}
	Extensions::Primitive primitive;
	EXPECT_FALSE(fx::ReadJson(R"({"KHR_materials_variants": {"mappings": 5}})", primitive, Extensions::kPrimitiveSet, record));

	Extensions::Document out;
	ASSERT_TRUE(fx::ReadJson(R"({"KHR_lights_punctual": {"lights": [null, {"type": "spot", "spot": null}]},
		"EXT_lights_image_based": {"lights": [null]}, "KHR_materials_variants": {"variants": [null]}})",
		out, Extensions::kDocumentSet, record)) << FormatLoadRecord(record);
	ASSERT_EQ(out.punctualLights.size(), 2u);
	EXPECT_TRUE(out.punctualLights[0] == Extensions::PunctualLight{});
	EXPECT_TRUE(out.punctualLights[1].isSpot) << "its key is there";
	EXPECT_EQ(out.iblLights.size(), 1u);
	EXPECT_EQ(out.variantNames, std::vector<std::string>{""});
	ASSERT_TRUE(fx::ReadJson(R"({"KHR_materials_variants": {"mappings": [null]}})", primitive, Extensions::kPrimitiveSet, record));
	EXPECT_EQ(primitive.variantMappings.size(), 1u);

	Extensions::Material::Texture reference;
	ASSERT_TRUE(fx::ReadJson(R"({"KHR_texture_transform": null})", reference, Extensions::kMaterialTextureSet, record));
	EXPECT_TRUE(reference.hasTextureTransform) << "its key is there";
}

TEST(EeRoundTrip, AnUnknownDdsWordWarnsAndKeepsTheDefault)
{
	load_record record;
	Extensions::Texture out;
	ASSERT_TRUE(fx::ReadJson(R"({"KRE_texture_dds": {"source": 2, "storage": "image/webp", "swizzle": "rgx1"}})",
		out, Extensions::kTextureSet, record)) << FormatLoadRecord(record);
	EXPECT_EQ(out.dds.source, 2);
	EXPECT_EQ(out.dds.storage, KRE::DdsStorage::Raw);
	EXPECT_EQ(record.reading.size(), 2u);
}

TEST(EeRoundTrip, IrradianceKeepsTheTriplesItHasAndRefusesABadOne)
{
	load_record record;
	Extensions::Document out;
	ASSERT_TRUE(fx::ReadJson(R"({"EXT_lights_image_based": {"lights": [{"irradianceCoefficients": [[1,2,3]]}, {"irradianceCoefficients": 5}]}})",
		out, Extensions::kDocumentSet, record)) << FormatLoadRecord(record);
	EXPECT_EQ(out.iblLights[0].irradianceCoefficients[0], (std::array<float, 3>{1, 2, 3}));
	EXPECT_EQ(record.reading.size(), 2u);
	EXPECT_FALSE(fx::ReadJson(R"({"EXT_lights_image_based": {"lights": [{"irradianceCoefficients": [[1,2,"x"]]}]}})",
		out, Extensions::kDocumentSet, record));
}

TEST(EeRoundTrip, ACapabilityIsReadInAnyCasingAndOnlyWhenItIsAString)
{
	load_record record;
	Extras::Node out;
	ASSERT_TRUE(fx::ReadJson(R"({"Capability": "door"})", out, Extras::kNodeSet, record)) << FormatLoadRecord(record);
	EXPECT_EQ(out.capability, "door");
	Extras::Node number;
	ASSERT_TRUE(fx::ReadJson(R"({"capability": 5, "Lifaundi_PartId": 3})", number, Extras::kNodeSet, record)) << FormatLoadRecord(record);
	EXPECT_EQ(number.capability, "");
	EXPECT_EQ(number.Lifaundi_PartId, 3);
}

// What cannot be written is named, and the rest of the document is still packed.
TEST(EeRoundTrip, APackThatFailsSaysWhere)
{
	fx::gltf::Document doc;
	doc.materials.resize(2);
	doc.nodes.resize(1);
	fx::ExtensionsAndExtras ee;
	ee.materials.resize(2);
	ee.materials[0].extensions.ior = std::numeric_limits<float>::quiet_NaN();
	ee.materials[1].extensions.ior = 2;
	ee.nodes.resize(1);
	ee.nodes[0].extensions.visible = false;
	load_record record;
	EXPECT_FALSE(ee.Pack(doc, record));
	ASSERT_FALSE(record.reading.empty() && record.validation.empty()) << FormatLoadRecord(record);
	EXPECT_NE(FormatLoadRecord(record).find("KHR_materials_ior"), std::string::npos) << FormatLoadRecord(record);
	EXPECT_EQ(SchemaRaw::Text(doc.materials[1].extensionsAndExtras.extensions), R"({"KHR_materials_ior":{"ior":2.0}})");
	EXPECT_EQ(SchemaRaw::Text(doc.nodes[0].extensionsAndExtras.extensions), R"({"KHR_node_visibility":{"visible":false}})");
}

// Merge keeps a held key nothing here reads, drops one that went back to its default, and leaves a
// scope with no struct as it is.
TEST(EeRoundTrip, PackMergesIntoWhatTheDocumentHolds)
{
	fx::gltf::Document doc;
	doc.materials.resize(1);
	doc.materials[0].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({"VENDOR_x": {"a": 1}, "KHR_materials_ior": {"ior": 2}})");
	doc.buffers.resize(1);
	doc.buffers[0].extensionsAndExtras.extensions = SchemaRaw::Raw(R"({"VENDOR_y": 1})");
	doc.buffers[0].extensionsAndExtras.extras = SchemaRaw::Raw("{}");
	fx::ExtensionsAndExtras ee;
	fx::Unpack(ee, doc);
	ee.materials[0].extensions.ior = Extensions::Material{}.ior;
	fx::Pack(ee, doc);
	EXPECT_EQ(SchemaRaw::Text(doc.materials[0].extensionsAndExtras.extensions), R"({"VENDOR_x":{"a":1}})");
	EXPECT_EQ(SchemaRaw::Text(doc.buffers[0].extensionsAndExtras.extensions), R"({"VENDOR_y":1})");
}

TEST(EeRoundTrip, AClearcoatNormalScaleIsPartOfItsEquality)
{
	KHR::materials::clearcoat a;
	KHR::materials::clearcoat b;
	EXPECT_TRUE(a == b);
	b.clearcoatNormalTexture.scale = 0.5f;
	EXPECT_FALSE(a == b);
}
