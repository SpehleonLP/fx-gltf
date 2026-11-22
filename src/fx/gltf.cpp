#pragma GCC diagnostic ignored "-Wredundant-move"
#include "gltf.h"
// ------------------------------------------------------------
// Copyright(c) 2018 Jesse Yurkovich
// Licensed under the MIT License <http://opensource.org/licenses/MIT>.
// See the LICENSE file in the repo root for full license information.
// ------------------------------------------------------------

#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <unordered_map>
#include <vector>

#include "gltf_tables.h"
#include "Schema/schema_cbor.h"
#include "Schema/schema_json.h"
#include "Support/load_record.h"
#include <loguru/loguru.hpp>
#define GLTF_SAVE 1

#if (defined(__cplusplus) && __cplusplus >= 201703L) || (defined(_HAS_CXX17) && _HAS_CXX17 == 1)
#define FX_GLTF_HAS_CPP_17
#include <string_view>
#endif


namespace fx
{
namespace base64
{
    namespace detail
    {
        // clang-format on
    } // namespace detail

     std::string Encode(std::vector<std::byte> const& bytes)
    {
        const std::size_t length = bytes.size();
        if (length == 0)
        {
            return {};
        }

        std::string out{};
        out.reserve(((length * 4 / 3) + 3) & (~3u)); // round up to nearest 4

        uint32_t value = 0;
        int32_t bitCount = -6;
        for (const std::byte b : bytes)
        {
            value = (value << 8u) + std::to_integer<uint32_t>(b);
            bitCount += 8;
            while (bitCount >= 0)
            {
                const uint32_t shiftOperand = bitCount;
                out.push_back(detail::EncodeMap.at((value >> shiftOperand) & 0x3fu));
                bitCount -= 6;
            }
        }

        if (bitCount > -6)
        {
            const uint32_t shiftOperand = bitCount + 8;
            out.push_back(detail::EncodeMap.at(((value << 8u) >> shiftOperand) & 0x3fu));
        }

        while (out.size() % 4 != 0)
        {
            out.push_back('=');
        }

        return out;
    }

#if defined(FX_GLTF_HAS_CPP_17)
     bool TryDecode(std::string_view in, std::vector<std::byte> & out)
#else
     bool TryDecode(std::string const& in, std::vector<std::byte> & out)
#endif
    {
        out.clear();

        const std::size_t length = in.length();
        if (length == 0)
        {
            return true;
        }

        if (length % 4 != 0)
        {
            return false;
        }

        out.reserve((length / 4) * 3);

        bool invalid = false;
        uint32_t value = 0;
        int32_t bitCount = -8;
        for (std::size_t i = 0; i < length; i++)
        {
            const uint8_t c = static_cast<uint8_t>(in[i]);
            const char map = detail::DecodeMap.at(c);
            if (map == -1)
            {
                if (c != '=') // Non base64 character
                {
                    invalid = true;
                }
                else
                {
                    // Padding characters not where they should be
                    const std::size_t remaining = length - i - 1;
                    if (remaining > 1 || (remaining == 1 ? in[i + 1] != '=' : false))
                    {
                        invalid = true;
                    }
                }

                break;
            }

            value = (value << 6u) + map;
            bitCount += 6;
            if (bitCount >= 0)
            {
                const uint32_t shiftOperand = bitCount;
                out.push_back(static_cast<std::byte>(value >> shiftOperand));
                bitCount -= 8;
            }
        }

        if (invalid)
        {
            out.clear();
        }

        return !invalid;
    }
} // namespace base64

namespace gltf
{


    namespace detail
    {


        std::string GetDocumentRootPath(std::string_view const& documentFilePath)
        {
            const std::size_t pos = documentFilePath.find_last_of("/\\");
            if (pos != std::string::npos)
            {
                return std::string(documentFilePath.substr(0, pos));
            }

            return {};
        }
		
