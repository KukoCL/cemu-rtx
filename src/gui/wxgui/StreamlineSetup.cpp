#if BOOST_OS_WINDOWS && defined(ENABLE_VULKAN)
#include "Common/FileStream.h"
#include "Common/version.h"
#include "config/BotwRtxMode.h"
#include <curl/curl.h>
#include <fmt/ranges.h>
#include <openssl/evp.h>
#include <wx/progdlg.h>
#include <wx/msgdlg.h>
#include <zip.h>

namespace
{
	constexpr auto sdkUrl = "https://github.com/NVIDIA-RTX/Streamline/releases/download/v2.14.16/streamline-sdk-v2.14.16.zip";
	constexpr auto sdkHash = "32041e51db0cab709a271b72a352281b690c2abbd669a827809401a5dd23956b";
	constexpr size_t sdkBytes = 276016170;

	struct RuntimeFile
	{
		const char* name;
		size_t size;
		const char* hash;
	};
	constexpr RuntimeFile files[] = {
		{ "NvLowLatencyVk.dll", 57840, "2a77dc3e1c724b7eea5755be0ae7423752e79a2459fae72181a9f00e3507e5d6" },
		{ "nvngx_dlss.dll", 58956912, "d00b5b0ab29c3ca101b70c3a5ecb3a01b7ef33766a3383a28a18623083e6123e" },
		{ "nvngx_dlssg.dll", 7506544, "8d59d49b36410dd6b62fef2503a5871d347415bd85d943fa0848563a95dd50c7" },
		{ "sl.common.dll", 843904, "38eea3b4209afc455636ea372b5933d65fcc13becec6c84d101dcfc4d8648f75" },
		{ "sl.dlss.dll", 422016, "18871eea87c90345da97d8109faa81ea7d5840e8d99b51b55b0e46cfa177f84e" },
		{ "sl.dlss_g.dll", 637056, "3ed9538df724993bea8a050195a6a78b9c8c8a566d5b05ade477aab3c390e90f" },
		{ "sl.interposer.dll", 652928, "b1d7395aebd7b9722841d64dcf7433680020b6a8e421f851c16d5ba0c2182edf" },
		{ "sl.pcl.dll", 360064, "5698c38e722318681f215c9fe68e45b9bedd51378acc699d8eee26e961e57770" },
		{ "sl.reflex.dll", 388736, "443577e869352436ff7ec8f4d9c90418d3e95368436ce219261e0f4f07a38122" },
	};

	bool Matches(std::span<const uint8> data, std::string_view expected)
	{
		std::array<unsigned char, 32> hash{};
		if (EVP_Q_digest(nullptr, "SHA256", nullptr, data.data(), data.size(), hash.data(), nullptr) != 1)
			return false;
		return fmt::format("{:02x}", fmt::join(hash, "")) == expected;
	}

	bool Installed(const fs::path& directory)
	{
		for (const auto& file : files)
		{
			const auto path = directory / file.name;
			std::error_code ec;
			if (fs::file_size(path, ec) != file.size)
				return false;
			auto data = FileStream::LoadIntoMemory(path);
			if (!data || !Matches(*data, file.hash))
				return false;
		}
		return true;
	}

	struct Download
	{
		std::atomic<bool> cancel{};
		std::atomic<int> percent{};
		std::vector<uint8> bytes;

		static size_t Write(char* data, size_t size, size_t count, void* context)
		{
			auto& transfer = *static_cast<Download*>(context);
			const size_t length = size * count;
			if (transfer.cancel || length > sdkBytes - transfer.bytes.size())
				return 0;
			transfer.bytes.insert(transfer.bytes.end(), data, data + length);
			transfer.percent = int(transfer.bytes.size() * 99 / sdkBytes);
			return length;
		}

		static int Progress(void* context, curl_off_t, curl_off_t, curl_off_t, curl_off_t)
		{
			return static_cast<Download*>(context)->cancel ? 1 : 0;
		}

