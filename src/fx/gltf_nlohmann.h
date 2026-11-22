#pragma once

// What the network packets of GeneticsKit (networkjson.cpp) take from fx-gltf while they are nlohmann
// trees: the field helpers, and the two structs a packet embeds. A packet carries no extensions.

#include "gltf.h"

#include <nlohmann/json.hpp>

namespace fx::gltf
{
    namespace detail
    {
        template <typename TTarget>
        void ReadRequiredField(std::string_view key, nlohmann::json const& json, TTarget & target)
        {
            auto const iter = json.find(key);
            if (iter == json.end())
            {
                throw invalid_gltf_document("Required field not found", std::string(key));
            }
            target = iter->get<TTarget>();
        }

        template <typename TTarget>
        bool ReadOptionalField(std::string_view key, nlohmann::json const& json, TTarget & target)
        {
            auto const iter = json.find(key);
            if (iter == json.end())
            {
                return false;
            }
            target = iter->get<TTarget>();
            return true;
        }

        template <typename TValue>
        void WriteRequiredField(std::string const& key, nlohmann::json & json, TValue const& value)
        {
            json[key] = value;
        }

        template <typename TValue>
        void WriteField(std::string const& key, nlohmann::json & json, TValue const& value)
        {
            if (!value.empty())
            {
                json[key] = value;
            }
        }

        template <typename TValue>
        void WriteField(std::string const& key, nlohmann::json & json, TValue const& value, TValue const& defaultValue)
        {
            if (value != defaultValue)
            {
                json[key] = value;
            }
        }
    }

    inline void from_json(nlohmann::json const& json, Buffer & buffer)
    {
        detail::ReadRequiredField("byteLength", json, buffer.byteLength);
        detail::ReadOptionalField("name", json, buffer.name);
        detail::ReadOptionalField("uri", json, buffer.uri);

        auto decoded = detail::DecodeUriReference(buffer.uri);
        if (!decoded)
        {
            throw invalid_gltf_document("Malformed percent-encoding in buffer.uri", buffer.uri);
        }
        buffer.uri = std::move(*decoded);
    }

    inline void to_json(nlohmann::json & json, Buffer const& buffer)
    {
        detail::WriteRequiredField("byteLength", json, buffer.byteLength);
        detail::WriteField("name", json, buffer.name);
        detail::WriteField("uri", json, buffer.uri);
    }

    inline void from_json(nlohmann::json const& json, BufferView & bufferView)
    {
        detail::ReadRequiredField("buffer", json, bufferView.buffer);
        detail::ReadRequiredField("byteLength", json, bufferView.byteLength);
        detail::ReadOptionalField("byteOffset", json, bufferView.byteOffset);
        detail::ReadOptionalField("byteStride", json, bufferView.byteStride);
        detail::ReadOptionalField("name", json, bufferView.name);
        detail::ReadOptionalField("target", json, bufferView.target);
    }

    inline void to_json(nlohmann::json & json, BufferView const& bufferView)
    {
        detail::WriteRequiredField("buffer", json, bufferView.buffer);
        detail::WriteRequiredField("byteLength", json, bufferView.byteLength);
        detail::WriteField("byteOffset", json, bufferView.byteOffset, {});
        detail::WriteField("byteStride", json, bufferView.byteStride, {});
        detail::WriteField("name", json, bufferView.name);
        detail::WriteField("target", json, bufferView.target, BufferView::TargetType::None);
    }
}
