// An embedded base64 buffer must decode to at least its declared byteLength,
// because consumers bound bufferViews against byteLength.
#include "fx/gltf.h"
#include "Support/load_record.h"
#include <gtest/gtest.h>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <utility>
#if defined(_WIN32)
#include <process.h>
#else
#include <unistd.h>
#endif

namespace
{
auto LoadEmbedded(uint32_t byteLength)
{
	std::istringstream json(
		R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":)" + std::to_string(byteLength) +
		R"(,"uri":"data:application/octet-stream;base64,AAAA"}]})");
	load_record record;
	return fx::gltf::LoadFromText(json, std::nullopt, record);
}
}

TEST(BufferUri, EmbeddedBufferShorterThanByteLengthIsRefused)
{
	auto exact = LoadEmbedded(3);
	ASSERT_TRUE(exact.has_value());
	EXPECT_EQ(exact->buffers[0].data.size(), 3u);

	EXPECT_FALSE(LoadEmbedded(64).has_value());
}

// glTF 2.0 URIs are percent-encoded; fx decodes them once, at parse, and refuses a malformed
// escape instead of reading past it (kre_mesh Slice C, D6).
TEST(UriPercentDecode, DecodesEscapesExactlyOnce)
{
	EXPECT_EQ(fx::gltf::detail::PercentDecodeUri("My%20Tex.png"), std::optional<std::string>("My Tex.png"));
	EXPECT_EQ(fx::gltf::detail::PercentDecodeUri("100%2525.png"), std::optional<std::string>("100%25.png"));
	EXPECT_EQ(fx::gltf::detail::PercentDecodeUri("%41%62c"), std::optional<std::string>("Abc"));
	EXPECT_EQ(fx::gltf::detail::PercentDecodeUri(""), std::optional<std::string>(""));
}

TEST(UriPercentDecode, MalformedEscapesAreRefused)
{
	for(char const* uri : {"a%", "a%2", "%zz.png", "%2g.png", "tex%.png"})
	{
		EXPECT_FALSE(fx::gltf::detail::PercentDecodeUri(uri)) << uri;
	}
}

TEST(UriPercentDecode, TheParserDecodesImageUrisAndRefusesAMalformedOne)
{
	std::istringstream good(R"({"asset":{"version":"2.0"},"images":[{"uri":"My%20Tex.png"}]})");
	load_record docRecord;
	auto const doc = fx::gltf::LoadFromText(good, std::nullopt, docRecord);
	ASSERT_TRUE(doc.has_value()) << FormatLoadRecord(docRecord);
	EXPECT_EQ(doc->images[0].uri, "My Tex.png");

	std::istringstream bad(R"({"asset":{"version":"2.0"},"images":[{"uri":"bad%zz.png"}]})");
	load_record refusedRecord;
	auto const refused = fx::gltf::LoadFromText(bad, std::nullopt, refusedRecord);
	ASSERT_FALSE(refused.has_value());
	EXPECT_NE(FormatLoadRecord(refusedRecord).find("percent"), std::string::npos) << FormatLoadRecord(refusedRecord);
}

// RFC 3986 §2.4: the reference is split into scheme, path, query and fragment BEFORE the path is
// decoded, so an encoded delimiter is data and never structure.
TEST(UriReference, EncodedDelimitersAreDataNotStructure)
{
	using fx::gltf::detail::DecodeUriReference;
	// An encoded ':' must not turn "a" into a scheme: §4.2 writes such a relative path "./a:b.png".
	EXPECT_EQ(DecodeUriReference("a%3Ab.png"), std::optional<std::string>("./a:b.png"));
	EXPECT_EQ(DecodeUriReference("dir/a%3Ab.png"), std::optional<std::string>("dir/a:b.png"));
	// An encoded '#' or '?' is part of the name; a raw one starts the fragment or query, which a
	// local file name does not have.
	EXPECT_EQ(DecodeUriReference("tex%231.png"), std::optional<std::string>("tex#1.png"));
	EXPECT_EQ(DecodeUriReference("tex%3F.png"), std::optional<std::string>("tex?.png"));
	EXPECT_EQ(DecodeUriReference("tex.png?v=2"), std::optional<std::string>("tex.png"));
	EXPECT_EQ(DecodeUriReference("tex.png#frag"), std::optional<std::string>("tex.png"));
	EXPECT_EQ(DecodeUriReference("My%20Tex.png?v=2#f"), std::optional<std::string>("My Tex.png"));
	EXPECT_EQ(DecodeUriReference("tex.png?q=%zz"), std::optional<std::string>("tex.png")) << "the query is not decoded";
	// Decoded once, and an encoded leading '/' stays a '/', which the resolver then refuses.
	EXPECT_EQ(DecodeUriReference("100%2525.png"), std::optional<std::string>("100%25.png"));
	EXPECT_EQ(DecodeUriReference("%2Fetc%2Fhostname"), std::optional<std::string>("/etc/hostname"));
	EXPECT_FALSE(DecodeUriReference("bad%zz.png"));
	EXPECT_FALSE(DecodeUriReference("%"));
}