		std::optional<std::string> PercentDecodeUri(std::string_view uri)
		{
			auto const hex = [](char c) -> int {
				if(c >= '0' && c <= '9') { return c - '0'; }
				if(c >= 'a' && c <= 'f') { return c - 'a' + 10; }
				if(c >= 'A' && c <= 'F') { return c - 'A' + 10; }
				return -1;
			};
			std::string out;
			out.reserve(uri.size());
			for(size_t i = 0; i < uri.size(); ++i)
			{
				if(uri[i] != '%')
				{
					out.push_back(uri[i]);
					continue;
				}
				if(i + 2 >= uri.size())
				{
					return std::nullopt;
				}
				int const hi = hex(uri[i + 1]);
				int const lo = hex(uri[i + 2]);
				if(hi < 0 || lo < 0)
				{
					return std::nullopt;
				}
				out.push_back(char(hi * 16 + lo));
				i += 2;
			}
			return out;
		}

		bool HasUriScheme(std::string_view reference)
		{
			auto const alpha = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); };
			if(reference.empty() || !alpha(reference[0]))
			{
				return false;
			}
			for(size_t i = 1; i < reference.size(); ++i)
			{
				char const c = reference[i];
				if(c == ':')
				{
					return true;
				}
				if(!(alpha(c) || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'))
				{
					return false;
				}
			}
			return false;
		}

		std::optional<std::string> DecodeUriReference(std::string_view raw)
		{
			if(HasUriScheme(raw))
			{
				auto const isData = raw.size() >= 5 && (raw[0] == 'd' || raw[0] == 'D') && (raw[1] == 'a' || raw[1] == 'A')
				                 && (raw[2] == 't' || raw[2] == 'T') && (raw[3] == 'a' || raw[3] == 'A') && raw[4] == ':';
				if(!isData)
				{
					return std::string(raw);
				}
				return PercentDecodeUri(raw);
			}
			// Query and fragment are no part of a local file name; an encoded '?' or '#' is.
			auto const path = raw.substr(0, raw.find_first_of("?#"));
			auto decoded = PercentDecodeUri(path);
			if(decoded && decoded->substr(0, decoded->find('/')).find(':') != std::string::npos)
			{
				decoded->insert(0, "./");
			}
			return decoded;
		}

		std::string CreateBufferUriPath(std::string_view const& documentRootPath, std::string_view const& bufferUri)
        {
			// A buffer uri is a relative reference, like an image's (RFC 3986): `..` is legal, but an
			// absolute path or a scheme (the parse already took `data:` out, as an embedded buffer)
			// names nothing under the document's directory.
            if (bufferUri.empty() || bufferUri.front() == '/' || bufferUri.front() == '\\' || HasUriScheme(bufferUri))
            {
                throw invalid_gltf_document("Invalid buffer.uri value", bufferUri);
            }

            std::string documentRoot = std::string(documentRootPath);
            if (documentRoot.length() > 0)
            {
                if (documentRoot.back() != '/')
                {
                    documentRoot.push_back('/');
                }
            }

            return documentRoot += bufferUri;
        }

    } // namespace detail

    using Attributes = std::unordered_map<std::string, uint32_t>;

	bool Buffer::IsEmbeddedResource() const noexcept
	{
		return uri.find(detail::MimetypeApplicationOctet) == 0;
	}

	void Buffer::SetEmbeddedResource()
	{
		uri = std::string(detail::MimetypeApplicationOctet).append(",").append(base64::Encode(data));
	}


        bool Image::IsEmbeddedResource() const noexcept
        {
            return uri.find(detail::MimetypeImagePNG) == 0 || uri.find(detail::MimetypeImageJPG) == 0;
        }

        void Image::MaterializeData(std::vector<std::byte> & data) const
        {
            char const * const mimetype = uri.find(detail::MimetypeImagePNG) == 0 ? detail::MimetypeImagePNG : detail::MimetypeImageJPG;
            const std::size_t startPos = std::char_traits<char>::length(mimetype) + 1;
            const std::size_t base64Length = uri.length() - startPos;

#if defined(FX_GLTF_HAS_CPP_17)
            const bool success = base64::TryDecode({ &uri[startPos], base64Length }, data);
#else
            const bool success = base64::TryDecode(uri.substr(startPos), data);
#endif
            if (!success)
            {
                throw invalid_gltf_document("Invalid buffer.uri value", "malformed base64");
            }
        }


