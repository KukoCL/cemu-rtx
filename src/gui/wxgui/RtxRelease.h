#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <rapidjson/document.h>

namespace RtxRelease
{
	using Version = std::pair<unsigned, unsigned>;
	struct Update
	{
		Version version;
		std::string url;
		std::string changelog;
		std::array<uint8_t, 32> sha256;
	};

	inline std::optional<Version> ParseTag(std::string_view tag)
	{
		if (!tag.starts_with('v'))
			return {};
		Version v{};
		const char* end = tag.data() + tag.size();
		const auto major = std::from_chars(tag.data() + 1, end, v.first);
		if (major.ec != std::errc{} || major.ptr == end || *major.ptr != '.' || !v.first)
			return {};
		const auto minor = std::from_chars(major.ptr + 1, end, v.second);
		if (minor.ec != std::errc{} || minor.ptr != end ||
			tag != "v" + std::to_string(v.first) + "." + std::to_string(v.second))
			return {};
		return v;
	}

	inline std::string_view Field(const rapidjson::Value& value, const char* name)
	{
		if (!value.IsObject() || !value.HasMember(name) || !value[name].IsString())
			return {};
		return { value[name].GetString(), value[name].GetStringLength() };
	}

	// Only accept the exact asset produced by this fork. Never follow a URL from release notes.
	inline std::optional<Update> FindUpdate(std::string_view json, Version installed, bool includePreviews)
	{
		rapidjson::Document releases;
		releases.Parse(json.data(), json.size());
		if (releases.HasParseError() || !releases.IsArray())
			return {};
		std::optional<Update> best;
		for (const auto& release : releases.GetArray())
		{
			const auto tag = Field(release, "tag_name");
			const auto version = ParseTag(tag);
			if (!version || *version <= installed || !release.HasMember("draft") ||
				!release["draft"].IsFalse() || !release.HasMember("prerelease") ||
				!release["prerelease"].IsBool() || (!includePreviews && release["prerelease"].GetBool()) ||
				!release.HasMember("assets") || !release["assets"].IsArray())
				continue;
			const std::string root = "https://github.com/KukoCL/cemu-rtx/releases/";
			const std::string name = "cemu-rtx-" + std::string(tag.substr(1)) + "-windows-x64.zip";
			Update candidate{ *version, root + "download/" + std::string(tag) + "/" + name,
				root + "tag/" + std::string(tag), {} };
			for (const auto& asset : release["assets"].GetArray())
			{
				auto digest = Field(asset, "digest");
				if (Field(asset, "name") != name || Field(asset, "browser_download_url") != candidate.url ||
					!digest.starts_with("sha256:") || digest.size() != 71)
					continue;
				digest.remove_prefix(7);
				for (auto& byte : candidate.sha256)
				{
					const auto result = std::from_chars(digest.data(), digest.data() + 2, byte, 16);
					if (result.ec != std::errc{} || result.ptr != digest.data() + 2)
						break;
					digest.remove_prefix(2);
				}
				if (digest.empty())
				{
					installed = *version;
					best = candidate;
					break;
				}
			}
		}
		return best;
	}
}