TEST(UriReference, ASchemeKeepsItsReferenceWhole)
{
	using fx::gltf::detail::DecodeUriReference;
	// data: is decoded whole (a non-base64 payload's escapes are undone), and refused when malformed.
	EXPECT_EQ(DecodeUriReference("data:text/plain,hello%20world"), std::optional<std::string>("data:text/plain,hello world"));
	EXPECT_FALSE(DecodeUriReference("data:text/plain,bad%zz"));
	// Any other scheme is kept verbatim for the resolver to refuse by name, escapes and all.
	EXPECT_EQ(DecodeUriReference("http://example.com/a%zz.png?x"), std::optional<std::string>("http://example.com/a%zz.png?x"));
	EXPECT_EQ(DecodeUriReference("C:/tex.png"), std::optional<std::string>("C:/tex.png"));
}

TEST(UriReference, SchemesFollowRfc3986)
{
	using fx::gltf::detail::HasUriScheme;
	for(char const* uri : {"http://x", "C:/tex.png", "data:image/png;base64,AAAA", "a+b-c.d:x", "file:///etc/hostname"})
	{
		EXPECT_TRUE(HasUriScheme(uri)) << uri;
	}
	// A ':' after a '.' or '/' is no scheme, nor is a scheme that does not start with a letter.
	for(char const* uri : {"./a:b.png", "dir/x:y", "1abc:x", ":x", "", "a.png", "a b:c"})
	{
		EXPECT_FALSE(HasUriScheme(uri)) << uri;
	}
}

// Buffer uris read by the image rule (D7): `..` is a legal relative reference, an absolute path or
// a scheme other than data: is refused. The parse of the document fails; nothing is read.
TEST(BufferUri, DotDotAndSchemesFollowTheImageRule)
{
	namespace fs = std::filesystem;
	// The pid keeps two processes (two worktrees running the suite at once) off each other's fixture.
#if defined(_WIN32)
	long const pid = long(_getpid());
#else
	long const pid = long(::getpid());
#endif
	fs::path const root = fs::path(::testing::TempDir()) / ("fx_buffer_uri_dotdot_" + std::to_string(pid));
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root / "model", ec);
	{
		std::ofstream(root / "shared.bin", std::ios::binary) << "ABCD";
	}
#if !defined(_WIN32)
	{
		// A scheme-led reference ("c:") whose naive join is a real file: only the scheme check
		// keeps it from being opened.
		std::ofstream(root / "model" / "c:shared.bin", std::ios::binary) << "ABCD";
	}
#endif
	auto const load = [&](std::string const& uri) {
		std::istringstream json(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":")" + uri + R"("}]})");
		load_record record;
		auto out = fx::gltf::LoadFromText(json, fx::gltf::document_root::Directory(root / "model").Within(root), record);
		return std::pair(std::move(out), FormatLoadRecord(record));
	};

	auto const [sibling, why] = load("../shared.bin");
	ASSERT_TRUE(sibling.has_value()) << why;
	ASSERT_EQ(sibling->buffers[0].data.size(), 4u);
	EXPECT_EQ(sibling->buffers[0].data[0], 'A');

	EXPECT_FALSE(load("/etc/hostname").first.has_value());
	EXPECT_FALSE(load("file:///etc/hostname").first.has_value());
	EXPECT_FALSE(load("C:/shared.bin").first.has_value());
	EXPECT_FALSE(load("c:shared.bin").first.has_value()) << "scheme 'c', not the file beside the document";
	fs::remove_all(root, ec);
}