    namespace detail
    {


        std::size_t GetFileSize(std::istream & file)
        {
            file.seekg(0, file.end);
            const std::streampos fileSize = file.tellg();
            file.seekg(0, file.beg);

            if (fileSize < 0)
            {
                throw std::system_error(std::make_error_code(std::errc::io_error));
            }

            return static_cast<std::size_t>(fileSize);
        }

         void MaterializeData(Buffer & buffer)
        {
            const std::size_t startPos = std::char_traits<char>::length(detail::MimetypeApplicationOctet) + 1;
            const std::size_t base64Length = buffer.uri.length() - startPos;
            const std::size_t decodedEstimate = base64Length / 4 * 3;
            if ((decodedEstimate - 2) > buffer.byteLength) // we need to give room for padding...
            {
                throw invalid_gltf_document("Invalid buffer.uri value", "malformed base64");
            }

#if defined(FX_GLTF_HAS_CPP_17)
            const bool success = base64::TryDecode({ &buffer.uri[startPos], base64Length }, buffer.data);
#else
            const bool success = base64::TryDecode(buffer.uri.substr(startPos), buffer.data);
#endif
            if (!success)
            {
                throw invalid_gltf_document("Invalid buffer.uri value", "malformed base64");
            }

            // The estimate above only bounds byteLength from above; consumers bound
            // bufferViews against byteLength, so a shorter decode would be over-read.
            if (buffer.data.size() < buffer.byteLength)
            {
                throw invalid_gltf_document("Invalid buffer.uri value", "decoded data is shorter than byteLength");
            }
        }

		void LoadBuffers(std::vector<Buffer> & buffers, DataContext const& dataContext)
        {
				if (buffers.size() > dataContext.readQuotas.MaxBufferCount)
				{
					throw invalid_gltf_document("Quota exceeded : number of buffers > MaxBufferCount");
				}
	
				for (auto & buffer : buffers)
				{
					if (buffer.byteLength == 0)
					{
						throw invalid_gltf_document("Invalid buffer.byteLength value : 0");
					}
	
					if (buffer.byteLength > dataContext.readQuotas.MaxBufferByteLength)
					{
						throw invalid_gltf_document("Quota exceeded : buffer.byteLength > MaxBufferByteLength");
					}
	
					if (!buffer.uri.empty())
					{
						if (buffer.IsEmbeddedResource())
						{
							detail::MaterializeData(buffer);
						}
						else
						{
							std::ifstream fileData(detail::CreateBufferUriPath(dataContext.bufferRootPath, buffer.uri), std::ios::binary);
							if (!fileData.good())
							{
								throw invalid_gltf_document("Invalid buffer.uri value", buffer.uri);
							}
	
							buffer.data.resize(buffer.byteLength);
							fileData.read(reinterpret_cast<char *>(&buffer.data[0]), buffer.byteLength);
						}
					}
					else if (dataContext.binaryData.size())
					{
						detail::ChunkHeader header;
	
						auto binary = dataContext.binaryData;
						if (uint64_t{dataContext.binaryOffset} + detail::ChunkHeaderSize > binary.size())
						{
							throw invalid_gltf_document("Invalid buffer data");
						}
						std::memcpy(&header, &binary[dataContext.binaryOffset], detail::ChunkHeaderSize);
	
						if (header.chunkType != detail::GLBChunkBIN || header.chunkLength < buffer.byteLength ||
							uint64_t{dataContext.binaryOffset} + detail::ChunkHeaderSize + header.chunkLength > binary.size())
						{
							throw invalid_gltf_document("Invalid buffer data");
						}
	
						buffer.data.resize(buffer.byteLength);
						std::memcpy(&buffer.data[0], &binary[dataContext.binaryOffset + detail::ChunkHeaderSize], buffer.byteLength);
					}
				}
        }

