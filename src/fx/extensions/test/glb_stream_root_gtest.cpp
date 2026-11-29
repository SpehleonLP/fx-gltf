// The stream overload's root is already a directory, so an external buffer uri resolves against
// it and not one level above it.
#include "fx/gltf.h"
#include "Support/load_record.h"
#include <gtest/gtest.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{
// Hand-built GLB: a JSON chunk naming an external buffer, no BIN chunk. This bypasses the
// writer on purpose, since fx::gltf::Save would also write the buffer file beside the document.
std::string ExternalBufferGlb()
{
	std::string json = R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":"ext.bin"}]})";
	while (json.size() % 4 != 0)
	{
		json.push_back(' ');
	}
	fx::gltf::detail::GLBHeader header{ fx::gltf::detail::GLBHeaderMagic, 2, 0,
		{ uint32_t(json.size()), fx::gltf::detail::GLBChunkJSON } };
	header.length = uint32_t(fx::gltf::detail::HeaderSize + json.size());
	std::string out(fx::gltf::detail::HeaderSize, '\0');
	std::memcpy(out.data(), &header, fx::gltf::detail::HeaderSize);
	out += json;
	return out;
}
}

// A stream has no file name, so its root is a document_root and never a bare string a caller could
// fill with the document's own path.
template<typename Root>
concept LoadsABinaryStreamWith = requires(std::istream & in, Root const& root, load_record & record)
{
	fx::gltf::LoadFromBinary(in, root, record);
};
static_assert(!LoadsABinaryStreamWith<std::string>);
static_assert(LoadsABinaryStreamWith<fx::gltf::document_root>);

TEST(GlbStreamRoot, ExternalBufferResolvesAgainstTheRootGiven)
{
	namespace fs = std::filesystem;
#if defined(_WIN32)
	long const pid = long(_getpid());
#else
	long const pid = long(::getpid());
#endif
	fs::path const root = fs::path(::testing::TempDir()) / ("fx_glb_stream_root_" + std::to_string(pid));
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "model", ec);
	std::string const glb = ExternalBufferGlb();
	{
		std::ofstream(root / "model" / "ext.bin", std::ios::binary) << "ABCD";
		// A decoy one level up: the defect would read this file, so a wrong answer is visible.
		std::ofstream(root / "ext.bin", std::ios::binary) << "ZZZZ";
		std::ofstream(root / "model" / "doc.glb", std::ios::binary).write(glb.data(), std::streamsize(glb.size()));
	}

	// Positive control: the path overload strips the file name and finds model/ext.bin.
	load_record fileRecord;
	auto const fromFile = fx::gltf::LoadFromBinary((root / "model" / "doc.glb").string(), fileRecord);
	ASSERT_TRUE(fromFile.has_value()) << FormatLoadRecord(fileRecord);
	ASSERT_EQ(fromFile->buffers[0].data.size(), 4u);
	EXPECT_EQ(fromFile->buffers[0].data[0], uint8_t('A'));

	// The stream overload is given the directory itself.
	std::istringstream stream(glb);
	load_record streamRecord;
	auto const fromStream = fx::gltf::LoadFromBinary(stream, fx::gltf::document_root::Directory((root / "model").string()), streamRecord);
	ASSERT_TRUE(fromStream.has_value()) << FormatLoadRecord(streamRecord);
	ASSERT_EQ(fromStream->buffers[0].data.size(), 4u);
	EXPECT_EQ(fromStream->buffers[0].data[0], uint8_t('A')) << "read the buffer one directory above the root";
	fs::remove_all(root, ec);
}