// A package document reads what its package holds and nothing above it (owner 11-29).
// Fixture: <tmp>/pkg/models/{in,out}.gltf, <tmp>/pkg/buffers/in.bin ('A' x4), and a decoy
// <tmp>/x.bin ('Z' x4) two levels above the documents, outside the package.
// RED IF: a uri that climbs out of the package is read (the decoy's bytes load); or a sibling folder
// inside the package is refused.
TEST(BufferUri, APackageDocumentReadsNothingAboveItsPackage)
{
	namespace fs = std::filesystem;
#if defined(_WIN32)
	long const pid = long(_getpid());
#else
	long const pid = long(::getpid());
#endif
	fs::path const base = fs::path(::testing::TempDir()) / ("fx_buffer_uri_confine_" + std::to_string(pid));
	fs::path const pkg = base / "pkg";
	std::error_code ec;
	fs::remove_all(base, ec);
	fs::create_directories(pkg / "models", ec);
	fs::create_directories(pkg / "buffers", ec);
	auto const document = [](char const* uri) {
		return std::string(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":")") + uri + R"("}]})";
	};
	{
		std::ofstream(base / "x.bin", std::ios::binary) << "ZZZZ";
		std::ofstream(pkg / "buffers" / "in.bin", std::ios::binary) << "ABCD";
		std::ofstream(pkg / "models" / "out.gltf", std::ios::binary) << document("../../x.bin");
		std::ofstream(pkg / "models" / "in.gltf", std::ios::binary) << document("../buffers/in.bin");
	}

	load_record outRecord;
	auto const outside = fx::gltf::LoadFromText((pkg / "models" / "out.gltf").string(),
		fx::gltf::document_root::Of(pkg / "models" / "out.gltf").Within(pkg), outRecord);
	EXPECT_FALSE(outside.has_value()) << "read the file above the package";
	EXPECT_NE(FormatLoadRecord(outRecord).find("../../x.bin"), std::string::npos) << FormatLoadRecord(outRecord);

	load_record inRecord;
	auto const inside = fx::gltf::LoadFromText((pkg / "models" / "in.gltf").string(),
		fx::gltf::document_root::Of(pkg / "models" / "in.gltf").Within(pkg), inRecord);
	ASSERT_TRUE(inside.has_value()) << FormatLoadRecord(inRecord);
	ASSERT_EQ(inside->buffers[0].data.size(), 4u);
	EXPECT_EQ(inside->buffers[0].data[0], 'A');

	// A file opened by itself, with no package named, reaches no sibling folder.
	load_record aloneRecord;
	EXPECT_FALSE(fx::gltf::LoadFromText((pkg / "models" / "in.gltf").string(), aloneRecord).has_value());
	fs::remove_all(base, ec);
}

// A buffer whose uri names no file at its path is found by file name below the package (owner 11-29).
// RED IF: "in.bin", which lives at <pkg>/buffers/in.bin, is refused from <pkg>/models.
TEST(BufferUri, AMissingBufferIsFoundByNameInsideItsPackage)
{
	namespace fs = std::filesystem;
#if defined(_WIN32)
	long const pid = long(_getpid());
#else
	long const pid = long(::getpid());
#endif
	fs::path const pkg = fs::path(::testing::TempDir()) / ("fx_buffer_uri_search_" + std::to_string(pid));
	std::error_code ec;
	fs::remove_all(pkg, ec);
	fs::create_directories(pkg / "models", ec);
	fs::create_directories(pkg / "buffers", ec);
	std::ofstream(pkg / "buffers" / "in.bin", std::ios::binary) << "ABCD";
	std::istringstream json(R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":"in.bin"}]})");
	load_record record;
	auto const doc = fx::gltf::LoadFromText(json, fx::gltf::document_root::Directory(pkg / "models").Within(pkg), record);
	ASSERT_TRUE(doc.has_value()) << FormatLoadRecord(record);
	EXPECT_EQ(doc->buffers[0].data[0], 'A');
	fs::remove_all(pkg, ec);
}

// A document opened by a bare file name ("model.gltf", no directory part) lives in the working
// directory, and reads the buffers beside it there.
// RED IF: the empty directory part becomes a root that reaches nothing, so the buffer is refused.
TEST(BufferUri, ABareFileNameReadsBesideItInTheWorkingDirectory)
{
	namespace fs = std::filesystem;
#if defined(_WIN32)
	long const pid = long(_getpid());
#else
	long const pid = long(::getpid());
#endif
	fs::path const dir = fs::path(::testing::TempDir()) / ("fx_buffer_uri_bare_" + std::to_string(pid));
	std::error_code ec;
	fs::remove_all(dir, ec);
	fs::create_directories(dir, ec);
	std::ofstream(dir / "b.bin", std::ios::binary) << "ABCD";
	std::ofstream(dir / "model.gltf", std::ios::binary) << R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":4,"uri":"b.bin"}]})";
	fs::path const saved = fs::current_path();
	fs::current_path(dir);
	load_record record;
	auto const doc = fx::gltf::LoadFromText("model.gltf", record);
	fs::current_path(saved);
	ASSERT_TRUE(doc.has_value()) << FormatLoadRecord(record);
	EXPECT_EQ(doc->buffers[0].data[0], 'A');
	fs::remove_all(dir, ec);
}
