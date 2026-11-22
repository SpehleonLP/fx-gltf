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

inline void Pack(ExtensionsAndExtras const& ee, gltf::Document& doc)
{
	load_record record;
	EXPECT_TRUE(ee.Pack(doc, record)) << FormatLoadRecord(record);
}

}
