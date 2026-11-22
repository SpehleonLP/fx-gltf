#pragma once
// ExtensionsAndExtras' two directions in a gtest whose document is well-formed.

#include "fx/extensions/extensionsandextras.h"
#include "Schema/schema_raw_gtest.h"

namespace fx
{

inline void Unpack(ExtensionsAndExtras& ee, gltf::Document const& doc)
{
	load_record record;
	EXPECT_TRUE(ee.Unpack(doc, record)) << FormatLoadRecord(record);
}

// Reads `json` as one scope's `extensions` or `extras`.
template <typename T>
bool ReadJson(char const* json, T& out, Schema::Set const& set, load_record& record)
{
	record = load_record();
	return ReadHeld(SchemaRaw::Raw("%s", json), &out, set, record);
}

inline void Pack(ExtensionsAndExtras const& ee, gltf::Document& doc)
{
	load_record record;
	EXPECT_TRUE(ee.Pack(doc, record)) << FormatLoadRecord(record);
}

}