		bool Run(const fs::path& directory)
		{
			std::error_code ec;
			fs::create_directories(directory, ec);
			if (ec)
				return false;
			bytes.reserve(sdkBytes);
			std::unique_ptr<CURL, decltype(&curl_easy_cleanup)> curl(curl_easy_init(), curl_easy_cleanup);
			if (!curl)
				return false;
			curl_easy_setopt(curl.get(), CURLOPT_URL, sdkUrl);
			curl_easy_setopt(curl.get(), CURLOPT_USERAGENT, BUILD_VERSION_WITH_NAME_STRING);
			curl_easy_setopt(curl.get(), CURLOPT_SSL_OPTIONS, CURLSSLOPT_NATIVE_CA);
			curl_easy_setopt(curl.get(), CURLOPT_FOLLOWLOCATION, 1L);
			curl_easy_setopt(curl.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
			curl_easy_setopt(curl.get(), CURLOPT_FAILONERROR, 1L);
			curl_easy_setopt(curl.get(), CURLOPT_CONNECTTIMEOUT, 10L);
			curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_LIMIT, 1024L);
			curl_easy_setopt(curl.get(), CURLOPT_LOW_SPEED_TIME, 20L);
			curl_easy_setopt(curl.get(), CURLOPT_WRITEFUNCTION, Write);
			curl_easy_setopt(curl.get(), CURLOPT_WRITEDATA, this);
			curl_easy_setopt(curl.get(), CURLOPT_NOPROGRESS, 0L);
			curl_easy_setopt(curl.get(), CURLOPT_XFERINFOFUNCTION, Progress);
			curl_easy_setopt(curl.get(), CURLOPT_XFERINFODATA, this);
			const auto result = curl_easy_perform(curl.get());
			if (result != CURLE_OK || cancel || bytes.size() != sdkBytes || !Matches(bytes, sdkHash))
			{
				cemuLog_log(LogType::Force, "Streamline SDK download or verification failed (curl {}, {} bytes)", int(result), bytes.size());
				return false;
			}

			// Open exactly the verified bytes. Extract only production DLLs, never development tools or arbitrary paths.
			auto* source = zip_source_buffer_create(bytes.data(), bytes.size(), 0, nullptr);
			if (!source)
				return false;
			std::unique_ptr<zip_t, decltype(&zip_discard)> zip(zip_open_from_source(source, ZIP_RDONLY, nullptr), zip_discard);
			if (!zip)
			{
				zip_source_free(source);
				return false;
			}
			for (const auto& file : files)
			{
				const std::string name = std::string("bin/x64/") + file.name;
				std::unique_ptr<zip_file_t, decltype(&zip_fclose)> entry(zip_fopen(zip.get(), name.c_str(), 0), zip_fclose);
				std::vector<uint8> data(file.size);
				if (cancel || !entry || zip_fread(entry.get(), data.data(), file.size) != file.size ||
					!Matches(data, file.hash) || !FileStream::WriteFileAtomic(directory / file.name, data))
					return false;
			}
			return Installed(directory);
		}
	};
}

void PrepareStreamline()
{
	const auto directory = BotwRtxMode::Runtime();
	if (Installed(directory))
	{
		BotwRtxMode::runtimeVerified = true;
		return;
	}

	Download transfer;
	try
	{
		wxProgressDialog dialog(_("Cemu RTX"), wxString::Format(
			_(L"Downloading NVIDIA Streamline SDK (%d MB)…"), int(sdkBytes / 1000000)), 100, nullptr,
			wxPD_CAN_ABORT | wxPD_APP_MODAL | wxPD_AUTO_HIDE);
		auto task = std::async(std::launch::async, [&] { return transfer.Run(directory); });
		while (task.wait_for(std::chrono::milliseconds(100)) != std::future_status::ready)
		{
			if (!dialog.Update(transfer.percent.load()))
				transfer.cancel = true;
		}
		BotwRtxMode::runtimeVerified = task.get();
	}
	catch (const std::exception& error)
	{
		cemuLog_log(LogType::Force, "Streamline setup failed: {}", error.what());
	}
	if (!BotwRtxMode::runtimeVerified && !transfer.cancel)
		wxMessageBox(_("Could not install NVIDIA Streamline. Cemu will start without RTX."), _("Cemu RTX"), wxOK | wxICON_WARNING);
}
#endif
