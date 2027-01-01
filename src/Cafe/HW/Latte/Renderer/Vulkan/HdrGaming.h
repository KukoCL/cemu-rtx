#pragma once

#ifdef _WIN32
#include <windows.h>
#pragma push_macro("GetHwnd")
#undef GetHwnd
#include <dxgi1_6.h>
#pragma pop_macro("GetHwnd")
#include <wrl/client.h>
#include <cmath>
#pragma comment(lib, "dxgi.lib")

namespace HdrGaming
{
	// Use the Windows calibration of this output, including the user's HDR profile.
	// Zero means the driver supplied no usable peak. Keep the manual value then.
	inline float readPeak(HMONITOR monitor)
	{
		using Microsoft::WRL::ComPtr;
		ComPtr<IDXGIFactory1> factory;
		if (!monitor || FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
			return 0;
		ComPtr<IDXGIAdapter1> adapter;
		for (UINT i = 0; SUCCEEDED(factory->EnumAdapters1(i, adapter.ReleaseAndGetAddressOf())); ++i)
		{
			ComPtr<IDXGIOutput> output;
			for (UINT j = 0; SUCCEEDED(adapter->EnumOutputs(j, output.ReleaseAndGetAddressOf())); ++j)
			{
				ComPtr<IDXGIOutput6> hdr;
				DXGI_OUTPUT_DESC1 desc{};
				if (SUCCEEDED(output.As(&hdr)) && SUCCEEDED(hdr->GetDesc1(&desc)) &&
					desc.Monitor == monitor && desc.ColorSpace == DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020 &&
					std::isfinite(desc.MaxLuminance) && desc.MaxLuminance >= 80 && desc.MaxLuminance <= 10000)
					return desc.MaxLuminance;
			}
		}
		return 0;
	}

	// Public nvapi_interface.h IDs. Resolve at runtime so other GPUs need no NVAPI installation.
	using Query = void* (*)(unsigned);
	using Mode = int (*)(unsigned, int*);
	using Lifecycle = int (*)();
	constexpr int gaming = 2;
	struct Session
	{
		HMODULE library{};
		Lifecycle unload{};
		Mode get{}, set{};
		unsigned display{};
		HMONITOR monitorHandle{};
		int previous{};
		bool changed{};

		void stop()
		{
			if (changed)
			{
				int current = -1;
				if (get(display, &current) != 0 || current == gaming)
				{
					int restore = previous;
					int status = set(display, &restore);
					cemuLog_log(LogType::Force, "HDR10+ Gaming: restore mode {}, status {}", previous, status);
				}
			}
			if (unload)
				unload();
			if (library)
				FreeLibrary(library);
			*this = {};
		}

		bool probe(HWND window, int& current)
		{
			MONITORINFOEXA monitor{};
			monitor.cbSize = sizeof(monitor);
			monitorHandle = MonitorFromWindow(window, MONITOR_DEFAULTTONULL);
			if (!GetMonitorInfoA(monitorHandle, &monitor))
				return false;
			library = LoadLibraryExW(L"nvapi64.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
			if (!library)
				return false;
			auto query = reinterpret_cast<Query>(GetProcAddress(library, "nvapi_QueryInterface"));
			if (!query)
				return false;
			auto init = reinterpret_cast<Lifecycle>(query(0x0150e828));
			auto release = reinterpret_cast<Lifecycle>(query(0xd22bdd7e));
			if (!init || !release || init() != 0)
				return false;
			unload = release;
			auto lookup = reinterpret_cast<int (*)(const char*, unsigned*)>(query(0xae457190));
			auto caps = reinterpret_cast<int (*)(unsigned, void*)>(query(0x84f2a8df));
			get = reinterpret_cast<Mode>(query(0x81fed88d));
			set = reinterpret_cast<Mode>(query(0x98e7661a));
			if (!lookup || !caps || !get || !set || lookup(monitor.szDevice, &display) != 0)
				return false;
			// NV_HDR_CAPABILITIES_V3, 64 bytes. Bit 7 is Gaming (SSTM), distinct from bit 6 (video).
			unsigned data[16]{(3u << 16) | 64u};
			int status = caps(display, data);
			int result = get(display, &current);
			cemuLog_log(LogType::Force, "HDR10+ Gaming: {} caps status {} flags {:#x}, mode {} (status {})",
				monitor.szDevice, status, data[1], current, result);
			return !status && (data[1] & 0x80) && !result && (current == 1 || current == gaming);
		}

		bool start(HWND window)
		{
			if (library && monitorHandle != MonitorFromWindow(window, MONITOR_DEFAULTTONULL))
				stop();
			if (library)
				return true;
			int current = -1;
			if (!probe(window, current))
				return false;
			if (current == gaming)
				return true;
			// SetOutputMode returns the original OS mode through its in/out argument.
			previous = gaming;
			int status = set(display, &previous);
			changed = status == 0;
			int result = get(display, &current);
			cemuLog_log(LogType::Force, "HDR10+ Gaming: SetOutputMode status {}, readback {} (status {}, expected 2)", status, current, result);
			return changed && !result && current == gaming;
		}
	};
	inline bool available(HWND window)
	{
		Session check;
		int mode = -1;
		const bool supported = check.probe(window, mode);
		check.stop();
		return supported;
	}

	inline bool requested{};
	inline Session session;
}
#endif