		std::optional<JsonError> ReadStructure(std::string_view bytes, bool isCbor, void * document, Schema::Set const& set, std::string const& file)
		{
			load_record record;
			record.who = "fx-gltf";
			record.where = file;

			// A chunk is padded up to a 4-byte boundary. CBOR stops at the value's end, so its pad is
			// only bytes not consumed; a JSON chunk's is spaces, or NULs from writers that pad it as they
			// pad the BIN chunk.
			std::size_t consumed = 0;
			bool const ok = isCbor
				? Schema::ReadCbor(std::as_bytes(std::span(bytes)), document, set, record, nullptr, &consumed)
				: Schema::ReadJson(bytes.substr(0, bytes.find_last_not_of('\0') + 1), document, set, record);
			std::string report = FormatLoadRecord(record);
			if (!ok)
			{
				return JsonError{ .file = file, .what = std::move(report) };
			}
			if (!report.empty())
			{
				LOG_F(WARNING, "%s", report.c_str());
			}
			return {};
		}

		// What the header of `binary` says of its structure chunk. Every length in it is a claim until held
		// against the bytes actually read, in 64-bit sums: a hostile chunkLength near UINT32_MAX must not
		// wrap past the checks.
		static std::optional<GLBHeader> ReadHeader(std::span<std::byte const> binary)
		{
			GLBHeader header;
			if (binary.size() < HeaderSize)
			{
				return {};
			}
			std::memcpy(&header, binary.data(), HeaderSize);
			if (header.jsonHeader.chunkType != GLBChunkJSON ||
				header.length > binary.size() ||
				uint64_t{header.jsonHeader.chunkLength} + HeaderSize > header.length)
			{
				return {};
			}
			return header;
		}

		static std::string_view StructureChunk(std::span<std::byte const> binary, GLBHeader const& header)
		{
			return std::string_view(reinterpret_cast<char const*>(binary.data()) + HeaderSize, header.jsonHeader.chunkLength);
		}

		std::optional<JsonError> ReadContainer(std::span<std::byte const> binary, uint32_t Magic, void * document, Schema::Set const& set, std::vector<Buffer> * buffers, std::string const& documentFilePath, ReadQuotas const& readQuotas)
		{
			auto const header = ReadHeader(binary);
			if (!header || header->magic != Magic)
			{
				return JsonError{ .file = documentFilePath, .what = "Invalid Json header" };
			}
			if (auto error = ReadStructure(StructureChunk(binary, *header), false, document, set, documentFilePath))
			{
				return error;
			}
			try
			{
				if (buffers)
				{
					LoadBuffers(*buffers, { GetDocumentRootPath(documentFilePath), readQuotas, binary, header->jsonHeader.chunkLength + HeaderSize });
				}
				return {};
			}
			catch (std::exception & e)
			{
				return JsonError{ .file = documentFilePath, .what = e.what() };
			}
		}

		std::optional<JsonError> WriteStructure(void const* document, Schema::Set const& set, bool useCbor, bool pretty, std::string & bytes, std::string const& file)
		{
			load_record record;
			record.who = "fx-gltf";
			record.where = file;
			std::vector<std::byte> cbor;
			bool const ok = useCbor
				? Schema::WriteCbor(document, set, cbor, record)
				: Schema::WriteJson(document, set, bytes, pretty, record);
			if (!ok)
			{
				return JsonError{ .file = file, .what = FormatLoadRecord(record) };
			}
			if (useCbor)
			{
				bytes.assign(reinterpret_cast<char const *>(cbor.data()), cbor.size());
			}
			return {};
		}

		static tl::expected<Document, JsonError> Create(std::string_view bytes, bool isCbor, DataContext const& dataContext, std::string const& file, bool skip_buffers)
		{
			Document document;
			if (auto error = ReadStructure(bytes, isCbor, &document, kDocumentSet, file))
			{
				return tl::unexpected(std::move(*error));
			}
			if (!skip_buffers)
			{
				LoadBuffers(document.buffers, dataContext);
			}
			document.name = file;
			return document;
		}

