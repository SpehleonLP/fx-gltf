#include <gtest/gtest.h>
#include "fx/extensions/extensionsandextras.h"
#include "Schema/schema_raw_gtest.h"

namespace
{

// The whole material object, so the retired-spelling report and the lobe's own rows both run.
KRE::materials::lobes Read(Schema::raw_value const& extensions)
{
	Extensions::Material out;
	load_record record;
	EXPECT_TRUE(fx::ReadHeld(extensions, &out, Extensions::kMaterialSet, record)) << FormatLoadRecord(record);
	return out.lobes;
}

Schema::raw_value Write(KRE::materials::sheen_lobe const& sheen)
{
	Extensions::Material in;
	in.lobes.sheen = sheen;
	Schema::raw_value out;
	load_record record;
	EXPECT_TRUE(Schema::WriteTree(&in, Extensions::kMaterialSet, out, record)) << FormatLoadRecord(record);
	return out;
}

constexpr char const* kSheen = "/KRE_materials_lobes/sheen";

}

// The wire format is the ONLY thing between the cook and the loader; a key that
// round-trips under one name and reads under another is a silent "no sheen".
// Falsifier: rename the colorFactor row.
TEST(KreMaterialsLobes, SheenColourRoundTripsAsColorFactor)
{
	KRE::materials::sheen_lobe in;
	in.is_empty = false;
	in.colorFactor = {0.2f, 0.4f, 0.6f};
	in.roughnessFactor = 0.3f;

	Schema::raw_value const j = Write(in);
	EXPECT_EQ(SchemaRaw::Text(j, kSheen), R"({"colorFactor":[0.2,0.4,0.6],"roughnessFactor":0.3})");

	KRE::materials::sheen_lobe const out = Read(j).sheen;
	EXPECT_FALSE(out.empty());
	EXPECT_FLOAT_EQ(out.colorFactor[0], 0.2f);
	EXPECT_FLOAT_EQ(out.colorFactor[1], 0.4f);
	EXPECT_FLOAT_EQ(out.colorFactor[2], 0.6f);
	EXPECT_FLOAT_EQ(out.roughnessFactor, 0.3f);
}

// A file cooked under the tint/level format parses CLEANLY to black (no sheen).
// The loader must say so. Falsifier: make the sheen Set ignore unknown keys.
TEST(KreMaterialsLobes, RetiredTintLevelSpellingParsesToNoSheenAndWarns)
{
	Extensions::Material out;
	load_record record;
	ASSERT_TRUE(fx::ReadHeld(SchemaRaw::Raw(R"({"KRE_materials_lobes": {"sheen": {"tint": 1.0, "level": 0.33, "roughnessFactor": 0.5}}})"),
		&out, Extensions::kMaterialSet, record)) << FormatLoadRecord(record);
	EXPECT_EQ(out.lobes.sheen.colorFactor, (std::array<float, 3>{0, 0, 0}));
	ASSERT_EQ(record.reading.size(), 2u);
	EXPECT_EQ(record.reading[0].text, "unknown key 'tint'");
	EXPECT_EQ(record.reading[1].text, "unknown key 'level'");
}

// An older cook wrote per-pixel sheen slots; the cook's texture GC still has to see
// them on a re-cook, but nothing may write them again or count them in equality.
// Falsifier: drop the two legacy texture rows, or make them written.
TEST(KreMaterialsLobes, LegacySheenTextureSlotsAreReadButNeverWritten)
{
	Extensions::Material read;
	load_record record;
	ASSERT_TRUE(fx::ReadHeld(SchemaRaw::Raw(R"({"KRE_materials_lobes": {"sheen": {"colorTexture": {"index": 4}, "roughnessTexture": {"index": 5}}}})"),
		&read, Extensions::kMaterialSet, record)) << FormatLoadRecord(record);
	ASSERT_EQ(record.reading.size(), 1u) << "the retired slots are reported in the caller's record";
	EXPECT_EQ(record.reading[0].severity, load_severity::Warning);
	KRE::materials::sheen_lobe const in = read.lobes.sheen;
	EXPECT_EQ(in.legacyColorTexture.index, 4);
	EXPECT_EQ(in.legacyRoughnessTexture.index, 5);
	EXPECT_FALSE(in.empty()) << "a sheen object is a lobe whatever it carries, as before the slots were read";

	EXPECT_EQ(SchemaRaw::Text(Write(in), kSheen), "{}");

	KRE::materials::sheen_lobe bare;
	bare.is_empty = false;
	EXPECT_TRUE(in == bare) << "the slots must not split a dedup that compares lobes";
}