		static std::string ReadText(std::istream & input)
		{
			return std::string(std::istreambuf_iterator<char>(input), {});
		}

        void ValidateBuffers(const std::vector<Buffer> & buffers, bool useBinaryFormat)
        {
            if (buffers.empty())
            {
                throw invalid_gltf_document("Invalid document. A document must have at least 1 buffer.");
            }

            bool foundBinaryBuffer = false;
            for (std::size_t bufferIndex = 0; bufferIndex < buffers.size(); bufferIndex++)
            {
                Buffer const& buffer = buffers[bufferIndex];
                if (buffer.byteLength == 0)
                {
                    throw invalid_gltf_document("Invalid buffer.byteLength value : 0");
                }

                if (buffer.byteLength != buffer.data.size())
                {
                    throw invalid_gltf_document("Invalid buffer.byteLength value : does not match buffer.data size");
                }

                if (buffer.uri.empty())
                {
                    foundBinaryBuffer = true;
                    if (bufferIndex != 0)
                    {
                        throw invalid_gltf_document("Invalid document. Only 1 buffer, the very first, is allowed to have an empty buffer.uri field.");
                    }
                }
            }

            if (useBinaryFormat && !foundBinaryBuffer)
            {
                throw invalid_gltf_document("Invalid document. No buffer found which can meet the criteria for saving to a .glb file.");
            }
        }

	#ifdef GLTF_SAVE
		std::optional<JsonError> Save(void const* document, Schema::Set const& set, std::vector<Buffer> const& buffers, std::string const& documentFilePath, bool useBinaryFormat, uint32_t Magic)
        {
			try
			{
				std::string jsonText;
				if (auto error = WriteStructure(document, set, false, !useBinaryFormat, jsonText, documentFilePath))
				{
					return error;
				}

				std::size_t externalBufferIndex = 0;
				if (useBinaryFormat)
				{
					detail::GLBHeader header{ Magic, 2, 0, { 0, detail::GLBChunkJSON } };
					detail::ChunkHeader binHeader{ 0, detail::GLBChunkBIN };
	
					Buffer const& binBuffer = buffers.front();
					const uint32_t binPaddedLength = ((binBuffer.byteLength + 3) & (~3u));
					const uint32_t binPadding = binPaddedLength - binBuffer.byteLength;
					binHeader.chunkLength = binPaddedLength;
	
					header.jsonHeader.chunkLength = ((jsonText.length() + 3) & (~3u));
					const uint32_t headerPadding = static_cast<uint32_t>(header.jsonHeader.chunkLength - jsonText.length());
					header.length = detail::HeaderSize + header.jsonHeader.chunkLength + detail::ChunkHeaderSize + binHeader.chunkLength;
	
					std::ofstream fileData(documentFilePath, std::ios::binary);
					if (!fileData.good())
					{
						throw std::system_error(std::make_error_code(std::errc::io_error));
					}
	
					const char spaces[3] = { ' ', ' ', ' ' };
					const char nulls[3] = { 0, 0, 0 };
	
					fileData.write(reinterpret_cast<char *>(&header), detail::HeaderSize);
					fileData.write(jsonText.c_str(), jsonText.length());
					fileData.write(&spaces[0], headerPadding);
					fileData.write(reinterpret_cast<char *>(&binHeader), detail::ChunkHeaderSize);
					fileData.write(reinterpret_cast<char const *>(&binBuffer.data[0]), binBuffer.byteLength);
					fileData.write(&nulls[0], binPadding);
	
					fileData.flush();
	
					externalBufferIndex = 1;
				}
				else
				{
					std::ofstream file(documentFilePath);
					if (!file.is_open())
					{
						throw std::system_error(std::make_error_code(std::errc::io_error));
					}
	
					file << jsonText;
					file.flush();
				}
	
				// The glTF 2.0 spec allows a document to have more than 1 buffer. However, only the first one will be included in the .glb
				// All others must be considered as External/Embedded resources. Process them if necessary...
				std::string documentRootPath = detail::GetDocumentRootPath(documentFilePath);
				for (; externalBufferIndex < buffers.size(); externalBufferIndex++)
				{
					Buffer const& buffer = buffers[externalBufferIndex];
					if (!buffer.IsEmbeddedResource())
					{
						auto path = detail::CreateBufferUriPath(documentRootPath, buffer.uri);
	
						std::ofstream fileData(detail::CreateBufferUriPath(documentRootPath, buffer.uri), std::ios::binary);
						if (!fileData.good())
						{
							throw invalid_gltf_document("Invalid buffer.uri value", path);
						}
	
						fileData.write(reinterpret_cast<char const *>(&buffer.data[0]), buffer.byteLength);
						fileData.flush();
					}
				}
				
				return {};
			}
			catch (std::exception & e)
			{
				return JsonError{.file=documentFilePath,.what=e.what()};
			}		
        }

#endif
    } // namespace detail

    tl::expected<Document, JsonError> LoadFromText(std::string const& documentFilePath, bool skip_buffers, ReadQuotas const& readQuotas)
    {
        try
        {
            std::ifstream file(documentFilePath);
            if (!file.is_open())
            {
                throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory));
            }

            return detail::Create(detail::ReadText(file), false, { detail::GetDocumentRootPath(documentFilePath), readQuotas }, documentFilePath, skip_buffers);
        }
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentFilePath,.what=e.what()});
        }
    }

	std::optional<JsonError> LoadExternalBuffers(Document & document, std::string const& documentFilePath, ReadQuotas const& readQuotas)
    {
		try
        {
			detail::LoadBuffers(document.buffers, { detail::GetDocumentRootPath(documentFilePath), readQuotas });
			return {};
		}
        catch (std::exception & e)
        {
			return JsonError{.file=documentFilePath,.what=e.what()};
        }
	}

    tl::expected<Document, JsonError> LoadFromBinary(std::vector<std::byte>&& binary, std::string const& documentFilePath, bool skip_buffers, ReadQuotas const& readQuotas)
    {
        // Take ownership now: the caller's file buffer must die when this call returns.
        std::vector<std::byte> owned = std::move(binary);
        try
        {
            auto const header = detail::ReadHeader(owned);
            bool const isCbor = header && header->magic == detail::GLBHeaderMagicCBOR;
            if (!header || (!isCbor && header->magic != detail::GLBHeaderMagic))
            {
                throw invalid_gltf_document("Invalid GLB header");
            }

            // Only the structural decode differs; BIN framing (DataContext.binaryOffset
            // below) is identical for both, since chunkLength is the structural chunk's
            // byte count either way.
            return detail::Create(
                detail::StructureChunk(owned, *header),
                isCbor,
                { detail::GetDocumentRootPath(documentFilePath), readQuotas, owned, header->jsonHeader.chunkLength + detail::HeaderSize },
                documentFilePath,
                skip_buffers);
        }
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentFilePath,.what=e.what()});
        }
    }

	tl::expected<Document, JsonError> LoadFromBinary(std::string const& documentFilePath, bool skip_buffers, ReadQuotas const& readQuotas)
	{
		try
		{
			std::vector<std::byte> binary{};
			{
				std::ifstream file(documentFilePath, std::ios::binary);
				if (!file.is_open())
				{
					throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory), documentFilePath);
				}
	
				const std::size_t fileSize = detail::GetFileSize(file);
				if (fileSize < detail::HeaderSize)
				{
					throw invalid_gltf_document("Invalid GLB file");
				}
	
				if (fileSize > readQuotas.MaxFileSize)
				{
					throw invalid_gltf_document("Quota exceeded : file size > MaxFileSize");
				}
	
				binary.resize(fileSize);
				file.read(reinterpret_cast<char *>(&binary[0]), fileSize);
			}
	
			return LoadFromBinary(std::move(binary), documentFilePath, skip_buffers, readQuotas);
        }
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentFilePath,.what=e.what()});
        }
	}


	 tl::expected<Document, JsonError> Load(const std::filesystem::path &documentFilePath)
	{
		try
		{
			std::ifstream stream(documentFilePath.string(), std::ios::binary);
			
			if (!stream.is_open())
			{
				throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory), documentFilePath);
			}
	
			auto start = stream.tellg();
			stream.seekg(0, std::ios::end);
			auto size = stream.tellg();
			stream.seekg(start, std::ios::beg);
	
			if(size < 4)
				return {};

			auto documentRootPath = documentFilePath.parent_path().string();

			uint32_t magic;
			auto pos = stream.tellg();
			stream.read((char*)&magic, 4);
			stream.seekg(pos);

			// Both binary framings: a cooked .lf_glb carries the CBOR magic, and
			// LoadFromBinary already decodes either -- only this dispatch missed it.
			if(magic == fx::gltf::detail::GLBHeaderMagic || magic == fx::gltf::detail::GLBHeaderMagicCBOR)
			{
				auto doc = fx::gltf::LoadFromBinary(stream, documentRootPath);
				return doc;
			}


			auto doc = fx::gltf::LoadFromText(stream, documentRootPath);
			return doc;
		}
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentFilePath,.what=e.what()});
        }
	}

	tl::expected<Document, JsonError> LoadFromText(std::istream & input, std::string const & documentRootPath, ReadQuotas const & readQuotas)
	{	
		try
		{
			return detail::Create(detail::ReadText(input), false, { documentRootPath, readQuotas }, documentRootPath, false);
        }
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentRootPath,.what=e.what()});
        }	
	}
	
	tl::expected<Document, JsonError> LoadFromBinary(std::istream & input, std::string const & documentRootPath, ReadQuotas const & readQuotas)
	{
		try
		{
			std::vector<std::byte> binary{};
			{
				if (input.bad())
				{
					throw std::system_error(std::make_error_code(std::errc::no_such_file_or_directory), documentRootPath);
				}
	
				const std::size_t fileSize = detail::GetFileSize(input);
				if (fileSize < detail::HeaderSize)
				{
					throw invalid_gltf_document("Invalid GLB file");
				}
	
				if (fileSize > readQuotas.MaxFileSize)
				{
					throw invalid_gltf_document("Quota exceeded : file size > MaxFileSize");
				}
	
				binary.resize(fileSize);
				input.read(reinterpret_cast<char *>(&binary[0]), fileSize);
			}
	
			return LoadFromBinary(std::move(binary), documentRootPath, false, readQuotas);	
        }
        catch (std::exception & e)
        {
			return tl::unexpected(JsonError{.file=documentRootPath,.what=e.what()});
        }		
	}
	
	std::optional<JsonError> Save(Document const & document, std::ostream & output, std::string const & documentRootPath, bool useBinaryFormat, bool useCbor)
	{
		try
		{
			for (Accessor const& accessor : document.accessors)
			{
				if (accessor.componentType == Accessor::ComponentType::None ||
				    (!accessor.sparse.empty() && accessor.sparse.indices.componentType == Accessor::ComponentType::None))
				{
					return JsonError{.file=documentRootPath,.what="Unknown accessor.componentType value"};
				}
			}

			// There is no way to check if an ostream has been opened in binary mode or not. Just checking
			// if it's "good" is the best we can do from here...
			std::string structure; // CBOR bytes or JSON text
			if (auto error = detail::WriteStructure(&document, kDocumentSet, useBinaryFormat && useCbor, !useBinaryFormat, structure, documentRootPath))
			{
				return error;
			}

			std::size_t externalBufferIndex = 0;
			if (useBinaryFormat)
			{
				detail::GLBHeader header{ useCbor ? detail::GLBHeaderMagicCBOR : detail::GLBHeaderMagic,
										  2, 0, { 0, detail::GLBChunkJSON } };
				detail::ChunkHeader binHeader{ 0, detail::GLBChunkBIN };

				const uint32_t structuralLen = static_cast<uint32_t>(structure.size());

				// A structural-only document (no buffers) still saves: the .glb has an
				// empty BIN chunk rather than indexing a buffer that doesn't exist.
				const bool     hasBuffer = !document.buffers.empty();
				const uint32_t binByteLength = hasBuffer ? document.buffers.front().byteLength : 0;
				const uint32_t binPaddedLength = ((binByteLength + 3) & (~3u));
				const uint32_t binPadding = binPaddedLength - binByteLength;
				binHeader.chunkLength = binPaddedLength;

				header.jsonHeader.chunkLength = ((structuralLen + 3) & (~3u));
				const uint32_t headerPadding = header.jsonHeader.chunkLength - structuralLen;
				header.length = detail::HeaderSize + header.jsonHeader.chunkLength + detail::ChunkHeaderSize + binHeader.chunkLength;

				constexpr std::array<char, 3> spaces = { ' ', ' ', ' ' };
				constexpr std::array<char, 3> nulls = { 0, 0, 0 };

				output.write(reinterpret_cast<char *>(&header), detail::HeaderSize);
				output.write(structure.data(), structuralLen);
				// CBOR pads with zeros, never spaces; JSON pads with spaces (valid whitespace)
				output.write(useCbor ? &nulls[0] : &spaces[0], headerPadding);
				output.write(reinterpret_cast<char *>(&binHeader), detail::ChunkHeaderSize);
				if (hasBuffer)
				{
					Buffer const & binBuffer = document.buffers.front();
					output.write(reinterpret_cast<char const *>(&binBuffer.data[0]), binBuffer.byteLength);
				}
				output.write(&nulls[0], binPadding);

				externalBufferIndex = 1;
			}
			else
			{
				output << structure;
			}
			
			// The glTF 2.0 spec allows a document to have more than 1 buffer. However, only the first one will be included in the .glb
			// All others must be considered as External/Embedded resources. Process them if necessary...
			for (; externalBufferIndex < document.buffers.size(); externalBufferIndex++)
			{
				Buffer const & buffer = document.buffers[externalBufferIndex];
				if (!buffer.IsEmbeddedResource())
				{
					auto path = detail::CreateBufferUriPath(documentRootPath, buffer.uri);
	
					std::ofstream fileData(path, std::ios::binary);
					if (!fileData.good())
					{
						throw invalid_gltf_document("Invalid buffer.uri value", path);
					}
					
					fileData.write(reinterpret_cast<char const *>(&buffer.data[0]), buffer.byteLength);
				}
			}
			
			return {};
        }
        catch (std::exception & e)
        {
			return JsonError{.file=documentRootPath,.what=e.what()};
        }		
	}
	
#ifdef GLTF_SAVE
    std::optional<JsonError> Save(Document const& document, std::string documentFilePath, bool useBinaryFormat, bool useCbor)
    {
        try
        {
            detail::ValidateBuffers(document.buffers, useBinaryFormat);

            // CBOR framing is only implemented by the ostream Save overload below;
            // route through it (instead of the legacy detail::Save path) so useCbor
            // actually takes effect.
            std::ofstream file(documentFilePath, useBinaryFormat ? std::ios::binary : std::ios::out);
            if (!file.is_open())
            {
                throw std::system_error(std::make_error_code(std::errc::io_error));
            }

            std::string documentRootPath = detail::GetDocumentRootPath(documentFilePath);
            auto err = Save(document, file, documentRootPath, useBinaryFormat, useCbor);
            file.flush();
            if (err)
            {
                return err;
            }
            return {};
        }
        catch (std::exception & e)
        {
			return JsonError{.file=documentFilePath,.what=e.what()};
        }
    }
#endif
} // namespace gltf


} // namespace fx

#undef FX_GLTF_HAS_CPP_17
